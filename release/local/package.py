"""Assemble a local portable Windows x64 test candidate. No network, installation or publication."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tomllib
import zipfile

ROOT = Path(__file__).resolve().parents[2]
NAME = "scrcpy-win64-5.2-local-candidate"
FIXED_TIME = (1980, 1, 1, 0, 0, 0)
NOTICE = re.compile(r"^(license|licence|copying|copyright|notice|authors)(?:[._-]|$)", re.I)


def digest(path: Path) -> str:
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def run(argv: list[str], env: dict[str, str] | None = None) -> str:
    return subprocess.check_output(argv, cwd=ROOT, env=env, text=True, encoding="utf-8", errors="replace")


def fields(path: Path) -> dict[str, list[str]]:
    result: dict[str, list[str]] = {}
    key = None
    for line in path.read_text(encoding="utf-8").splitlines():
        if line.startswith("%") and line.endswith("%"):
            key = line.strip("%")
            result[key] = []
        elif line and key:
            result[key].append(line)
    return result


def safe_relative(path: str) -> Path:
    p = Path(path)
    if p.is_absolute() or p.drive or any(x in ("", "..", ".") for x in p.parts):
        raise ValueError(f"unsafe package path: {path!r}")
    return p


def inventory(toolchain: Path):
    packages, owners = {}, {}
    for desc in sorted((toolchain.parent / "var/lib/pacman/local").glob("*/desc")):
        d = fields(desc)
        name = d["NAME"][0]
        files = fields(desc.with_name("files")).get("FILES", [])
        packages[name] = {
            "version": d["VERSION"][0],
            "licenses_declared": d.get("LICENSE", []),
            "url": (d.get("URL") or [""])[0],
            "files": files,
        }
        for f in files:
            if not f.endswith("/"):
                owners[f.casefold()] = name
    return packages, owners


def source_version() -> dict[str, object]:
    h = hashlib.sha256()
    dirs = ["app/src", "app/data", "server/src", "engine/manager/src", "desktop/src", "desktop/qml", "desktop/profiles"]
    for name in dirs:
        for path in sorted((ROOT / name).rglob("*")):
            if path.is_file():
                rel = path.relative_to(ROOT).as_posix()
                h.update(rel.encode("utf-8") + b"\0" + bytes.fromhex(digest(path)))
    for name in ["engine/Cargo.lock", "engine/Cargo.toml", "engine/manager/Cargo.toml", "desktop/CMakeLists.txt",
                 "server/build.gradle", "meson.build", "meson_options.txt", "release/local/package.py"]:
        path = ROOT / name
        h.update(name.encode("utf-8") + b"\0" + bytes.fromhex(digest(path)))
    return {"base_commit": run(["git", "rev-parse", "HEAD"]).strip(), "working_tree_source_sha256": h.hexdigest(),
            "worktree_not_release_tag": True}


def archive(stage: Path, target: Path, prefix: str = NAME) -> str:
    if target.exists():
        raise FileExistsError(target)
    with zipfile.ZipFile(target, "x", compression=zipfile.ZIP_DEFLATED, compresslevel=6, allowZip64=True) as z:
        for path in sorted(p for p in stage.rglob("*") if p.is_file()):
            name = f"{prefix}/{path.relative_to(stage).as_posix()}"
            info = zipfile.ZipInfo(name, date_time=FIXED_TIME)
            info.compress_type = zipfile.ZIP_DEFLATED
            info.create_system = 3
            info.external_attr = 0o100644 << 16
            with path.open("rb") as src, z.open(info, "w", force_zip64=True) as dst:
                shutil.copyfileobj(src, dst, length=1024*1024)
    return digest(target)


def package(args) -> None:
    toolchain = args.toolchain.resolve(strict=True)
    bin_dir = toolchain / "bin"
    objdump = bin_dir / "objdump.exe"
    tool_env = dict(os.environ)
    tool_env["PATH"] = str(bin_dir) + os.pathsep + tool_env["PATH"]
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    stage = out / NAME
    target = out / (NAME + ".zip")
    if stage.exists() or target.exists():
        raise FileExistsError("candidate already exists; use a new --out, do not overwrite")
    stage.mkdir()
    packages, owners = inventory(toolchain)
    origins: dict[str, dict[str, str]] = {}

    def copy(src: Path, relative: str, origin: str) -> None:
        src = src.resolve(strict=True)
        p = stage / safe_relative(relative)
        if p.exists():
            if digest(p) != digest(src):
                raise RuntimeError(f"dependency collision: {relative}")
            return
        p.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(src, p)
        owner = ""
        try:
            rel = src.relative_to(toolchain.parent).as_posix()
        except ValueError:
            pass
        else:
            owner = owners.get(rel.casefold(), "")
            origin = f"MSYS2/{rel}"
        origins[p.relative_to(stage).as_posix()] = {"origin": origin, "package": owner}

    def text(relative: str, content: str) -> None:
        p = stage / safe_relative(relative)
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(content, encoding="utf-8", newline="\n")
        origins[p.relative_to(stage).as_posix()] = {"origin": "generated by local packager", "package": ""}

    # Exact tested binary/server pair; never pick a scrcpy from PATH.
    for src, target_name, label in (
        (args.native, "scrcpy.exe", "native release input"),
        (args.server, "scrcpy-server", "matching Android DEX from source"),
        (args.manager, "scrcpy-session.exe", "Rust manager release input"),
        (args.dashboard, "scrcpy-dashboard.exe", "Qt dashboard release input"),
        (args.demo, "scrcpy-dashboard-demo.exe", "synthetic peer release input"),
        (args.vcruntime, "vcruntime140.dll", "VS VC143 x64 app-local redistributable input"),
    ):
        copy(src, target_name, label)
    for name in ("adb.exe", "AdbWinApi.dll", "AdbWinUsbApi.dll"):
        copy(args.adb_dir / name, name, "existing scrcpy 5.1 bundled ADB, 37.0.4 runtime")
    for name in ("scrcpy.png", "disconnected.png", "scrcpy-noconsole.vbs", "open_a_terminal_here.bat"):
        copy(ROOT / "app/data" / name, name, "scrcpy source assets")
    copy(ROOT / "LICENSE", "LICENSE.txt", "scrcpy source license")
    # Use deploy mapping rather than mutate Qt DLL binaries. The relative qt.conf makes imports relocatable.
    mapping = run([str(bin_dir / "windeployqt6.exe"), "--dry-run", "--release", "--no-translations",
                   "--no-compiler-runtime", "--no-patchqt", "--no-system-d3d-compiler", "--no-system-dxc-compiler",
                   "--no-opengl-sw", "--skip-plugin-types", "qmltooling,generic", "--include-plugins", "qoffscreen",
                   "--qmldir", str(ROOT / "desktop/qml"), "--list", "mapping", str(args.dashboard.resolve())], tool_env)
    for line in mapping.splitlines():
        match = re.fullmatch(r'"([^"]+)"\s+"([^"]+)"', line.strip())
        if not match:
            if line.strip():
                raise RuntimeError(f"unexpected deploy mapping output: {line}")
            continue
        src, relative = match.groups()
        p = Path(src).resolve(strict=True)
        if not p.is_relative_to(toolchain):
            raise RuntimeError(f"deploy attempted source outside selected Qt toolchain: {p.name}")
        copy(p, relative, "Qt deployment mapping")
    if not (stage / "platforms/qoffscreen.dll").exists():
        copy(toolchain / "share/qt6/plugins/platforms/qoffscreen.dll", "platforms/qoffscreen.dll", "Qt offscreen smoke plugin")
    text("qt.conf", "[Paths]\nPrefix=.\nPlugins=.\nQmlImports=qml\n")
    # PE runtime closure. Prefer selected toolchain and ADB app-local DLLs; never copy OS DLLs.
    # Windows API-set and kernel dependencies are OS requirements, not redistributable.
    system = Path(os.environ["SystemRoot"]) / "System32"
    scanned: set[Path] = set()
    imports = {}
    while True:
        work = sorted(p for p in stage.rglob("*") if p.suffix.lower() in {".dll", ".exe"} and p not in scanned)
        if not work:
            break
        for path in work:
            scanned.add(path)
            calls = re.findall(r"DLL Name:\s*([^\r\n]+)", run([str(objdump), "-p", str(path)], tool_env))
            rel = path.relative_to(stage).as_posix()
            imports[rel] = sorted(set(x.strip().lower() for x in calls))
            for dependency in imports[rel]:
                if (stage / dependency).is_file() or (path.parent / dependency).is_file():
                    continue
                if dependency.startswith(("api-ms-win-", "ext-ms-win-")):
                    continue
                if (bin_dir / dependency).is_file():
                    copy(bin_dir / dependency, dependency, "MSYS2 transitive PE import")
                elif (system / dependency).is_file():
                    if dependency.startswith(("vcruntime", "msvcp", "concrt")):
                        raise RuntimeError(f"missing app-local VC runtime: {dependency}")
                else:
                    raise RuntimeError(f"missing dependency {dependency} for {rel}")
    package_names = sorted(set(x["package"] for x in origins.values()) - {""})
    package_report = {}
    for name in package_names:
        d = packages[name]
        notice_paths = []
        for f in d["files"]:
            if f.endswith("/") or "/share/licenses/" not in f:
                continue
            src = toolchain.parent / f
            if src.is_file():
                short = f.split("/share/licenses/", 1)[1]
                relative = f"licenses/msys2/{name}/{short}"
                copy(src, relative, "MSYS2 package license")
                notice_paths.append(Path(relative).as_posix())
        package_report[name] = {k: d[k] for k in ("version", "licenses_declared", "url")}
        package_report[name]["notice_files"] = notice_paths
    # Common GPL/LGPL texts aren't always installed in package-specific license directories.
    common = toolchain.parent / "usr/share/licenses/common"
    if common.exists():
        for p in sorted(common.rglob("*")):
            if p.is_file():
                copy(p, "licenses/common/" + p.relative_to(common).as_posix(), "MSYS2 common license text")
    rust_report = {}
    lock = tomllib.loads((ROOT / "engine/Cargo.lock").read_text("utf-8"))
    for c in lock["package"]:
        if not c.get("source", "").startswith("registry+"):
            continue
        ident = c["name"] + "-" + c["version"]
        candidates = sorted(args.cargo_sources.glob(f"*/{ident}"))
        if not candidates:
            rust_report[ident] = {"missing_cached_source": True, "registry_checksum": c.get("checksum", "")}
            continue
        source = candidates[0]
        manifest = tomllib.loads((source / "Cargo.toml").read_text("utf-8"))["package"]
        notices = []
        for p in sorted(source.iterdir()):
            if p.is_file() and NOTICE.match(p.name):
                relative = f"licenses/rust/{ident}/{p.name}"
                copy(p, relative, "Cargo registry crate notice")
                notices.append(relative)
        rust_report[ident] = {"licenses_declared": manifest.get("license", ""), "notice_files": notices,
                              "registry_checksum": c.get("checksum", "")}
    text("licenses/INVENTORY-GAPS.txt", """LOCAL TEST ONLY - DO NOT DISTRIBUTE
MSYS2 FFmpeg runtime and Qt dependencies are from installed toolchain packages.
Inventory metadata and available license texts are collected, not a legal clearance.
The MSYS2 FFmpeg build declares GPL-3.0-or-later; corresponding-source obligations
for this binary distribution and all copyleft/runtime modules are not fulfilled
by this archive. Verify matching source, build recipe, and distribution options.
Some packages declare SPDX licenses but ship no per-package notice file.
The ADB components are from an existing scrcpy 5.1 package (version 37.0.4);
the upstream Android platform-tools NOTICE and pinned archive receipt are absent.
VC runtime is app-local from the installed VS VC143 redistributable directory;
review Microsoft redistribution terms before external distribution.
Rust lock inventory is conservative and may include non-Windows/build-only crates.
Qt dynamic-link license options/third-party terms and source/relink obligations
need review. No clean VM test or signature is included.
""")
    text("README-LOCAL.txt", (ROOT / "release/local/README-package.txt").read_text("utf-8"))
    metadata = source_version()
    metadata.update({
        "candidate": NAME, "scrcpy_protocol": "5.2 (adaptive extension only on explicit opt-in; default fixed bitrate)",
        "platform": "Windows x64 (UCRT, OS graphics and USB drivers required)",
        "distribution_status": "LOCAL TEST ONLY; unreviewed notices/corresponding source; no publish",
        "build_inputs": {p: digest(stage / p) for p in ("scrcpy.exe", "scrcpy-server", "scrcpy-session.exe",
                         "scrcpy-dashboard.exe", "scrcpy-dashboard-demo.exe", "adb.exe", "AdbWinApi.dll", "AdbWinUsbApi.dll",
                         "vcruntime140.dll")},
        "msys2_packages": package_report, "rust_lock_packages": rust_report, "pe_imports": imports,
    })
    text("BUILD-MANIFEST.json", json.dumps(metadata, ensure_ascii=False, indent=2, sort_keys=True) + "\n")
    file_manifest = {}
    for p in sorted(stage.rglob("*")):
        if p.is_file():
            rel = p.relative_to(stage).as_posix()
            file_manifest[rel] = {"sha256": digest(p), "size": p.stat().st_size, **origins[rel]}
    text("FILES.json", json.dumps(file_manifest, ensure_ascii=False, indent=2, sort_keys=True) + "\n")
    checksums = "".join(f"{digest(p)}  {p.relative_to(stage).as_posix()}\n" for p in sorted(stage.rglob("*")) if p.is_file())
    text("SHA256SUMS.txt", checksums)
    print(f"Staged {len(file_manifest)+2} files, {sum(p.stat().st_size for p in stage.rglob('*') if p.is_file())} bytes")
    sha = archive(stage, target)
    target.with_suffix(".zip.sha256").write_text(f"{sha}  {target.name}\n", encoding="ascii")
    print(f"archive {target.name} sha256={sha}")
    print(f"dependency owners {len(package_names)}; Rust lock entries {len(rust_report)}")


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__)
    for arg in ("native", "server", "manager", "dashboard", "demo", "toolchain", "adb-dir", "vcruntime", "cargo-sources"):
        p.add_argument("--" + arg, required=True, type=Path)
    p.add_argument("--out", type=Path, default=Path(__file__).parent / "out")
    args = p.parse_args()
    if os.name != "nt":
        p.error("this local packager targets Windows")
    package(args)


if __name__ == "__main__":
    main()
