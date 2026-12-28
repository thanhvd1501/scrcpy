"""Explicit setup only, never called by scrcpy at runtime.
Fetch exactly the official M2M100 revision chosen for offline translation.
Only checked files are installed. No model loading or remote code here.
"""
import hashlib
import json
import os
from pathlib import Path
import shutil
import sys
import urllib.request

REV = "55c2e61bbf05dfb8d7abccdc3fae6fc8512fd636"
REPO = "facebook/m2m100_418M"
# Official Hugging Face /api/models/.../revision/<rev>?blobs=true metadata.
# Git blob SHA1 for regular files, LFS SHA256 for large files.
PINNED = {
    "README.md": (4603, "98b99edb1de68441bb0c87a9645c8f2e35ea34d0"),
    "config.json": (908, "93359f73052bad5dc918b1d53c1c75e89fd6a257"),
    "generation_config.json": (233, "ba941101cd3e90b113db16712f4a20372268e767"),
    "special_tokens_map.json": (1140, "c6c3195f9bb7856df9a3fdd0252bcf99ff209f5d"),
    "tokenizer_config.json": (298, "c0acb40bd22d2a992d273bb6a2b1c99c37613e4f"),
    "vocab.json": (3708092, "380e263bf4efc45fa72251fb19336a9593307bc4"),
    "sentencepiece.bpe.model": (2423393, "d8f7c76ed2a5e0822be39f0a4f95a55eb19c78f4593ce609e2edbc2aea4d380a"),
    "pytorch_model.bin": (1935796948, "d907ea45e4e4b9db163382a6674f6218b3c59566fe06d77f4055c208b4e87ed1"),
}
FILES = tuple(PINNED)

def open_url(url):
    return urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "scrcpy-offline-translation-setup"}), timeout=120)

def validate(path, meta):
    size, digest = meta
    h = hashlib.sha256() if len(digest)==64 else hashlib.sha1()
    if len(digest)==40:
        h.update(f"blob {size}\0".encode())
    if not path.is_file() or path.stat().st_size != size:
        return False
    with path.open("rb") as f:
        for block in iter(lambda: f.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest() == digest

def verify(dest):
    provenance = {}
    missing = [name for name in FILES if not (dest / name).is_file()]
    if missing:
        raise RuntimeError("Missing local files: " + ", ".join(missing))
    for name, meta in PINNED.items():
        path = dest / name
        if not validate(path, meta):
            raise RuntimeError(f"Existing source fails pinned size/hash: {name}")
        with path.open("rb") as f:
            sha256 = hashlib.file_digest(f, "sha256").hexdigest()
        provenance[name] = {"bytes": meta[0], "sha256": sha256}
    report = {"model": REPO, "revision": REV, "license_metadata": "mit", "files": provenance}
    (dest / "source-provenance.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    return report

def prepare(dest):
    dest.mkdir(parents=True, exist_ok=True)
    api = f"https://huggingface.co/api/models/{REPO}/revision/{REV}?blobs=true"
    with open_url(api) as r:
        model = json.load(r)
    if model["sha"] != REV or model.get("cardData", {}).get("license") != "mit":
        raise RuntimeError("model revision/license changed")
    metadata = {item["rfilename"]: item for item in model["siblings"]}
    for name, (size, digest) in PINNED.items():
        item = metadata[name]
        if (size, item.get("lfs", {}).get("sha256", item["blobId"])) != (item["size"], digest):
            raise RuntimeError(f"Pinned metadata mismatch: {name}")
    if shutil.disk_usage(dest).free < 4 * 1024**3:
        raise RuntimeError("At least 4 GiB of free space required for source and conversion")
    for name in FILES:
        meta = PINNED[name]
        path = dest / name
        if not path.exists():
            partial = dest / (name + ".partial")
            if partial.exists():
                raise RuntimeError(f"Existing partial file: {partial}; preserve it for manual review")
            print(f"Download {name}: {meta[0]} bytes", flush=True)
            with open_url(f"https://huggingface.co/{REPO}/resolve/{REV}/{name}") as r, partial.open("xb") as f:
                total = 0
                while True:
                    block = r.read(1024 * 1024)
                    if not block:
                        break
                    total += len(block)
                    if total > meta[0]:
                        raise RuntimeError("excessive download size")
                    f.write(block)
            if not validate(partial, meta):
                raise RuntimeError(f"Size/hash mismatch: {name}")
            partial.rename(path)
        if not validate(path, meta):
            raise RuntimeError(f"Existing file fails official digest: {path}")
        print(f"Verified {name}", flush=True)
    verify(dest)
    return 0

if __name__ == "__main__":
    if len(sys.argv) != 3 or sys.argv[1] not in ("--download", "--verify"):
        sys.exit("Usage: prepare_translation.py --download|--verify LOCAL_SOURCE_DIR")
    if sys.argv[1] == "--verify":
        verify(Path(sys.argv[2]).resolve())
        print("All source files match pinned revision.")
    else:
        sys.exit(prepare(Path(sys.argv[2]).resolve()))
