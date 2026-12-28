# Optional Windows OCR worker (local)

This executable uses the Windows-installed `Windows.Media.Ocr` engine with
a manually selected installed language (default `en-US`). It requires
neither an online service nor a downloaded OCR model. `--language=zh-Hans-CN`
requests a Windows OCR language; the worker prefers exact installed locale,
and only falls back within the same language and explicit script, never to
another one. Missing component reports `unavailable`; nothing is installed
automatically and there is no automatic language recognition.
The OS does not expose a separate OCR model-version number.
`--probe --language=...` reports requested/actual and installed tags;
`--list-languages` outputs just the installed tags for the dashboard.

The worker receives one Gray8 ROI over its private process pipe, writes one
versioned OCR1 binary reply, and exits. Request limits and result status
values come from `app/src/ocr/protocol.h`. It returns NFC UTF-8 source text,
clipped line bounding boxes, and an unavailable confidence marker (Windows
does not expose per-word confidence). No translation engine/model/tokenizer
is bundled: recognized source text is still returned with `no_model`.
Images and text are never written to temporary files or diagnostics. No
network fallback exists. `--fixture*` flags are for explicit synthetic tests
only; normal app launches pass no such flag.

## Build with installed Visual Studio 2022 + Windows SDK

From the repository root, in the Visual Studio Developer Command Prompt:

```cmd
cmake -S app/ocr-worker -B build-ocr-worker -G "Visual Studio 17 2022" -A x64 -DCMAKE_SYSTEM_VERSION=10.0.26100.0
cmake --build build-ocr-worker --config Release
build-ocr-worker\scrcpy-ocr-worker.exe --probe
python app/ocr-worker/test_worker.py build-ocr-worker/scrcpy-ocr-worker.exe
```

The optional `--text-smoke` test flag uses an existing Pillow installation
and Segoe UI to generate synthetic clear text in memory; nothing is saved.
Only a local, trusted worker executable should be configured/launched by
the SDL client. Older clients and clients without this optional worker can
continue their normal mirroring workflow.

## Optional offline text translation

`translate.py` is a separate one-shot adapter for an explicitly prepared
local **CTranslate2 INT8 M2M100 418M** model, on the CPU. It never downloads
files and has no Transformers, PyTorch, HTTP or other online fallback.
The local model directory must contain these artifacts from the same
checkpoint/conversion:

- `model.bin`, `config.json` (CTranslate2 model and metadata).
- `shared_vocabulary.json`, or both `source_vocabulary.json` and
  `target_vocabulary.json` (CTranslate2 converter vocabulary).
- `sentencepiece.bpe.model` and `vocab.json` (original M2M100 tokenizer).

The adapter validates the exact `__SOURCE__`/`__TARGET__` language tokens
against converted vocabulary, constructs source `[__SOURCE__, ...pieces,
</s>]`, requests `target_prefix=[[__TARGET__]]`, and accepts only a complete
result with that prefix and final EOS. Unknown and truncated tokens are
rejected. Source and target use M2M100's 100 language identifiers; target
`vi` is the default application selection. The same source/target is not a
translation and is rejected.

The application launches the trusted Python executable with isolated mode
and no bytecode files. When CTranslate2 and SentencePiece were installed into
an explicit local dependencies directory, pass its absolute path too:

```cmd
python.exe -I -B -S app\ocr-worker\translate.py --model C:\local\m2m100-int8 --runtime-dir C:\local\translation-runtime --source en --target vi
```

Send one bounded (32,768 bytes) UTF-8 document via private stdin, then close
stdin; read at most 65,536 UTF-8 bytes from stdout. The exit codes are
`0` complete result, `3` missing/invalid local model or runtime, `4`
unsupported language, and `5` malformed input/inference/protection failure.
On failure stdout is empty and the app must retain the original OCR text.

Line endings, tab separators, leading/trailing whitespace and recognized
technical literals (numbers, URLs, identifiers, code, filenames) are
preserved. Natural-language text is normalized to NFC. For a line with
protected literals, the adapter first verifies opaque placeholders exactly;
if the model drops/reorders them, it translates only the remaining natural
language fragments, reassembles the original literal strings and verifies
them again. This fallback may be less idiomatic around technical tokens but
never silently alters their contents. The runner caps tokens, calls and CPU
threads; it does not save content or inference caches. Third-party stdout
and stderr are suppressed, and only a successful result uses the private
output pipe.

Offline unit tests (no installed translation runtime/model needed):

```cmd
python.exe -I -B app\ocr-worker\test_translate.py -v
```


### Prepare/install the optional model explicitly

Pinned official checkpoint: [facebook/m2m100_418M revision 55c2e61](https://huggingface.co/facebook/m2m100_418M/tree/55c2e61bbf05dfb8d7abccdc3fae6fc8512fd636)
(model-card MIT metadata; review all notices before distributing). Only
pytorch_model.bin and its matching source tokenizer/config files are needed,
not the duplicate rust_model.ot. No automatic downloads at runtime.

The optional setup helper checks the exact revision, sizes and official
Git blob SHA1/LFS SHA256 before conversion. If downloading elsewhere, use
`--verify` offline for the source directory. Conversion uses local-only
CTranslate2 4.9.4, SentencePiece 0.2.3, Transformers 4.57.6 and PyTorch CPU
>=2.6 with trusted weights-only deserialization, no remote model code.

From the repository root (PowerShell, use the installed Python 3.13 x64):

```powershell
$py = "$env:LOCALAPPDATA\Programs\Python\Python313\python.exe"
# Only run the download after explicit authorization; ~1.94 GB weights.
& $py -I -B app/ocr-worker/prepare_translation.py --download build-ocr-translation/source
& $py -I -B app/ocr-worker/prepare_translation.py --verify build-ocr-translation/source
# Repo-local dependencies, no PATH/global Python modification.
& $py -m pip install --no-cache-dir --target build-ocr-translation/runtime ctranslate2==4.9.4 sentencepiece==0.2.3
& $py -m pip install --no-cache-dir --target build-ocr-translation/converter --index-url https://download.pytorch.org/whl/cpu torch==2.16.0+cpu
& $py -m pip install --no-cache-dir --target build-ocr-translation/transformers transformers==4.57.6
& $py -I -B -S app/ocr-worker/convert_translation.py build-ocr-translation/source build-ocr-translation/model build-ocr-translation/runtime build-ocr-translation/converter build-ocr-translation/transformers
```

For a trusted public-model archive prepared on another computer, use
`install_translation.py MODEL_ZIP EXPECTED_SHA256 NEW_MODEL_DIRECTORY`; it
checks archive SHA, no path traversal/links/overwrite, pinned source identity,
model/tokenizer and every converted file digest, then writes provenance last.
Keep only one runtime model; source and conversion-only dependencies are not
part of the app runtime. All build-* are ignored by Git. Launcher finds the
complete model under build-ocr-translation/model, runtime under
build-ocr-translation/runtime. Explicit local paths:
SCRCPY_TRANSLATE_PYTHON, SCRCPY_TRANSLATE_SCRIPT, SCRCPY_TRANSLATE_RUNTIME,
SCRCPY_TRANSLATE_MODEL. Restart the app/session after changing the model.

Run short real-model synthetic checks (no device required):
```powershell
& $py -B benchmarks/ocr/test_translation_real.py --model build-ocr-translation/model --runtime build-ocr-translation/runtime --out build-ocr-translation/real-smoke.json
```
