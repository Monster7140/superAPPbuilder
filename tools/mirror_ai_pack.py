#!/usr/bin/env python3
"""Copies everything the offline AI needs into this repository's "ai-pack" GitHub release, once.

    python tools/mirror_ai_pack.py engine   --out work     # llama-server for Windows + Linux, portable Python
    python tools/mirror_ai_pack.py model 4B --out work     # one model tier (2B, 4B or 9B)

Runs in CI (.github/workflows/ai-pack.yml), the only place that ever talks to Hugging Face or
llama.cpp's own releases. Each run writes its files plus a small "pack-<item>.json" (file names,
sizes, SHA-256, source, license) into --out; the workflow uploads them to the release. After that the
build (tools/fetch_ai_pack.py) reads only from that release, or from a local copy of it, so no outside
site is needed again.

GitHub limits one release file to 2 GB, so models bigger than --max-part are cut into parts with
llama.cpp's llama-gguf-split ("<name>-00001-of-00003.gguf", ...). llama-server loads such a model from
its first part and finds the rest itself; the app counts the parts as one model.

Environment: GITHUB_TOKEN (optional, avoids API rate limits), LLAMA_CPP_TAG (default: newest release
with Windows and Linux binaries), AI_MODEL_QUANT (default Q4_K_M).
"""
import argparse
import hashlib
import io
import json
import os
import shutil
import stat
import subprocess
import sys
import tarfile
import tempfile
import time
import urllib.request
import zipfile

# Best first; all Apache 2.0. 2B runs on any 4 GB PC, 4B wants ~8 GB, 9B wants ~16 GB and 8+ CPU threads.
MODEL_REPOS = {
    "2B": ["unsloth/Qwen3.5-2B-GGUF", "Qwen/Qwen3.5-2B-GGUF", "lmstudio-community/Qwen3.5-2B-GGUF",
           "bartowski/Qwen_Qwen3.5-2B-GGUF", "Qwen/Qwen2.5-Coder-1.5B-Instruct-GGUF"],
    "4B": ["unsloth/Qwen3.5-4B-GGUF", "Qwen/Qwen3.5-4B-GGUF", "lmstudio-community/Qwen3.5-4B-GGUF",
           "bartowski/Qwen_Qwen3.5-4B-GGUF", "Qwen/Qwen2.5-Coder-3B-Instruct-GGUF"],
    "9B": ["unsloth/Qwen3.5-9B-GGUF", "Qwen/Qwen3.5-9B-GGUF", "lmstudio-community/Qwen3.5-9B-GGUF",
           "bartowski/Qwen_Qwen3.5-9B-GGUF", "Qwen/Qwen2.5-Coder-7B-Instruct-GGUF"],
}
PYTHON_EMBED = "https://www.python.org/ftp/python/3.11.9/python-3.11.9-embed-amd64.zip"
ENGINE_ASSETS = {
    "win": ["-bin-win-vulkan-x64.zip", "-bin-win-cpu-x64.zip"],
    "linux": ["-bin-ubuntu-x64.tar.gz", "-bin-ubuntu-x64.zip", "-bin-ubuntu-vulkan-x64.tar.gz", "-bin-ubuntu-vulkan-x64.zip"],
}


def request(url, accept=None):
    headers = {"User-Agent": "sgab-ai-pack"}
    if accept:
        headers["Accept"] = accept
    tok = os.environ.get("GITHUB_TOKEN")
    if tok and "api.github.com" in url:
        headers["Authorization"] = "Bearer " + tok
    return urllib.request.Request(url, headers=headers)


def get_json(url):
    for attempt in range(4):
        try:
            with urllib.request.urlopen(request(url, "application/json"), timeout=60) as r:
                return json.load(r)
        except Exception as e:  # noqa: BLE001
            if attempt == 3:
                raise
            print("retry", url, e)
            time.sleep(3 * (attempt + 1))


def download(url, path):
    for attempt in range(4):
        try:
            with urllib.request.urlopen(request(url), timeout=120) as r, open(path + ".part", "wb") as f:
                total = int(r.headers.get("Content-Length") or 0)
                done, last = 0, 0
                while True:
                    chunk = r.read(1 << 20)
                    if not chunk:
                        break
                    f.write(chunk)
                    done += len(chunk)
                    if done - last > 500 << 20:
                        last = done
                        print("  %d / %d MB" % (done >> 20, total >> 20), flush=True)
            os.replace(path + ".part", path)
            return
        except Exception as e:  # noqa: BLE001
            if attempt == 3:
                raise
            print("retry", url, e)
            time.sleep(5 * (attempt + 1))


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def file_entry(path, **extra):
    e = {"name": os.path.basename(path), "size": os.path.getsize(path), "sha256": sha256(path)}
    e.update(extra)
    return e


def find_engine_release():
    tag = os.environ.get("LLAMA_CPP_TAG")
    if tag:
        releases = [get_json("https://api.github.com/repos/ggml-org/llama.cpp/releases/tags/" + tag)]
    else:
        releases = get_json("https://api.github.com/repos/ggml-org/llama.cpp/releases?per_page=40")
    for r in releases:
        picks = {}
        for plat, wanted in ENGINE_ASSETS.items():
            for w in wanted:
                a = next((a for a in r.get("assets", []) if a["name"].endswith(w) and a["name"].startswith("llama-")), None)
                if a:
                    picks[plat] = a
                    break
        if len(picks) == len(ENGINE_ASSETS):
            return r["tag_name"], picks
    sys.exit("no llama.cpp release with Windows and Linux binaries among: %s" % [r["tag_name"] for r in releases[:5]])


def mirror_engine(out):
    tag, picks = find_engine_release()
    files = []
    for plat, a in sorted(picks.items()):
        print("llama.cpp", tag, a["name"], a["size"] >> 20, "MB")
        dst = os.path.join(out, a["name"])
        download(a["browser_download_url"], dst)
        files.append(file_entry(dst, platform=plat, kind="engine"))
    py = os.path.join(out, os.path.basename(PYTHON_EMBED))
    print("python", PYTHON_EMBED)
    download(PYTHON_EMBED, py)
    files.append(file_entry(py, platform="win", kind="python"))
    return {"item": "engine", "llama_cpp": tag, "files": files,
            "source": "https://github.com/ggml-org/llama.cpp/releases/tag/" + tag + " and " + PYTHON_EMBED,
            "license": "llama.cpp: MIT. Python: PSF License."}


def gguf_split_tool(tmp):
    """llama-gguf-split from the Linux llama.cpp build (the tool that writes parts llama-server can load)."""
    tag, picks = find_engine_release()
    a = picks["linux"]
    arc = os.path.join(tmp, a["name"])
    download(a["browser_download_url"], arc)
    ex = os.path.join(tmp, "llama")
    if arc.endswith(".zip"):
        zipfile.ZipFile(arc).extractall(ex)
    else:
        tarfile.open(arc).extractall(ex)
    for root, _, names in os.walk(ex):
        if "llama-gguf-split" in names:
            tool = os.path.join(root, "llama-gguf-split")
            os.chmod(tool, os.stat(tool).st_mode | stat.S_IEXEC)
            return tool
    sys.exit("llama-gguf-split is not in " + a["name"])


def mirror_model(tier, out, max_part_mb):
    quant = os.environ.get("AI_MODEL_QUANT", "Q4_K_M").lower()
    for repo in MODEL_REPOS[tier]:
        try:
            info = get_json("https://huggingface.co/api/models/" + repo)
        except Exception as e:  # noqa: BLE001
            print("skip", repo, e)
            continue
        names = [s["rfilename"] for s in info.get("siblings", [])]
        ggufs = [f for f in names if f.lower().endswith(".gguf") and "mmproj" not in f.lower() and "/" not in f]
        pick = next((f for f in ggufs if quant in f.lower()), None)
        if not pick:
            print("skip", repo, "no", quant, "file among", ggufs[:8])
            continue
        tmp = tempfile.mkdtemp(dir=out)
        src = os.path.join(tmp, pick)
        print("model", tier, repo, pick)
        download("https://huggingface.co/%s/resolve/main/%s" % (repo, pick), src)
        size_mb = os.path.getsize(src) >> 20
        print("  %d MB" % size_mb)
        if size_mb <= max_part_mb:
            dst = os.path.join(out, pick)
            os.replace(src, dst)
            files = [file_entry(dst, kind="model")]
        else:
            tool = gguf_split_tool(tmp)
            prefix = os.path.join(out, pick[:-len(".gguf")])
            subprocess.check_call([tool, "--split", "--split-max-size", "%dM" % max_part_mb, src, prefix])
            os.remove(src)
            parts = sorted(f for f in os.listdir(out) if f.startswith(os.path.basename(prefix) + "-") and f.endswith(".gguf"))
            if len(parts) < 2:
                sys.exit("splitting %s made no parts" % pick)
            files = [file_entry(os.path.join(out, p), kind="model") for p in parts]
        shutil.rmtree(tmp, ignore_errors=True)
        return {"item": "model-" + tier, "tier": tier, "model": pick, "files": files,
                "source": "https://huggingface.co/" + repo, "license": "Apache 2.0 (see the source page)"}
    sys.exit("no %s model could be downloaded from: %s" % (tier, ", ".join(MODEL_REPOS[tier])))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("what", choices=["engine", "model"])
    ap.add_argument("tier", nargs="?", choices=sorted(MODEL_REPOS))
    ap.add_argument("--out", required=True)
    ap.add_argument("--max-part", type=int, default=1900, help="largest file in MB (GitHub allows 2 GB per release file)")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    if a.what == "engine":
        pack = mirror_engine(a.out)
    else:
        if not a.tier:
            ap.error("model needs a tier: " + ", ".join(sorted(MODEL_REPOS)))
        pack = mirror_model(a.tier, a.out, a.max_part)
    with io.open(os.path.join(a.out, "pack-%s.json" % pack["item"]), "w", encoding="utf-8") as f:
        json.dump(pack, f, indent=1)
    print(json.dumps(pack, indent=1))


if __name__ == "__main__":
    main()
