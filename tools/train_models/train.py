#!/usr/bin/env python3
"""Fine-tunes a small open model into one of the app's specialized models (LoRA, CPU friendly).

    python tools/train_models/train.py --base work/base/Qwen3-0.6B --data work/data/designer_train.jsonl \
        --eval work/data/designer_eval.jsonl --out work/models/designer --epochs 2

Only the answer of each chat is learned (the prompt tokens are masked). The prompt is built with the
model's own chat template with thinking turned off, exactly as llama-server builds it when the app sends
"enable_thinking": false. At the end the LoRA weights are merged into the base model and saved, ready for
export.py (GGUF for llama.cpp).

Runs on a CPU in a few hours (bfloat16 matrix maths uses AMX/AVX-512 where the CPU has it); a GPU is used
when there is one.
"""
import argparse
import json
import math
import os
import random
import resource
import time

import torch
from transformers import AutoModelForCausalLM, AutoTokenizer


def load(path):
    with open(path, encoding="utf-8") as f:
        return [json.loads(l) for l in f if l.strip()]


def encode(tok, chat, max_len):
    msgs = chat["messages"]
    prompt = tok.apply_chat_template(msgs[:-1], tokenize=False, add_generation_prompt=True, enable_thinking=False)
    answer = msgs[-1]["content"] + "<|im_end|>\n"
    p = tok(prompt, add_special_tokens=False)["input_ids"]
    a = tok(answer, add_special_tokens=False)["input_ids"]
    if len(p) + len(a) > max_len:
        return None
    return p + a, [-100] * len(p) + a


def answer_loss(model, x, y, dev):
    """Cross-entropy on the answer tokens only. The vocabulary projection (150k words) runs only where an
    answer token is predicted, not over the whole prompt: much less memory and about a quarter less work."""
    base = model.get_base_model() if hasattr(model, "get_base_model") else model
    ids = torch.tensor([x], device=dev)
    labels = torch.tensor(y[1:], device=dev)
    pos = (labels != -100).nonzero(as_tuple=True)[0]
    hidden = base.model(input_ids=ids).last_hidden_state[0, :-1]
    logits = base.lm_head(hidden[pos]).float()
    return torch.nn.functional.cross_entropy(logits, labels[pos])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", required=True)
    ap.add_argument("--data", required=True)
    ap.add_argument("--eval", default="")
    ap.add_argument("--out", required=True)
    ap.add_argument("--epochs", type=float, default=2.0)
    ap.add_argument("--lr", type=float, default=2e-4)
    ap.add_argument("--rank", type=int, default=64)
    ap.add_argument("--accum", type=int, default=16, help="examples per optimizer step")
    ap.add_argument("--max-len", type=int, default=2048)
    ap.add_argument("--threads", type=int, default=0)
    ap.add_argument("--limit", type=int, default=0, help="use only this many training examples (quick tests)")
    ap.add_argument("--full", action="store_true", help="train all weights instead of LoRA adapters")
    ap.add_argument("--checkpoint-every", type=int, default=10, help="optimizer steps between checkpoints (training resumes from the last one)")
    a = ap.parse_args()
    if a.threads:
        torch.set_num_threads(a.threads)
    random.seed(1)
    torch.manual_seed(1)
    os.makedirs(a.out, exist_ok=True)
    tok = AutoTokenizer.from_pretrained(a.base)
    gpu = torch.cuda.is_available()
    dev = "cuda" if gpu else "cpu"
    model = AutoModelForCausalLM.from_pretrained(a.base, dtype=torch.bfloat16).to(dev)
    model.config.use_cache = False
    if a.full:
        params = [p for p in model.parameters()]
        for p in params:
            p.requires_grad = True
        model = model.float()
        params = list(model.parameters())
    else:
        from peft import LoraConfig, get_peft_model
        model = get_peft_model(model, LoraConfig(r=a.rank, lora_alpha=a.rank * 2, lora_dropout=0.05, bias="none", task_type="CAUSAL_LM",
                                                 target_modules=["q_proj", "k_proj", "v_proj", "o_proj", "gate_proj", "up_proj", "down_proj"]))
        model.print_trainable_parameters()
        params = [p for p in model.parameters() if p.requires_grad]
    model.gradient_checkpointing_enable() if gpu else None

    train = load(a.data)
    if a.limit:
        train = train[: a.limit]
    enc = [e for e in (encode(tok, c, a.max_len) for c in train) if e]
    print("training examples: %d (dropped %d too long), tokens: %d, answer tokens: %d" % (
        len(enc), len(train) - len(enc), sum(len(x) for x, _ in enc), sum(sum(1 for t in y if t != -100) for _, y in enc)), flush=True)
    evals = [e for e in (encode(tok, c, a.max_len) for c in load(a.eval)[:40]) if e] if a.eval else []

    steps_total = math.ceil(len(enc) * a.epochs / a.accum)
    opt = torch.optim.AdamW(params, lr=a.lr, weight_decay=0.0, betas=(0.9, 0.99))
    warm = max(5, steps_total // 20)
    sched = torch.optim.lr_scheduler.LambdaLR(opt, lambda s: min(1.0, (s + 1) / warm) * 0.5 * (1 + math.cos(math.pi * min(1.0, s / max(1, steps_total)))))

    def evaluate():
        if not evals:
            return None
        model.eval()
        tot, n = 0.0, 0
        with torch.no_grad(), torch.autocast(dev, dtype=torch.bfloat16):
            for x, y in evals:
                loss = answer_loss(model, x, y, dev)
                k = sum(1 for t in y if t != -100)
                tot += float(loss) * k
                n += k
        model.train()
        return tot / max(1, n)

    ckpt = os.path.join(a.out, "checkpoint")
    step = 0
    if not a.full and os.path.exists(os.path.join(ckpt, "state.pt")):
        # a stopped run goes on where it stopped (same data order, optimizer and schedule)
        from peft import set_peft_model_state_dict
        from safetensors.torch import load_file
        set_peft_model_state_dict(model, load_file(os.path.join(ckpt, "adapter_model.safetensors")))
        st = torch.load(os.path.join(ckpt, "state.pt"), weights_only=False)
        opt.load_state_dict(st["opt"])
        sched.load_state_dict(st["sched"])
        step = st["step"]
        print("resumed at step %d" % step, flush=True)
    log = open(os.path.join(a.out, "train_log.jsonl"), "a")
    if step == 0:
        print("eval loss before training: %s" % evaluate(), flush=True)
    model.train()
    seen, t0, step0 = 0, time.time(), step
    order = []
    while len(order) < steps_total * a.accum:
        idx = list(range(len(enc)))
        random.shuffle(idx)
        order += idx
    order = order[: steps_total * a.accum]
    run_loss, run_n = 0.0, 0
    for i, k in enumerate(order):
        if i < step0 * a.accum:
            continue
        x, y = enc[k]
        with torch.autocast(dev, dtype=torch.bfloat16):
            loss = answer_loss(model, x, y, dev)
        (loss / a.accum).backward()
        run_loss += float(loss.detach())
        run_n += 1
        seen += len(x)
        if (i + 1) % a.accum == 0:
            torch.nn.utils.clip_grad_norm_(params, 1.0)
            opt.step()
            sched.step()
            opt.zero_grad(set_to_none=True)
            step += 1
            el = time.time() - t0
            rec = {"step": step, "of": steps_total, "loss": round(run_loss / run_n, 4), "lr": sched.get_last_lr()[0], "min": round(el / 60, 1),
                   "eta_min": round(el / (step - step0) * (steps_total - step) / 60, 1), "tok_s": round(seen / el, 1),
                   "rss_gb": round(resource.getrusage(resource.RUSAGE_SELF).ru_maxrss / 1048576.0, 2)}
            run_loss, run_n = 0.0, 0
            if step % 25 == 0 or step == steps_total:
                rec["eval_loss"] = evaluate()
            print(json.dumps(rec), flush=True)
            log.write(json.dumps(rec) + "\n")
            log.flush()
            if step % a.checkpoint_every == 0 and not a.full and step < steps_total:
                model.save_pretrained(ckpt + ".tmp")
                torch.save({"opt": opt.state_dict(), "sched": sched.state_dict(), "step": step}, os.path.join(ckpt + ".tmp", "state.pt"))
                if os.path.exists(ckpt):
                    import shutil
                    shutil.rmtree(ckpt)
                os.replace(ckpt + ".tmp", ckpt)
    final = os.path.join(a.out, "merged")
    if a.full:
        model = model.to(torch.bfloat16)
    else:
        model.save_pretrained(os.path.join(a.out, "adapter"))
        model = model.merge_and_unload()
    model.config.use_cache = True
    model.save_pretrained(final, safe_serialization=True)
    tok.save_pretrained(final)
    print("saved", final, flush=True)


if __name__ == "__main__":
    main()
