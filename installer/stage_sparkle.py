"""Stage the official Sparkle binary framework, license and macOS release tools."""
import argparse
import hashlib
import plistlib
import subprocess
import tempfile
from pathlib import Path

VERSION = "2.11.1"
NAME = f"Sparkle-{VERSION}.tar.xz"
URL = f"https://github.com/sparkle-project/Sparkle/releases/download/{VERSION}/{NAME}"
# GitHub release API, sparkle-project/Sparkle/releases/tags/2.11.1, assets[].digest
SHA256 = "d1ab0b72bb04127d1bc3c530a65521a69399149c772d18937e4b5a18a73ade98"
TOOLS = ("BinaryDelta", "generate_keys", "generate_appcast", "sign_update")


def stage(output, archive=None):
    output = Path(output).absolute()
    if output.exists() or output.is_symlink():
        raise FileExistsError(f"Choose an unused staging directory for Sparkle ({output})")
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        path = Path(tmp) / NAME
        if archive is None:
            subprocess.run(["/usr/bin/curl", "-q", "--proto", "=https", "--fail", "--location",
                            "--silent", "--show-error", "--max-time", "180", "-o", path, URL], check=True)
        else:
            path.write_bytes(Path(archive).read_bytes())
        if hashlib.sha256(path.read_bytes()).hexdigest() != SHA256:
            raise ValueError(f"Wrong SHA-256 checksum for {NAME}")
        ready = Path(tmp) / "ready"
        ready.mkdir()
        subprocess.run(["/usr/bin/tar", "-xf", path, "-C", ready, "./Sparkle.framework",
                        "./LICENSE", *("./bin/" + x for x in TOOLS)], check=True)
        framework = ready / "Sparkle.framework"
        info = plistlib.loads((framework / "Resources/Info.plist").read_bytes())
        if info["CFBundleShortVersionString"] != VERSION:
            raise ValueError("Unexpected Sparkle framework version")
        for file in (framework, *(ready / "bin" / x for x in TOOLS)):
            subprocess.run(["/usr/bin/codesign", "--verify", "--deep", "--strict", file], check=True)
        ready.rename(output)
    return output / "Sparkle.framework"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--archive", type=Path, help=f"Local copy of {NAME} for offline staging")
    print(stage(**vars(parser.parse_args())))
