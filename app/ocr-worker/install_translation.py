"""Install a verified, locally transferred *public model* archive, never OCR data.
Explicit setup tool, not called by Studio. Refuses overwrite, unsafe ZIP paths,
unexpected bytes, missing provenance and mismatched official model/tokenizer.
"""
import hashlib
import json
from pathlib import Path
import shutil
import stat
import sys
import zipfile

MODEL = "facebook/m2m100_418M"
REVISION = "55c2e61bbf05dfb8d7abccdc3fae6fc8512fd636"
WEIGHTS_SHA = "d907ea45e4e4b9db163382a6674f6218b3c59566fe06d77f4055c208b4e87ed1"
TOKENIZER_SHA = "d8f7c76ed2a5e0822be39f0a4f95a55eb19c78f4593ce609e2edbc2aea4d380a"
MAX_TOTAL = 750 * 1024**2
PROVENANCE = "model-provenance.json"

def sha(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f,"sha256").hexdigest()

def install(archive, expected_sha, destination):
    if destination.exists():
        raise RuntimeError("Destination exists; refusing overwrite.")
    if sha(archive) != expected_sha.lower():
        raise RuntimeError("Transfer archive SHA256 mismatch")
    if shutil.disk_usage(destination.parent).free < MAX_TOTAL:
        raise RuntimeError("Insufficient free disk for model")
    with zipfile.ZipFile(archive) as z:
        infos = z.infolist()
        names = [i.filename for i in infos]
        if not 3 <= len(names) <= 32 or len(set(x.casefold() for x in names)) != len(names):
            raise RuntimeError("Unexpected or duplicate archive entries")
        for i in infos:
            name=i.filename
            if (not name or any(c not in "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._" for c in name)
                or name in (".","..") or i.is_dir() or stat.S_ISLNK(i.external_attr >> 16)
                or i.flag_bits & 1 or i.file_size <= 0):
                raise RuntimeError("Unsafe archive entry")
        if sum(i.file_size for i in infos)>MAX_TOTAL:
            raise RuntimeError("Archive exceeds expected model size")
        if PROVENANCE not in names or z.getinfo(PROVENANCE).file_size>64*1024:
            raise RuntimeError("Missing or excessive provenance")
        manifest=json.loads(z.read(PROVENANCE))
        if (manifest.get("model")!=MODEL or manifest.get("revision")!=REVISION
            or manifest.get("license_metadata")!="mit" or manifest.get("quantization")!="int8"
            or manifest.get("ctranslate2")!="4.9.4"):
            raise RuntimeError("Incorrect model identity/quantization")
        src=manifest["source"]
        if src["pytorch_model.bin"]!={"bytes":1935796948,"sha256":WEIGHTS_SHA} or src["sentencepiece.bpe.model"]!={"bytes":2423393,"sha256":TOKENIZER_SHA}:
            raise RuntimeError("Source does not match official pinned digest")
        files=manifest["files"]
        if set(names)!=(set(files)|{PROVENANCE}):
            raise RuntimeError("Archive contents do not match manifest")
        if not {"model.bin","config.json","sentencepiece.bpe.model","vocab.json"}<=files.keys() or (
            "shared_vocabulary.json" not in files and not {"source_vocabulary.json","target_vocabulary.json"}<=files.keys()):
            raise RuntimeError("Missing runtime artifact")
        if files["sentencepiece.bpe.model"]["sha256"]!=TOKENIZER_SHA:
            raise RuntimeError("Tokenizer digest mismatch")
        destination.mkdir()
        # Only this newly created destination is touched. A failing install is
        # never launched because manifest/ready marker is written last.
        for i in infos:
            if i.filename==PROVENANCE:
                continue
            record=files[i.filename]
            if record["bytes"]!=i.file_size:
                raise RuntimeError("Manifest size mismatch")
            path=destination/i.filename
            with z.open(i) as f, path.open("xb") as out:
                digest=hashlib.sha256()
                read=0
                while True:
                    chunk=f.read(1024*1024)
                    if not chunk:
                        break
                    read+=len(chunk)
                    if read>i.file_size:
                        raise RuntimeError("Excess data")
                    out.write(chunk)
                    digest.update(chunk)
            if read!=i.file_size or digest.hexdigest()!=record["sha256"]:
                raise RuntimeError("Installed digest mismatch")
        (destination/PROVENANCE).write_bytes(z.read(PROVENANCE))
    print(f"Verified and installed {len(files)} model files, {sum(x['bytes'] for x in files.values())} bytes")
if __name__=="__main__":
    if len(sys.argv)!=4:
        sys.exit("Usage: install_translation.py MODEL_ZIP EXPECTED_SHA256 NEW_MODEL_DIRECTORY")
    install(Path(sys.argv[1]).resolve(),sys.argv[2],Path(sys.argv[3]).resolve())
