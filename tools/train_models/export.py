#!/usr/bin/env python3
"""Turns a trained model (train.py's "merged" folder) into the GGUF file the app loads, and its pack list.

    python tools/train_models/export.py --merged work/models/designer/merged --role designer \
        --llama-src work/llama.cpp --quantize work/llama/llama-quantize --out work/release [--quant Q8_0] [--upload]

Writes <out>/sgab-<role>-Qwen3-0.6B-<quant>.gguf and <out>/pack-model-<role>.json (file names, sizes, SHA-256,
source, license) in the same form as tools/mirror_ai_pack.py, so tools/fetch_ai_pack.py --models designer,analyst
installs them like the other models. The file name starts with "sgab-<role>": that is how the app knows the job
of the model (AiSetup::roleOfFile).

--upload puts both files into this repository's "ai-pack" release (needs the gh command, signed in).
--llama-src: a checkout of llama.cpp at the same version as the engine in the pack (convert_hf_to_gguf.py).
"""
import argparse
import hashlib
import json
import os
import subprocess
import sys


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--merged", required=True)
    ap.add_argument("--role", choices=["designer", "analyst"], required=True)
    ap.add_argument("--llama-src", required=True)
    ap.add_argument("--quantize", required=True, help="the llama-quantize program")
    ap.add_argument("--out", required=True)
    ap.add_argument("--quant", default="Q8_0")
    ap.add_argument("--base-name", default="Qwen3-0.6B")
    ap.add_argument("--upload", action="store_true")
    ap.add_argument("--no-convert", action="store_true", help="the GGUF file is already in --out: only write the pack list (and upload)")
    ap.add_argument("--repo", default="monster7140/superappbuilder")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    full = os.path.join(a.out, "sgab-%s-%s-BF16.gguf" % (a.role, a.base_name))
    final = os.path.join(a.out, "sgab-%s-%s-%s.gguf" % (a.role, a.base_name, a.quant))
    env = dict(os.environ, PYTHONPATH=os.path.join(a.llama_src, "gguf-py"))
    if not a.no_convert:
        subprocess.check_call([sys.executable, os.path.join(a.llama_src, "convert_hf_to_gguf.py"), a.merged, "--outfile", full, "--outtype", "bf16"], env=env)
        subprocess.check_call([a.quantize, full, final, a.quant])
        os.remove(full)
    pack = {
        "item": "model-%s" % a.role,
        "model": "SGAB %s (%s fine-tuned for Super GUI App Builder's %s, %s)" % (
            a.role.capitalize(), a.base_name, "AI app designer" if a.role == "designer" else "AI data assistant", a.quant),
        "source": "tools/train_models in this repository (base model: Qwen/%s on Hugging Face)" % a.base_name,
        "license": "Apache-2.0",
        "files": [{"name": os.path.basename(final), "size": os.path.getsize(final), "sha256": sha256(final), "kind": "model"}],
    }
    pack_path = os.path.join(a.out, "pack-model-%s.json" % a.role)
    with open(pack_path, "w", encoding="utf-8") as f:
        json.dump(pack, f, indent=1)
    print(json.dumps(pack, indent=1))
    if a.upload:
        rel = json.loads(subprocess.check_output(["gh", "api", "repos/%s/releases/tags/ai-pack" % a.repo]))
        for path in (final, pack_path):
            name = os.path.basename(path)
            for asset in rel.get("assets", []):
                if asset["name"] == name:
                    subprocess.check_call(["gh", "api", "-X", "DELETE", "repos/%s/releases/assets/%d" % (a.repo, asset["id"])])
            token = subprocess.check_output(["gh", "auth", "token"]).decode().strip()
            subprocess.check_call(["curl", "-sS", "--fail", "-o", "/dev/null", "-X", "POST", "-H", "Authorization: Bearer " + token,
                                   "-H", "Content-Type: application/octet-stream", "--data-binary", "@" + path,
                                   "https://uploads.github.com/repos/%s/releases/%d/assets?name=%s" % (a.repo, rel["id"], name)])
            print("uploaded", name)


if __name__ == "__main__":
    main()
