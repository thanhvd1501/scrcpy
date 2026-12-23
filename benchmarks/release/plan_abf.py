"""R05: offline, hash-bound A/B/F schedule; never executes ADB or the binaries."""
import argparse
import hashlib
import json
from pathlib import Path, PurePosixPath
import sys
from zipfile import BadZipFile, ZipFile

STOCK_CLIENT = "abafff68c165a07fbf1f880a23bbdbadc17a6640d53fa9841aeba9093b6f4818"
STOCK_SERVER = "24c077cb675b72adfa759e9d46a561585201a999fba172e196de85c71aae7e56"
CASES = (("A", "USB"), ("B", "LAN, unshaped"),
         ("F-jitter10", "LAN, added jitter 10 ms"), ("F-jitter30", "LAN, added jitter 30 ms"),
         ("F-loss1", "LAN, loss 1%"), ("F-loss3", "LAN, loss 3%"),
         ("F-rate6", "LAN, rate cap 6 Mbps"))


def digest(fp):
    sha = hashlib.sha256()
    for block in iter(lambda: fp.read(1024*1024), b""):
        sha.update(block)
    return sha.hexdigest()


def file_digest(path):
    with path.open("rb") as fp:
        return digest(fp)


def schedule(archive, candidate_dir, stock_exe, stock_jar, archive_sha):
    # The stock hashes are pinned to this project's actual B02 Windows baseline.
    if file_digest(stock_exe) != STOCK_CLIENT or file_digest(stock_jar) != STOCK_SERVER:
        raise ValueError("incorrect stock B02 client/server")
    actual_sha = file_digest(archive)
    if actual_sha != archive_sha.lower():
        raise ValueError("candidate ZIP hash differs from approved local manifest")
    with ZipFile(archive) as z:
        hashes = {}
        for name in ("scrcpy.exe", "scrcpy-server"):
            files = [f for f in z.infolist() if PurePosixPath(f.filename).name.casefold() == name]
            if len(files) != 1:
                raise ValueError(f"ZIP must contain exactly one {name}")
            with z.open(files[0]) as fp:
                zipped = digest(fp)
            if zipped != file_digest(candidate_dir / name):
                raise ValueError(f"extracted {name} does not match ZIP")
            hashes[name] = zipped
    return make_plan(actual_sha, hashes)


def make_plan(archive_sha, hashes):
    return {"schema": 1, "mode": "schedule_only", "measured_runs": 0,
            "candidate": {"zip_sha256": archive_sha, **hashes},
            "stock": {"scrcpy.exe": STOCK_CLIENT, "scrcpy-server": STOCK_SERVER},
            "argv_shared": ["--video-codec=h264", "--max-size=1920", "--max-fps=60",
                            "--video-bit-rate=12M", "--video-buffer=0", "--hwdec=auto",
                            "--no-audio", "--print-fps"],
            "units": [{"case": case, "transport": transport, "pair": i+1,
                       "warmup_s": 30, "measurement_s": 120,
                       "order": ["stock","candidate"] if i%2 == 0 else ["candidate","stock"]}
                      for case, transport in CASES for i in range(5)],
            "requires": ["consent for physical runs; same synthetic content on both builds",
                         "verify correct ADB transport, pair-specific server path, selector and actual codec",
                         "F: change one condition only on dedicated test link; restore after each pair",
                         "record device alias, metrics, image checks, exceptions, cleanup; no private data"]}


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("candidate_zip", type=Path)
    ap.add_argument("extracted_root", type=Path, help="directory containing scrcpy.exe and scrcpy-server")
    ap.add_argument("stock_exe", type=Path)
    ap.add_argument("stock_server", type=Path)
    ap.add_argument("--zip-sha256", required=True, help="expected local candidate archive SHA-256")
    ap.add_argument("--out", type=Path, help="optional new plan file; existing files are never replaced")
    args = ap.parse_args()
    try:
        plan = schedule(args.candidate_zip, args.extracted_root, args.stock_exe, args.stock_server, args.zip_sha256)
        if args.out:
            with args.out.open("x", encoding="utf-8") as fp:
                json.dump(plan, fp, indent=2); fp.write("\n")
            print("Prepared 35 matched pairs; executed 0. No device/ADB interaction.")
        else:
            print(json.dumps(plan, indent=2))
    except (OSError, ValueError, RuntimeError, BadZipFile) as e:
        sys.exit(f"plan refused: {e}")


if __name__ == "__main__":
    main()
