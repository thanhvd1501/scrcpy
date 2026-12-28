"""One-shot, offline M2M100 translation adapter.

The host writes UTF-8 to private stdin and reads UTF-8 from private stdout.
No remote API, Hugging Face runtime, model download, disk cache, or diagnostics
containing source text. A failure writes no response bytes; the host keeps OCR.
"""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import re
import sys
import unicodedata
from typing import Callable, Protocol

MAX_INPUT_BYTES = 32_768
MAX_OUTPUT_BYTES = 65_536
MAX_INPUT_TOKENS = 512
MAX_TOTAL_TOKENS = 4096
MAX_BACKEND_CALLS = 128
MAX_LINES = 128
MAX_JSON_BYTES = 16 * 1024 * 1024
MAX_MODEL_BYTES = 2 * 1024 * 1024 * 1024

# Exact source language IDs supported by M2M100, not arbitrary strings used
# as special-token prefixes. Also validate each ID in the converted vocab.
M2M_LANGUAGES = frozenset("""
af am ar ast az ba be bg bn br bs ca ceb cs cy da de el en es et fa ff fi fr fy
ga gd gl gu ha he hi hr ht hu hy id ig ilo is it ja jv ka kk km kn ko lb lg ln
lo lt lv mg mk ml mn mr ms my ne nl no ns oc or pa pl ps pt ro ru sd si sk sl
so sq sr ss su sv sw ta th tl tn tr uk ur uz vi wo xh yi yo zh zu
""".split())


class ModelUnavailable(Exception):
    pass


class UnsupportedLanguage(Exception):
    pass


class InferenceError(Exception):
    pass


class Backend(Protocol):
    def translate(self, text: str) -> str: ...


# Ordered alternatives: protect long code/URL/path constructs before their
# constituent identifiers/numbers. Tokens are preserved as literal strings,
# never normalized, reformatted, or sent to a remote processor.
PROTECTED = re.compile(
    r"`+[^`\r\n]*`+"
    r"|(?<![\w.+-])(?i:(?:[a-z][a-z0-9+.-]{0,31}://|www\.|mailto:)[^\s<>\"'`]+)"
    r"|(?<![\w.+-])[\w.+-]+@[\w.-]+\.[A-Za-z]{2,}(?!\w)"
    r"|(?i:[A-Z]:\\[^\s<>\"'`]+)"
    r"|(?<!\w)(?:~?/|\.{1,2}/)[A-Za-z0-9_.~%-]+(?:/[A-Za-z0-9_.~%-]+)*"
    r"|(?<!\w)[0-9a-fA-F]{8}-(?:[0-9a-fA-F]{4}-){3}[0-9a-fA-F]{12}(?!\w)"
    r"|(?<!\w)(?:[0-9a-fA-F]{0,4}:){2,}[0-9a-fA-F:.]+(?!\w)"
    r"|(?<!\w)--[A-Za-z][A-Za-z0-9_-]*(?:=[^\s<>\"'`]+)?"
    r"|(?<!\w)[@#][A-Za-z0-9_][A-Za-z0-9_.-]*"
    r"|(?<![\w.])[A-Za-z_][A-Za-z0-9_]*(?:\.[A-Za-z_][A-Za-z0-9_]*)*\([^()\r\n]*\)"
    r"|(?i:(?<!\w)(?:id|serial|sku|token|code|order[ \t]+id)[ \t]*[:#=][ \t]*[A-Za-z0-9][A-Za-z0-9_.:-]*)"
    r"|(?i:(?<![\w.-])[A-Z0-9_][A-Z0-9_.-]*\.(?:json|txt|md|py|exe|dll|js|ts|yaml|yml|xml|csv|png|jpg|jpeg|zip|apk|pdf|log)(?!\w))"
    r"|(?<!\w)(?:\+\d{1,3}[ .-]?)?\(?\d{2,4}\)?[ .-]\d{2,4}[ .-]\d{2,4}(?!\w)"
    r"|(?<![\w.-])(?=[A-Za-z0-9])(?=[A-Za-z0-9_.-]*\d)(?=[A-Za-z0-9_.-]*[A-Za-z])"
    r"[A-Za-z0-9][A-Za-z0-9_.-]*(?!\w)"
    r"|(?<!\w)[A-Za-z0-9]+(?:_[A-Za-z0-9]+)+(?!\w)"
    r"|(?<!\w)[A-Z]{2,}(?:-[A-Z0-9]{2,})+(?!\w)"
    r"|(?<!\w)[a-z][a-z0-9]*[A-Z][A-Za-z0-9]*(?!\w)"
    r"|(?<!\w)(?:API|ADB|CPU|GPU|USB|SDK|OCR|HUD|FPS|JSON|CSV|HTTP|HTTPS|HTML|"
    r"URL|UUID|PID|IP|CLI|RAM|VRAM|SQL|UTF-8|M2M100)(?!\w)"
    r"|(?<!\w)[+\-−]?(?:[$€£¥₫₹]\s*)?\d+(?:[.,:/\-]\d+)*"
    r"(?:[eE][+\-]?\d+)?(?:[ \t]?[%‰°₫€£$¥₹])?(?!\w)"
)
LINE_BREAK = re.compile(r"(\r\n|\n|\r|\u2028|\u2029)")
FENCE = re.compile(r"^[ \t]*(`{3,}|~{3,})")
CODE_LINE = re.compile(
    r"^[ \t]*(?:\$[ \t]+|PS\s+[^>]*>|[A-Za-z]:\\[^>]*>|"
    r"(?:adb|git|curl|wget|python(?:\.exe|3)?|pip|npm|pnpm|cargo|cmake|docker|"
    r"kubectl|powershell(?:\.exe)?|cmd(?:\.exe)?)[ \t]+\S)"
)
CODE_DECLARATION = re.compile(
    r"^[ \t]*(?:(?:const|let|var|return|import|from|def|class|fn|struct|function)\b.*[=;(){}\[\]]"
    r"|[A-Za-z_][A-Za-z0-9_.]*[ \t]*=[^=]|\{.*\}[ \t]*$)"
)
RESERVED_SPECIAL = re.compile(r"(?:^__\w+__$|^<[^>]+>$)")


def valid_text(text: str, *, multiline: bool) -> bool:
    return all(
        (multiline and c in ("\t", "\r", "\n", "\u2028", "\u2029"))
        or unicodedata.category(c) not in ("Cc", "Cs", "Zl", "Zp")
        for c in text
    )


def protected_values(text: str) -> list[str]:
    return [match.group() for match in PROTECTED.finditer(text)]


def split_padding(text: str) -> tuple[str, str, str]:
    start, end = 0, len(text)
    while start < end and text[start].isspace():
        start += 1
    while end > start and text[end - 1].isspace():
        end -= 1
    return text[:start], text[start:end], text[end:]


def has_natural_text(text: str) -> bool:
    # Symbols, whitespace and numeric/code-only input need no translation.
    # Don't require Latin: M2M100 also supports the installed zh recognizer.
    stripped = PROTECTED.sub("", text)
    return any(c.isalpha() for c in stripped)


class TranslationRun:
    def __init__(self, backend: Backend):
        self.backend = backend
        self.calls = 0

    def infer(self, text: str, *, placeholders: bool = False) -> str:
        self.calls += 1
        if self.calls > MAX_BACKEND_CALLS:
            raise InferenceError()
        text = unicodedata.normalize("NFC", text)
        result = self.backend.translate(text)
        if (not isinstance(result, str) or len(result)>MAX_OUTPUT_BYTES
                or not result.strip() or not valid_text(result, multiline=False)
                or len(result.encode("utf-8", "strict"))>MAX_OUTPUT_BYTES):
            raise InferenceError()
        result = unicodedata.normalize("NFC", result).strip()
        if not placeholders and protected_values(result):
            # The input of this path has no protected literal. A generated
            # number/identifier not in the source would be silent corruption.
            raise InferenceError()
        return result

    def fragment(self, text: str) -> str:
        if not has_natural_text(text):
            return text
        leading, core, trailing = split_padding(text)
        if not core:
            return text
        # Preserve tabs as exact formatting boundaries; never permit the
        # model to absorb them into spaces or put new line breaks in a cell.
        parts = re.split(r"(\t+)", core)
        out: list[str] = []
        for part in parts:
            if not part or part.startswith("\t") or not has_natural_text(part):
                out.append(part)
                continue
            left, value, right = split_padding(part)
            out.append(left + self.infer(value) + right)
        return leading + "".join(out) + trailing

    def line(self, text: str) -> str:
        if not has_natural_text(text):
            return text
        if CODE_LINE.match(text) or CODE_DECLARATION.match(text):
            return text
        # Unclosed inline code: keep the whole line untouched rather than
        # accidentally translate code tokens under ambiguous punctuation.
        if "`" in PROTECTED.sub("", text):
            return text
        # Tabular input is translated cell by cell while preserving delimiters.
        if "\t" in text:
            return "".join(self.line(p) if p and not p.startswith("\t") else p
                           for p in re.split(r"(\t+)", text))

        matches = list(PROTECTED.finditer(text))
        if not matches:
            return self.fragment(text)
        literals = [match.group() for match in matches]
        # Attempt whole-sentence translation with opaque placeholders first,
        # preserving grammatical context if the model retains every marker.
        # Never trust a model's reformatted/deleted/reordered marker.
        marker_root = "ZXQSCRCPYPROTECTX"
        while marker_root in text:
            marker_root += "X"
        markers = [f"{marker_root}{i:04d}QXZ" for i in range(len(matches))]
        if len(markers) > MAX_BACKEND_CALLS:
            raise InferenceError()
        parts: list[str] = []
        cursor = 0
        for match, marker in zip(matches, markers):
            parts.extend((text[cursor:match.start()], marker))
            cursor = match.end()
        parts.append(text[cursor:])
        left, core, right = split_padding("".join(parts))
        try:
            candidate = left + self.infer(core, placeholders=True) + right
            found = re.findall(re.escape(marker_root) + r"\d{4}QXZ", candidate)
            if found == markers:
                for marker, literal in zip(markers, literals):
                    candidate = candidate.replace(marker, literal, 1)
                if marker_root not in candidate and protected_values(candidate) == literals:
                    if "\t" not in candidate:
                        return candidate
        except InferenceError:
            pass  # safe segmented fallback, still bounded by call/token limits

        # Fallback intentionally translates only natural-language fragments
        # around protected spans; their literal contents and order are exact.
        out: list[str] = []
        cursor = 0
        for match in matches:
            out.append(self.fragment(text[cursor:match.start()]))
            out.append(match.group())
            cursor = match.end()
        out.append(self.fragment(text[cursor:]))
        candidate = "".join(out)
        if protected_values(candidate) != literals:
            raise InferenceError()
        return candidate

    def text(self, text: str) -> str:
        if not valid_text(text, multiline=True):
            raise InferenceError()
        if len(text.encode("utf-8", "strict")) > MAX_INPUT_BYTES:
            raise InferenceError()
        split = LINE_BREAK.split(text)
        if len(split) // 2 + 1 > MAX_LINES:
            raise InferenceError()
        result: list[str] = []
        fence: str | None = None
        for i, part in enumerate(split):
            if i % 2:
                result.append(part)
                continue
            marker = FENCE.match(part)
            if fence is not None:
                result.append(part)
                if marker and marker.group(1)[0] == fence[0] and len(marker.group(1)) >= len(fence):
                    fence = None
            elif marker:
                # Single-line fenced code (if any) is preserved as well.
                token = marker.group(1)
                if token not in part[marker.end():]:
                    fence = token
                result.append(part)
            else:
                result.append(self.line(part))
        joined = "".join(result)
        if (LINE_BREAK.findall(joined) != LINE_BREAK.findall(text)
                or not valid_text(joined, multiline=True)
                or len(joined.encode("utf-8", "strict")) > MAX_OUTPUT_BYTES
                or (text.strip() and not joined.strip())):
            raise InferenceError()
        return joined


def translate_text(text: str, backend: Backend) -> str:
    return TranslationRun(backend).text(text)


def local_directory(value: str) -> Path:
    try:
        path = Path(value)
        if not path.is_absolute() or value.startswith(("\\\\", "//")):
            raise ModelUnavailable()
        path = path.resolve(strict=True)
        if not path.is_dir() or str(path).startswith(("\\\\", "//")):
            raise ModelUnavailable()
        if os.name == "nt":
            # Reject mapped network drives as well as UNC shares. No model or
            # runtime library should be loaded from an online share.
            import ctypes
            drive_type = ctypes.windll.kernel32.GetDriveTypeW(str(path.anchor))
            if drive_type not in (2, 3, 5, 6):  # local removable/fixed/CD/RAM
                raise ModelUnavailable()
        return path
    except (OSError, ValueError):
        raise ModelUnavailable() from None


def artifact(root: Path, name: str, size_limit: int) -> Path:
    try:
        path = (root / name).resolve(strict=True)
        if not path.is_relative_to(root) or not path.is_file() or not 0 < path.stat().st_size <= size_limit:
            raise ModelUnavailable()
        return path
    except (OSError, ValueError):
        raise ModelUnavailable() from None


def read_json(root: Path, name: str):
    path = artifact(root, name, MAX_JSON_BYTES)
    try:
        with path.open("rb") as handle:
            data = handle.read(MAX_JSON_BYTES + 1)
        if len(data) > MAX_JSON_BYTES:
            raise ModelUnavailable()
        return json.loads(data)
    except (OSError, UnicodeError, ValueError):
        raise ModelUnavailable() from None


def vocabulary(data) -> set[str]:
    if isinstance(data, dict):
        tokens = data.keys()
        if any(not isinstance(i, int) or i < 0 for i in data.values()):
            raise ModelUnavailable()
    elif isinstance(data, list):
        tokens = data
    else:
        raise ModelUnavailable()
    if not all(isinstance(t, str) and t and "\x00" not in t for t in tokens):
        raise ModelUnavailable()
    result = set(tokens)
    if not result or len(result) != len(tokens):
        raise ModelUnavailable()
    return result


def model_metadata(root: Path, source: str, target: str) -> tuple[Path, set[str], set[str]]:
    artifact(root, "model.bin", MAX_MODEL_BYTES)
    if not isinstance(read_json(root, "config.json"), dict):
        raise ModelUnavailable()
    spm = artifact(root, "sentencepiece.bpe.model", 32 * 1024 * 1024)
    # Hugging Face M2M100 tokenizer metadata copied from the exact source
    # checkpoint. It defines the base vocabulary; language IDs are added
    # special tokens in the converted CT2 vocabulary.
    base = vocabulary(read_json(root, "vocab.json"))
    if not {"<s>", "</s>", "<pad>", "<unk>"}.issubset(base):
        raise ModelUnavailable()
    if (root / "shared_vocabulary.json").is_file():
        src_vocab = tgt_vocab = vocabulary(read_json(root, "shared_vocabulary.json"))
    else:
        src_vocab = vocabulary(read_json(root, "source_vocabulary.json"))
        tgt_vocab = vocabulary(read_json(root, "target_vocabulary.json"))
    if not {"</s>", "<unk>", "<pad>"}.issubset(src_vocab & tgt_vocab):
        raise ModelUnavailable()
    if f"__{source}__" not in src_vocab or f"__{target}__" not in tgt_vocab:
        raise UnsupportedLanguage()
    return spm, src_vocab, tgt_vocab


def check_languages(source: str, target: str) -> None:
    if source not in M2M_LANGUAGES or target not in M2M_LANGUAGES or source == target:
        raise UnsupportedLanguage()


class M2MBackend:
    def __init__(self, model: Path, source: str, target: str, runtime: Path | None):
        check_languages(source, target)
        spm, self.src_vocab, self.tgt_vocab = model_metadata(model, source, target)
        self.source = f"__{source}__"
        self.target = f"__{target}__"
        self.tokens = 0
        if runtime is not None:
            # Isolated Python (-I) ignores PYTHONPATH; explicitly authorized
            # repo-local runtime deps are loaded only from the validated dir.
            sys.path.insert(0, str(runtime))
        try:
            import ctranslate2
            import sentencepiece

            self.sp = sentencepiece.SentencePieceProcessor(model_file=str(spm))
            self.translator = ctranslate2.Translator(
                str(model), device="cpu", compute_type="int8", inter_threads=1,
                intra_threads=2)
        except Exception:
            raise ModelUnavailable() from None

    def translate(self, text: str) -> str:
        try:
            pieces = self.sp.encode(text, out_type=str)
            if not pieces or any(x not in self.src_vocab or RESERVED_SPECIAL.fullmatch(x) for x in pieces):
                raise InferenceError()
            source = [self.source, *pieces, "</s>"]
            self.tokens += len(source)
            if len(source) > MAX_INPUT_TOKENS or self.tokens > MAX_TOTAL_TOKENS:
                raise InferenceError()
            result = self.translator.translate_batch(
                [source], target_prefix=[[self.target]], beam_size=2,
                max_input_length=MAX_INPUT_TOKENS,
                max_decoding_length=min(512, max(32, len(source) * 4 + 32)),
                disable_unk=True, return_end_token=True)
            hypotheses = result[0].hypotheses
            if len(hypotheses) != 1:
                raise InferenceError()
            tokens = list(hypotheses[0])
            # M2M100 decoder prefix is a required real language token.
            # Require EOS as evidence that max_decoding_length did not
            # truncate the translation; never silently return partial text.
            if len(tokens) < 3 or tokens[0] != self.target or tokens[-1] != "</s>":
                raise InferenceError()
            target = tokens[1:-1]
            if any(t not in self.tgt_vocab or RESERVED_SPECIAL.fullmatch(t)
                   or self.sp.piece_to_id(t) == self.sp.unk_id() for t in target):
                raise InferenceError()
            return self.sp.decode(target)
        except InferenceError:
            raise
        except Exception:
            raise InferenceError() from None


class QuietParser(argparse.ArgumentParser):
    def error(self, message):
        raise InferenceError()


def parse_args(args: list[str]):
    parser = QuietParser(add_help=False, allow_abbrev=False)
    parser.add_argument("--model", required=True)
    parser.add_argument("--source", required=True)
    parser.add_argument("--target", required=True)
    parser.add_argument("--runtime-dir")
    return parser.parse_args(args)


def run(args: list[str], data: bytes,
        backend_factory: Callable[[Path, str, str, Path | None], Backend] = M2MBackend
        ) -> tuple[int, bytes]:
    try:
        opts = parse_args(args)
        check_languages(opts.source, opts.target)
        if len(data) > MAX_INPUT_BYTES:
            raise InferenceError()
        original = data.decode("utf-8", "strict")
        if not valid_text(original, multiline=True):
            raise InferenceError()
        model = local_directory(opts.model)
        runtime = local_directory(opts.runtime_dir) if opts.runtime_dir else None
        backend = backend_factory(model, opts.source, opts.target, runtime)
        translated = translate_text(original, backend)
        result = translated.encode("utf-8", "strict")
        if len(result) > MAX_OUTPUT_BYTES:
            raise InferenceError()
        return 0, result
    except UnsupportedLanguage:
        return 4, b""
    except ModelUnavailable:
        return 3, b""
    except Exception:
        return 5, b""


def cli() -> int:
    # Keep third-party Python/native logs out of the IPC, even on exceptions
    # or engine teardown. Only the duplicated original pipe receives the
    # complete successful result. The null device stores nothing.
    try:
        result_fd = os.dup(1)
        null_fd = os.open(os.devnull, os.O_WRONLY)
        os.dup2(null_fd, 1)
        os.dup2(null_fd, 2)
        os.close(null_fd)
        if os.name == "nt":
            import msvcrt
            msvcrt.setmode(0, os.O_BINARY)
            msvcrt.setmode(result_fd, os.O_BINARY)
    except OSError:
        return 5
    try:
        data = sys.stdin.buffer.read(MAX_INPUT_BYTES + 1)
        code, result = run(sys.argv[1:], data)
        if code == 0:
            view = memoryview(result)
            while view:
                n = os.write(result_fd, view)
                if n <= 0:
                    return 5
                view = view[n:]
        return code
    except Exception:
        return 5
    finally:
        os.close(result_fd)


if __name__ == "__main__":
    raise SystemExit(cli())
