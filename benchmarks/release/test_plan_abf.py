from pathlib import Path
from tempfile import TemporaryDirectory
from unittest import TestCase, main
from unittest.mock import patch
from zipfile import ZipFile

import plan_abf as p


class ABF(TestCase):
    def setUp(self):
        d = TemporaryDirectory(); self.addCleanup(d.cleanup)
        self.root = Path(d.name)
        for name, data in (("stock.exe",b"old"),("stock.jar",b"a"),
                           ("scrcpy.exe",b"new"),("scrcpy-server",b"b")):
            (self.root / name).write_bytes(data)
        self.exe = self.root / "stock.exe"; self.jar = self.root / "stock.jar"
        for name, path in (("STOCK_CLIENT",self.exe),("STOCK_SERVER",self.jar)):
            stub = patch.object(p, name, p.file_digest(path)); stub.start(); self.addCleanup(stub.stop)
        self.zip = self.root / "out.zip"
        with ZipFile(self.zip,"w") as z:
            for name in ("scrcpy.exe","scrcpy-server"):
                z.write(self.root / name, "candidate/"+name)
        self.sha = p.file_digest(self.zip)

    def plan(self):
        return p.schedule(self.zip,self.root,self.exe,self.jar,self.sha)

    def test_no_observations_and_alternates(self):
        o = self.plan()
        self.assertEqual(o["measured_runs"],0)
        self.assertEqual(len(o["units"]),35)
        self.assertEqual(o["units"][0]["order"],o["units"][1]["order"][::-1])

    def test_wrong_stock(self):
        self.jar.write_bytes(b"wrong")
        with self.assertRaisesRegex(ValueError,"stock"): self.plan()

    def test_wrong_zip(self):
        self.sha = "0"*64
        with self.assertRaisesRegex(ValueError,"ZIP"): self.plan()

    def test_extraction_differs(self):
        (self.root/"scrcpy.exe").write_bytes(b"other")
        with self.assertRaisesRegex(ValueError,"extracted"): self.plan()

    def test_duplicate_entry_refused(self):
        with ZipFile(self.zip,"a") as z: z.writestr("other/scrcpy.exe",b"new")
        self.sha = p.file_digest(self.zip)
        with self.assertRaisesRegex(ValueError,"exactly one"): self.plan()


if __name__ == "__main__":
    main()
