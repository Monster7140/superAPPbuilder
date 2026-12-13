#!/usr/bin/env python3
"""Downloads the offline AI pack: llama.cpp's llama-server and a small GGUF model.

    python tools/fetch_ai_pack.py --platform win|linux --out dist/ai

Layout written to --out (the app finds it as the "ai" folder next to the program):
    llama-server(.exe) + its libraries
    models/<model>.gguf
    AI-PACK.txt (versions and licenses)

Run once on a PC with internet (or in CI); after that everything works offline.
Environment: GITHUB_TOKEN (optional, avoids API rate limits), AI_MODEL_REPOS (comma-separated
Hugging Face repos to try first), AI_MODEL_QUANT (default Q4_K_M), LLAMA_CPP_TAG (default: latest).
"""
import argparse
import io
import json
import os
import shutil
import stat
import sys
import tarfile
import tempfile
import time
import urllib.request
import zipfile

# Smallest models that still write correct SQL, best first (all Apache 2.0).
DEFAULT_MODELS = [
    "unsloth/Qwen3.5-2B-GGUF",
    "Qwen/Qwen3.5-2B-GGUF",
    "lmstudio-community/Qwen3.5-2B-GGUF",
    "bartowski/Qwen_Qwen3.5-2B-GGUF",
    "Qwen/Qwen2.5-Coder-1.5B-Instruct-GGUF",
    "Qwen/Qwen2.5-1.5B-Instruct-GGUF",
]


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
                    if done - last > 100 << 20:
                        last = done
                        print("  %d / %d MB" % (done >> 20, total >> 20), flush=True)
            os.replace(path + ".part", path)
            return
        except Exception as e:  # noqa: BLE001
            if attempt == 3:
                raise
            print("retry", url, e)
            time.sleep(5 * (attempt + 1))


def fetch_engine(platform, out):
    tag = os.environ.get("LLAMA_CPP_TAG")
    if platform == "win":
        wanted = ["-bin-win-vulkan-x64.zip", "-bin-win-cpu-x64.zip"]
    else:
        wanted = ["-bin-ubuntu-x64.tar.gz", "-bin-ubuntu-x64.zip", "-bin-ubuntu-vulkan-x64.tar.gz", "-bin-ubuntu-vulkan-x64.zip"]
    if tag:
        releases = [get_json("https://api.github.com/repos/ggml-org/llama.cpp/releases/tags/" + tag)]
    else:
        # newest release that carries prebuilt binaries for this platform
        releases = get_json("https://api.github.com/repos/ggml-org/llama.cpp/releases?per_page=40")
    rel, asset = None, None
    for r in releases:
        for w in wanted:
            asset = next((a for a in r.get("assets", []) if a["name"].endswith(w) and a["name"].startswith("llama-")), None)
            if asset:
                break
        if asset:
            rel = r
            break
    if not asset:
        sys.exit("no llama.cpp asset for %s; newest releases: %s" % (
            platform, [(r["tag_name"], [a["name"] for a in r.get("assets", [])][:6]) for r in releases[:5]]))
    print("llama.cpp", rel["tag_name"], asset["name"], asset["size"] >> 20, "MB")
    tmp = tempfile.mkdtemp()
    arc = os.path.join(tmp, asset["name"])
    download(asset["browser_download_url"], arc)
    ex = os.path.join(tmp, "x")
    if arc.endswith(".zip"):
        zipfile.ZipFile(arc).extractall(ex)
    else:
        tarfile.open(arc).extractall(ex)
    exe = "llama-server.exe" if platform == "win" else "llama-server"
    server_dir = None
    for root, _, files in os.walk(ex):
        if exe in files:
            server_dir = root
            break
    if not server_dir:
        sys.exit("llama-server not found in " + asset["name"])
    os.makedirs(out, exist_ok=True)
    keep = 0
    for f in os.listdir(server_dir):
        p = os.path.join(server_dir, f)
        if not os.path.isfile(p) and not os.path.islink(p):
            continue
        lib = f.endswith(".dll") or ".so" in f or f.endswith(".dylib")
        if f == exe or lib or f.upper().startswith("LICENSE"):
            dst = os.path.join(out, f)
            if os.path.islink(p):
                if os.path.lexists(dst):
                    os.remove(dst)
                os.symlink(os.readlink(p), dst)
            else:
                shutil.copy2(p, dst)
            keep += 1
    os.chmod(os.path.join(out, exe), os.stat(os.path.join(out, exe)).st_mode | stat.S_IEXEC)
    for root, _, files in os.walk(ex):
        for f in files:
            if f.upper().startswith("LICENSE") and not os.path.exists(os.path.join(out, "LICENSE-llama.cpp.txt")):
                shutil.copy2(os.path.join(root, f), os.path.join(out, "LICENSE-llama.cpp.txt"))
    shutil.rmtree(tmp, ignore_errors=True)
    print("engine: %d files in %s" % (keep, out))
    return rel["tag_name"]


def fetch_model(out):
    quant = os.environ.get("AI_MODEL_QUANT", "Q4_K_M").lower()
    repos = [r.strip() for r in os.environ.get("AI_MODEL_REPOS", "").split(",") if r.strip()] + DEFAULT_MODELS
    models = os.path.join(out, "models")
    os.makedirs(models, exist_ok=True)
    for repo in repos:
        try:
            info = get_json("https://huggingface.co/api/models/" + repo)
        except Exception as e:  # noqa: BLE001
            print("skip", repo, e)
            continue
        files = [s["rfilename"] for s in info.get("siblings", [])]
        ggufs = [f for f in files if f.lower().endswith(".gguf") and "mmproj" not in f.lower() and "/" not in f]
        pick = next((f for f in ggufs if quant in f.lower()), None)
        if not pick:
            print("skip", repo, "no", quant, "file among", ggufs[:8])
            continue
        dst = os.path.join(models, pick)
        if not os.path.exists(dst):
            print("model", repo, pick)
            download("https://huggingface.co/%s/resolve/main/%s" % (repo, pick), dst)
        else:
            print("model already there:", dst)
        return repo, pick
    sys.exit("no model could be downloaded from: " + ", ".join(repos))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--platform", choices=["win", "linux"], required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--skip-engine", action="store_true")
    a = ap.parse_args()
    tag = "existing"
    exe = "llama-server.exe" if a.platform == "win" else "llama-server"
    if not a.skip_engine or not os.path.exists(os.path.join(a.out, exe)):
        tag = fetch_engine(a.platform, a.out)
    repo, model = fetch_model(a.out)
    with io.open(os.path.join(a.out, "AI-PACK.txt"), "w", encoding="utf-8") as f:
        f.write("Offline AI pack for Super GUI App Builder\n\n"
                "Engine: llama.cpp llama-server %s (MIT license, https://github.com/ggml-org/llama.cpp)\n"
                "Model: %s from https://huggingface.co/%s (Apache 2.0 license)\n\n"
                "Put more .gguf models in the models folder; the app uses the biggest one that fits the PC's memory.\n"
                % (tag, model, repo))
    print("AI pack ready in", a.out)


if __name__ == "__main__":
    main()
