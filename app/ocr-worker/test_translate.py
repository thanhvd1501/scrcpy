"""Pure unit tests for offline adapter. All translator results here are synthetic."""
from __future__ import annotations

import importlib.util
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import types
import unittest
from unittest.mock import patch

HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("scrcpy_translate", HERE / "translate.py")
t = importlib.util.module_from_spec(spec)
spec.loader.exec_module(t)


class Fake:
    def __init__(self, behavior="preserve"):
        self.behavior = behavior
        self.calls = []

    def translate(self, text):
        self.calls.append(text)
        if "ZXQSCRCPYPROTECTX" in text:
            if self.behavior == "drop":
                return "broken 999"
            if self.behavior == "reorder":
                markers = re.findall(r"ZXQSCRCPYPROTECTX\d{4}QXZ", text)
                return " ".join(reversed(markers))
        if self.behavior == "hallucinate":
            return "unexpected 999"
        if self.behavior == "oversize":
            return "a" * (t.MAX_OUTPUT_BYTES + 1)
        if self.behavior == "newline":
            return "new\nline"
        return (text.replace("Hello", "Xin ch\u00e0o")
                    .replace("World", "Th\u1ebf gi\u1edbi")
                    .replace("Order", "\u0110\u01a1n")
                    .replace("requires", "c\u1ea7n")
                    .replace("see", "xem")
                    .replace("and", "v\u00e0")
                    .replace("Cafe", "Cafe\u0301"))


def fake_factory(backend):
    return lambda *args: backend


class AdapterTest(unittest.TestCase):
    def test_context_preserving_protected_literals(self):
        text = ("Order ID: ABCDEF requires $1,250.00, see "
                "https://example.test/a?q=99 and `foo(3)` and A1-234 "
                "and C:\\tools\\v5.exe and report.json.")
        backend = Fake()
        output = t.translate_text(text, backend)
        self.assertNotEqual(output, text)
        self.assertEqual(t.protected_values(output), t.protected_values(text))
        self.assertEqual(len(backend.calls), 1)
        for literal in ("ID: ABCDEF", "$1,250.00", "https://example.test/a?q=99",
                        "`foo(3)`", "A1-234", "C:\\tools\\v5.exe", "report.json"):
            self.assertIn(literal, output)
        self.assertNotIn("ZXQSCRCPYPROTECTX", output)

    def test_lost_or_reordered_markers_fallback(self):
        text = "Hello A1-234 and 23.7% and https://example.test/path"
        for behavior in ("drop", "reorder"):
            with self.subTest(behavior=behavior):
                backend = Fake(behavior)
                output = t.translate_text(text, backend)
                self.assertIn("Xin ch\u00e0o", output)
                self.assertEqual(t.protected_values(output), t.protected_values(text))
                self.assertGreater(len(backend.calls), 1)
                self.assertNotIn("999", output)

    def test_line_endings_tabs_nfc_and_code(self):
        text = ("  Hello\tWorld  \r\nCafe\r\n"
                "```py\ncount = 7\nprint('Hi')\n```\n"
                "adb shell input 1 2 3\rHello\u2028World\u2029"
                "code: Test-ABC 42\n")
        backend = Fake()
        result = t.translate_text(text, backend)
        self.assertEqual(t.LINE_BREAK.findall(result), t.LINE_BREAK.findall(text))
        self.assertIn("  Xin ch\u00e0o\tTh\u1ebf gi\u1edbi  ", result)
        self.assertIn("Caf\u00e9", result)
        self.assertIn("```py\ncount = 7\nprint('Hi')\n```", result)
        self.assertIn("adb shell input 1 2 3", result)
        self.assertIn("code: Test-ABC 42", result)
        self.assertNotIn("count = 7", backend.calls)

    def test_nontranslation_and_controls(self):
        fake = Fake()
        text = "  0.00\nhttps://example.test/x\n`x = 1`\nABC-123\n"
        self.assertEqual(t.translate_text(text, fake), text)
        self.assertEqual(fake.calls, [])
        with self.assertRaises(t.InferenceError):
            t.translate_text("bad\x00input", fake)
        with self.assertRaises(t.InferenceError):
            t.translate_text("Hello", Fake("hallucinate"))
        with self.assertRaises(t.InferenceError):
            t.translate_text("Hello", Fake("newline"))

    def test_exit_codes_output_fail_closed(self):
        with tempfile.TemporaryDirectory() as temp:
            model = str(Path(temp).resolve())
            args = ["--model", model, "--source", "en", "--target", "vi"]
            fake = fake_factory(Fake())
            self.assertEqual(t.run(args, b"Hello", fake), (0, "Xin ch\u00e0o".encode()))
            for target in ("fr", "zh", "ja", "zu", "ast"):
                self.assertEqual(t.run([*args[:-1], target], b"Hello", fake)[0], 0)
            for target in ("zz", "en"):
                self.assertEqual(t.run([*args[:-1], target], b"Hello", fake), (4, b""))
            self.assertEqual(t.run(args, b"\xff", fake), (5, b""))
            self.assertEqual(t.run(args, b"x"*32769, fake), (5, b""))
            self.assertEqual(t.run(args, b"\"\0", fake), (5, b""))
            self.assertEqual(t.run(args, b"x\n"*129, fake), (5, b""))
            self.assertEqual(t.run(args, b"Hello", fake_factory(Fake("oversize"))), (5, b""))
            self.assertEqual(t.run(args, b"Hello", fake_factory(Fake("hallucinate"))), (5, b""))
            missing = str(Path(temp) / "missing")
            self.assertEqual(t.run(["--model", missing, "--source", "en", "--target", "vi"],
                                   b"Hello", fake), (3, b""))
            self.assertEqual(t.run(args, b"Hello"), (3, b""))  # no actual model
            self.assertEqual(t.run([*args, "--runtime-dir", missing], b"Hello", fake), (3, b""))

    def test_command_line_error_no_diagnostics(self):
        with tempfile.TemporaryDirectory() as temp:
            result = subprocess.run([sys.executable, "-I", "-B", str(HERE / "translate.py"),
                                     "--model", temp, "--source", "en", "--target", "vi"],
                                    input=b"private synthetic text", capture_output=True, timeout=5)
            self.assertEqual((result.returncode, result.stdout, result.stderr), (3, b"", b""))


class M2MDialectTest(unittest.TestCase):
    def test_exact_language_and_eos_contract(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            base = ["<s>", "</s>", "<pad>", "<unk>", "\u2581hello", "\u2581bonjour"]
            (root / "model.bin").write_bytes(b"fake")
            (root / "config.json").write_text("{}")
            (root / "sentencepiece.bpe.model").write_bytes(b"fake")
            (root / "vocab.json").write_text(json.dumps({k:i for i,k in enumerate(base)}))
            (root / "shared_vocabulary.json").write_text(json.dumps(base + ["__en__", "__fr__", "__vi__"]))

            class SP:
                def __init__(self, **kw):
                    self.kw = kw
                def encode(self, text, **kw):
                    return ["\u2581hello"]
                def piece_to_id(self, piece):
                    return base.index(piece) if piece in base else 3
                def unk_id(self):
                    return 3
                def decode(self, target):
                    if target != ["\u2581bonjour"]:
                        raise AssertionError(target)
                    return "bonjour"

            class CT:
                def __init__(self, path, **kw):
                    self.path, self.kw = path, kw
                    self.hypothesis = ["__fr__", "\u2581bonjour", "</s>"]
                def translate_batch(self, source, **kw):
                    self.source, self.options = source, kw
                    return [types.SimpleNamespace(hypotheses=[self.hypothesis])]

            with patch.dict(sys.modules, {
                "ctranslate2": types.SimpleNamespace(Translator=CT),
                "sentencepiece": types.SimpleNamespace(SentencePieceProcessor=SP),
            }):
                backend = t.M2MBackend(root.resolve(), "en", "fr", None)
                self.assertEqual(backend.translate("hello"), "bonjour")
                self.assertEqual(backend.translator.source, [["__en__", "\u2581hello", "</s>"]])
                self.assertEqual(backend.translator.options["target_prefix"], [["__fr__"]])
                self.assertTrue(backend.translator.options["return_end_token"])
                self.assertEqual(backend.translator.kw["compute_type"], "int8")
                self.assertEqual(backend.translator.kw["intra_threads"], 2)
                backend.translator.hypothesis = ["__fr__", "\u2581bonjour"]
                with self.assertRaises(t.InferenceError):
                    backend.translate("hello")
                backend.translator.hypothesis = ["__vi__", "\u2581bonjour", "</s>"]
                with self.assertRaises(t.InferenceError):
                    backend.translate("hello")
                backend.translator.hypothesis = ["__fr__", "<unk>", "</s>"]
                with self.assertRaises(t.InferenceError):
                    backend.translate("hello")
                with self.assertRaises(t.UnsupportedLanguage):
                    t.M2MBackend(root.resolve(), "en", "zh", None)


if __name__ == "__main__":
    unittest.main()
