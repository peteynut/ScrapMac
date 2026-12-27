#!/usr/bin/env python3
"""Build the private macOS ARM64 runtime on the packaging machine.

The installed app uses bin/python3 -I -B. Downloads, pip, Homebrew, Xcode and
the packaging machine's Python are not part of that launch path.
"""
import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile
from urllib.parse import unquote, urlsplit
import zipfile


HERE = Path(__file__).resolve().parent
TOOLS = HERE.parent.parent / "standalone-tools"
STDLIB = Path("lib/python3.13")
# SHA-256 from the Astral release asset and PyPI JSON for these exact wheels.
ARTIFACTS = (
    ("https://github.com/astral-sh/python-build-standalone/releases/download/20261215/"
     "cpython-3.13.18%2B20261215-aarch64-apple-darwin-install_only_stripped.tar.gz",
     "d48c41b0e03bb060c3a87e18b00e4b1947671fb0286fa6c9066e1637f40c82c8"),
    ("https://files.pythonhosted.org/packages/54/93/7b8fb02661d47a2822d5b640df804ef310417144af02e6db3446f174c4b5/"
     "capstone-5.0.6-py3-none-macosx_11_0_arm64.whl",
     "e0b87b283905e4fc43635ca04cf26f4a5d9e8375852e5464d38938f3a28c207a"),
    ("https://files.pythonhosted.org/packages/18/5d/4f0589375a3b43415b872b213bef184e2a7ad526e17cc047bca60bf6370c/"
     "lief-0.16.6-cp313-cp313-macosx_11_0_arm64.whl",
     "4f280296429164710c8c7293a6db92362f0e9ff8e9fa43da995d93ecbe64ec8d"),
)


def fetch(cache, url, expected, offline):
    name = unquote(Path(urlsplit(url).path).name)
    path = cache / name
    with tempfile.TemporaryDirectory(dir=cache) as tmp:
        source = path
        if not path.is_file():
            if offline:
                raise SystemExit(f"Missing cached {name}")
            source = Path(tmp) / name
            subprocess.run(["/usr/bin/curl", "-q", "-fsSL", "--proto", "=https", "--retry", "2",
                            "--output", source, url], check=True)
        if hashlib.sha256(source.read_bytes()).hexdigest() != expected:
            raise SystemExit(f"SHA-256 mismatch for {name}")
        if source != path:
            source.replace(path)
    return path


def unpack(root, python, *wheels):
    # The macOS PBS executable links Python statically. Extract regular files
    # only, omitting development files, package management and the Tcl/Tk GUI.
    omit = {"idlelib", "tkinter", "turtledemo", "turtle.py", "site-packages",
            "ensurepip", "venv", "config-3.13-darwin", "test"}
    with tarfile.open(python, "r:gz") as archive:
        for item in archive:
            if not item.isfile():
                continue
            name = Path(item.name)
            if name == Path("python/bin/python3.13"):
                relative = Path("bin/python3")
            elif name.parts[:3] == ("python", "lib", "python3.13"):
                if (name.parts[3] in omit or "__pycache__" in name.parts
                        or name.name.startswith(("_tkinter.", "_xxtestfuzz."))):
                    continue
                relative = name.relative_to("python")
            else:
                continue
            if ".." in relative.parts:
                raise ValueError(f"Unexpected archive path {relative}")
            target = root / relative
            target.parent.mkdir(parents=True, exist_ok=True)
            with archive.extractfile(item) as data, target.open("xb") as out:
                shutil.copyfileobj(data, out)
    (root / "bin/python3").chmod(0o755)
    site = root / STDLIB / "site-packages"
    for wheel in wheels:
        with zipfile.ZipFile(wheel) as archive:
            for member in archive.infolist():
                path = Path(member.filename)
                if path.is_absolute() or ".." in path.parts or path.parts[0].endswith(".data"):
                    raise ValueError(f"Unexpected wheel path {path}")
                archive.extract(member, site)
    for file in root.rglob("*"):
        if file.suffix in {".so", ".dylib"}:
            file.chmod(0o755)
    shutil.copyfile(HERE / "python-notices.txt", root / "ThirdPartyNotices.txt")


PROBE = r"""
import ctypes, hashlib, importlib.metadata, multiprocessing, platform
import sqlite3, ssl, sys, zipfile
from pathlib import Path
import capstone, lief
root = Path(sys.argv[1]).resolve()
assert sys.version_info[:3] == (3,13,18) and platform.machine() == 'arm64'
assert Path(sys.prefix).resolve() == root and sys.flags.isolated and sys.dont_write_bytecode
assert all(Path(p).resolve().is_relative_to(root) for p in sys.path)
for module, expected in ((capstone, "5.0.6"), (lief, "0.16.6")):
    assert importlib.metadata.version(module.__name__) == expected
    assert Path(module.__file__).resolve().is_relative_to(root)
assert Path(capstone._cs._name).resolve().is_relative_to(root)
assert capstone.cs_version()[:2] == (5,0)
assert lief.PE and lief.MachO
assert sqlite3.connect(':memory:').execute('select 1').fetchone() == (1,)
print(f"Verified isolated ARM64 Python {platform.python_version()}, capstone 5.0.6 and lief 0.16.6")
"""


def verify(root):
    exe = root / "bin/python3"
    binaries = [exe] + sorted(p for p in root.rglob("*") if p.suffix in {".so", ".dylib"})
    if any(p.is_symlink() for p in root.rglob("*")):
        raise ValueError("The runtime must contain regular files only")
    subprocess.run(["/usr/bin/codesign", "--verify", "--strict", *binaries], check=True)
    details = subprocess.check_output(["/usr/bin/otool", "-L", *binaries], text=True)
    for line in details.splitlines():
        if not line.startswith("\t"):
            current = Path(line[:-1])
            continue
        dep = line.strip().split(" (compatibility", 1)[0]
        # LC_ID_DYLIB describes this library's own install name.
        if current.name == "libcapstone.dylib" and dep == "@rpath/libcapstone.5.dylib":
            continue
        if not dep.startswith(("/usr/lib/", "/System/Library/")):
            raise ValueError(f"External dependency in {current.name}: {dep}")
    env = {"PATH": "/usr/bin:/bin", "PYTHONHOME": "/absent", "PYTHONPATH": "/absent"}
    subprocess.run([exe, "-I", "-B", "-c", PROBE, root], cwd="/", env=env, check=True)
    size = sum(p.stat().st_size for p in root.rglob("*") if p.is_file())
    print(f"{exe}  ({size / 1048576:.1f} MiB, {len(binaries)} signed binaries)", flush=True)


def stage(output, cache=TOOLS / "python-cache", offline=False):
    dest = Path(output).absolute()
    cache = Path(cache).resolve()
    if dest.is_symlink() or dest.resolve() in (cache, *cache.parents):
        raise ValueError(f"Unsafe runtime destination {dest}")
    if dest.exists() and any(dest.iterdir()):
        if not (dest / "ThirdPartyNotices.txt").is_file() or not (dest / "bin/python3").is_file():
            raise ValueError(f"Refusing to replace unrecognized directory {dest}")
    cache.mkdir(parents=True, exist_ok=True)
    dest.parent.mkdir(parents=True, exist_ok=True)
    inputs = [fetch(cache, url, digest, offline) for url, digest in ARTIFACTS]
    with tempfile.TemporaryDirectory(dir=dest.parent, prefix="Python staging ") as work:
        root = Path(work) / "Python ARM64"
        unpack(root, *inputs)
        verify(root)
        previous = Path(work) / "previous"
        if dest.exists():
            dest.rename(previous)
        try:
            root.rename(dest)
            verify(dest)
        except BaseException:
            if dest.exists():
                dest.rename(root)
            if previous.exists():
                previous.rename(dest)
            raise
    return dest / "bin/python3"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    dest = parser.add_mutually_exclusive_group()
    dest.add_argument("output", type=Path, nargs="?")
    dest.add_argument("--dest", type=Path)
    parser.add_argument("--cache", type=Path, default=TOOLS / "python-cache")
    parser.add_argument("--offline", action="store_true")
    parser.add_argument("--verify-only", action="store_true")
    args = parser.parse_args()
    output = args.output or args.dest or TOOLS / "python"
    if args.verify_only:
        verify(output.resolve())
    else:
        stage(output, args.cache, args.offline)


if __name__ == "__main__":
    main()
