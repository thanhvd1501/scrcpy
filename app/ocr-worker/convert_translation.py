"""Offline conversion of the pinned public M2M100 checkpoint, explicit setup.
Execute with trusted project-local dependencies; never invoked at runtime.
"""
import hashlib
import json
import os
from pathlib import Path
import shutil
import sys

def main():
    if len(sys.argv) not in (5,6):
        sys.exit("Usage: convert_translation.py SOURCE OUTPUT RUNTIME_DIR CONVERTER_DIR [TRANSFORMERS_DIR]")
    source, output, runtime, converter = [Path(p).resolve() for p in sys.argv[1:5]]
    dependencies = [runtime, converter] + ([Path(sys.argv[5]).resolve()] if len(sys.argv)==6 else [])
    if output.exists():
        raise RuntimeError("Output already exists; preserve it and choose another directory")
    # Import only the known preparation helper beside this script in -I mode.
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from prepare_translation import verify
    provenance = verify(source)
    # Runtime and converter are explicit, separate build-only paths.
    for d in dependencies:
        if not d.is_dir():
            raise RuntimeError("Missing project-local dependency directory")
    sys.path[:0] = [str(d) for d in dependencies]
    os.environ.update(HF_HUB_OFFLINE="1", TRANSFORMERS_OFFLINE="1",
                      HF_HUB_DISABLE_TELEMETRY="1", HF_HUB_DISABLE_IMPLICIT_TOKEN="1",
                      OMP_NUM_THREADS="2", MKL_NUM_THREADS="2")
    import ctranslate2
    import torch
    import transformers
    import sentencepiece
    # Transformers uses weights-only loading for this checkpoint; require the
    # patched safe loader. Never set trust_remote_code or weights_only=False.
    version = tuple(int(x) for x in torch.__version__.split("+")[0].split(".")[:2])
    if version < (2,6):
        raise RuntimeError("PyTorch >= 2.6 required for weights-only load")
    if ctranslate2.__version__ != "4.9.4" or transformers.__version__ != "4.57.6" or sentencepiece.__version__ != "0.2.3":
        raise RuntimeError("Unexpected converter/runtime version")
    from ctranslate2.converters import TransformersConverter
    if shutil.disk_usage(output.parent).free < 1024**3:
        raise RuntimeError("Insufficient disk space for quantized model")
    converter_obj = TransformersConverter(str(source), trust_remote_code=False,
               copy_files=["sentencepiece.bpe.model","vocab.json","README.md","source-provenance.json"])
    converter_obj.convert(str(output), quantization="int8")
    files={}
    for path in sorted(output.iterdir()):
        if path.is_file():
            with path.open("rb") as stream:
                digest=hashlib.file_digest(stream,"sha256").hexdigest()
            files[path.name]={"bytes":path.stat().st_size,"sha256":digest}
    if "model.bin" not in files or "config.json" not in files or "sentencepiece.bpe.model" not in files:
        raise RuntimeError("Incomplete conversion")
    if "shared_vocabulary.json" not in files and not {"source_vocabulary.json","target_vocabulary.json"}<=files.keys():
        raise RuntimeError("Missing converted vocabulary")
    record={"model":provenance["model"],"revision":provenance["revision"],
            "license_metadata":provenance["license_metadata"],"source":provenance["files"],
            "quantization":"int8","ctranslate2":ctranslate2.__version__,
            "transformers":transformers.__version__,"torch":torch.__version__,
            "sentencepiece":sentencepiece.__version__,"files":files}
    (output/"model-provenance.json").write_text(json.dumps(record,indent=2)+"\n",encoding="utf-8")
    print("Converted bytes:",sum(v["bytes"] for v in files.values()))

if __name__=="__main__":
    main()
