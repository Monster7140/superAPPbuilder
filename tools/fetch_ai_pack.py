#!/usr/bin/env python3
"""Puts the offline AI pack together from this repository's "ai-pack" GitHub release (or a local copy of it).

    python tools/fetch_ai_pack.py --platform win --out dist/ai                     # engine + the 2B model
    python tools/fetch_ai_pack.py --platform win --out dist/ai --models 2B,4B,9B   # stronger models too
    python tools/fetch_ai_pack.py --platform win --out dist/ai --models 2B,designer,analyst   # + the models trained for the app
    python tools/fetch_ai_pack.py --platform win --out dist/ai --python dist/python
    python tools/fetch_ai_pack.py --platform win --out dist/ai --files D:/ai-pack --offline   # no internet at all

The release files are kept in --files (default: ai-pack-files). Files already there are checked
(SHA-256) and reused, so after one run, or after copying the release files there by hand (USB stick),
everything works with no internet; --offline makes sure nothing is downloaded. Only github.com is
ever contacted: the release itself is filled once by tools/mirror_ai_pack.py.

Layout written to --out (the app finds it as the "ai" folder next to the program):
    llama-server(.exe) + its libraries
    models/<model>.gguf   (big models as <model>-00001-of-0000N.gguf parts; the app joins them)
    AI-PACK.txt (versions and licenses)

Environment: AI_PACK_REPO (default: GITHUB_REPOSITORY, else monster7140/superappbuilder),
AI_PACK_TAG (default ai-pack).
"""
import argparse
import hashlib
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


def release_url(name):
    repo = os.environ.get("AI_PACK_REPO") or os.environ.get("GITHUB_REPOSITORY") or "monster7140/superappbuilder"
    return "https://github.com/%s/releases/download/%s/%s" % (repo, os.environ.get("AI_PACK_TAG", "ai-pack"), name)


def download(url, path):
    for attempt in range(5):
        try:
            req = urllib.request.Request(url, headers={"User-Agent": "sgab-ai-pack"})
            with urllib.request.urlopen(req, timeout=120) as r, open(path + ".part", "wb") as f:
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
            if attempt == 4:
                raise
            print("retry", url, e, flush=True)
            time.sleep(5 * (attempt + 1))


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


class Files:
    """The release files in a local folder; missing ones come from GitHub unless offline."""

    def __init__(self, folder, offline):
        self.folder = folder
        self.offline = offline
        os.makedirs(folder, exist_ok=True)

    def get(self, name, expect=None):
        path = os.path.join(self.folder, name)
        if os.path.exists(path) and expect:
            if os.path.getsize(path) == expect["size"] and sha256(path) == expect["sha256"]:
                return path
            print("damaged or old copy, fetching again:", name)
            os.remove(path)
        elif os.path.exists(path):
            return path
        if self.offline:
            sys.exit("%s is missing in %s (offline: nothing is downloaded). Copy it from %s" % (name, self.folder, release_url(name)))
        print("download", name, flush=True)
        download(release_url(name), path)
        if expect and (os.path.getsize(path) != expect["size"] or sha256(path) != expect["sha256"]):
            os.remove(path)
            sys.exit("%s does not match its SHA-256 in the pack list" % name)
        return path

    def pack(self, item):
        name = "pack-%s.json" % item
        if not self.offline and os.path.exists(os.path.join(self.folder, name)):
            # the list is tiny: refresh it, so a re-mirrored release is picked up
            try:
                download(release_url(name), os.path.join(self.folder, name))
            except Exception as e:  # noqa: BLE001
                print("keeping the local", name, "(", e, ")")
        with io.open(self.get(name), encoding="utf-8") as f:
            return json.load(f)


def install_engine(files, platform, out):
    pack = files.pack("engine")
    entry = next((f for f in pack["files"] if f.get("kind") == "engine" and f.get("platform") == platform), None)
    if not entry:
        sys.exit("the AI pack has no engine for " + platform)
    arc = files.get(entry["name"], entry)
    tmp = tempfile.mkdtemp()
    ex = os.path.join(tmp, "x")
    if arc.endswith(".zip"):
        zipfile.ZipFile(arc).extractall(ex)
    else:
        tarfile.open(arc).extractall(ex)
    exe = "llama-server.exe" if platform == "win" else "llama-server"
    server_dir = next((root for root, _, names in os.walk(ex) if exe in names), None)
    if not server_dir:
        sys.exit("llama-server not found in " + entry["name"])
    os.makedirs(out, exist_ok=True)
    keep = 0
    for f in os.listdir(server_dir):
        p = os.path.join(server_dir, f)
        if not os.path.isfile(p) and not os.path.islink(p):
            continue
        lib = f.endswith(".dll") or ".so" in f or f.endswith(".dylib")
        if f == exe or lib or f.upper().startswith("LICENSE"):
            dst = os.path.join(out, f)
            if os.path.lexists(dst):
                os.remove(dst)
            if os.path.islink(p):
                os.symlink(os.readlink(p), dst)
            else:
                shutil.copy2(p, dst)
            keep += 1
    os.chmod(os.path.join(out, exe), os.stat(os.path.join(out, exe)).st_mode | stat.S_IEXEC)
    for root, _, names in os.walk(ex):
        for f in names:
            if f.upper().startswith("LICENSE") and not os.path.exists(os.path.join(out, "LICENSE-llama.cpp.txt")):
                shutil.copy2(os.path.join(root, f), os.path.join(out, "LICENSE-llama.cpp.txt"))
    shutil.rmtree(tmp, ignore_errors=True)
    print("engine: llama.cpp %s, %d files in %s" % (pack["llama_cpp"], keep, out))
    return pack


def install_python(files, dst):
    pack = files.pack("engine")
    entry = next((f for f in pack["files"] if f.get("kind") == "python"), None)
    if not entry:
        sys.exit("the AI pack has no portable Python")
    zipfile.ZipFile(files.get(entry["name"], entry)).extractall(dst)
    print("python:", entry["name"], "->", dst)


def place(src, dst):
    if os.path.exists(dst) and os.path.getsize(dst) == os.path.getsize(src):
        return
    if os.path.exists(dst):
        os.remove(dst)
    try:
        os.link(src, dst)   # same disk: no second copy of gigabytes
    except OSError:
        shutil.copy2(src, dst)


def install_model(files, tier, out):
    pack = files.pack("model-" + tier)
    models = os.path.join(out, "models")
    os.makedirs(models, exist_ok=True)
    for entry in pack["files"]:
        place(files.get(entry["name"], entry), os.path.join(models, entry["name"]))
    mb = sum(f["size"] for f in pack["files"]) >> 20
    print("model %s: %s, %d MB in %d file(s)" % (tier, pack["model"], mb, len(pack["files"])))
    return pack


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--platform", choices=["win", "linux"], required=True)
    ap.add_argument("--out", required=True, help="the ai folder to fill")
    ap.add_argument("--models", default="2B", help="comma-separated: 2B, 4B, 9B (general models), designer, analyst (the small models "
                    "trained for the app's AI designer and data assistant, tools/train_models), or none (default 2B)")
    ap.add_argument("--files", default="ai-pack-files", help="local copy of the release files (reused, filled when missing)")
    ap.add_argument("--offline", action="store_true", help="never download; every file must already be in --files")
    ap.add_argument("--python", help="also unpack the portable Windows Python into this folder")
    a = ap.parse_args()
    files = Files(a.files, a.offline)
    engine = install_engine(files, a.platform, a.out)
    if a.python:
        install_python(files, a.python)
    lines = []
    tiers = [t.strip() for t in a.models.split(",") if t.strip() and t.strip().lower() != "none"]
    for tier in [t.upper() if t[0].isdigit() else t.lower() for t in tiers]:
        p = install_model(files, tier, a.out)
        lines.append("Model %s: %s from %s (%s)" % (tier, p["model"], p["source"], p["license"]))
    with io.open(os.path.join(a.out, "AI-PACK.txt"), "w", encoding="utf-8") as f:
        f.write("Offline AI pack for Super GUI App Builder\n\n"
                "Engine: llama.cpp llama-server %s (MIT license, https://github.com/ggml-org/llama.cpp)\n%s\n\n"
                "More models: %s\n"
                "Put every file of a model in the models folder; the app uses the best one this PC can run.\n"
                % (engine["llama_cpp"], "\n".join(lines), release_url("").rsplit("/download/", 1)[0] + "/tag/" + os.environ.get("AI_PACK_TAG", "ai-pack")))
    print("AI pack ready in", a.out)


if __name__ == "__main__":
    main()
