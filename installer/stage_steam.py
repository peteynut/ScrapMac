"""Stage SteamRE's unmodified macOS ARM64 downloader at packaging time."""
import argparse
import hashlib
import io
import os
from pathlib import Path
import sys
from tempfile import NamedTemporaryFile
import urllib.request
from zipfile import ZipFile

if __package__:
    from .steam_download import HELPER_SHA256
else:
    # The packaged interpreter runs with -I, which omits the script directory.
    if sys.flags.isolated:
        sys.path.insert(0, str(Path(__file__).resolve().parent))
    from steam_download import HELPER_SHA256

TAG = "DepotDownloader_3.4.0"
RELEASE = "https://github.com/SteamRE/DepotDownloader"
ARCHIVE_URL = f"{RELEASE}/releases/download/{TAG}/DepotDownloader-macos-arm64.zip"
SOURCE_URL = f"https://codeload.github.com/SteamRE/DepotDownloader/zip/refs/tags/{TAG}"
ARCHIVE_SHA256 = "60e80c7c496f3f9a079cd3c62036b35d088c27bc0149baf38f009eb57a52f6a5"
SOURCE_SHA256 = "3bd1259ce6a26bcf0e61450e48ffd8bd5e455eae904cc4e2340a6d7773e7a5d0"
LICENSE_SHA256 = "8177f97513213526df2cf6184d8ff986c675afb514d4e68a404010521b880643"


def checked(data, digest, name):
    if hashlib.sha256(data).hexdigest() != digest:
        raise RuntimeError(f"SHA-256 mismatch for {name}. No helper staged.")
    return data


def fetch(local, url, digest):
    if local is None:
        with urllib.request.urlopen(url, timeout=90) as response:
            if not response.geturl().startswith("https://"):
                raise RuntimeError("Refusing insecure download redirect.")
            data = response.read(40 * 1024 * 1024)
    else:
        data = Path(local).read_bytes()
    return checked(data, digest, url)


def stage(output, archive=None, source=None):
    data = fetch(archive, ARCHIVE_URL, ARCHIVE_SHA256)
    with ZipFile(io.BytesIO(data)) as z:
        binary = checked(z.read("DepotDownloader"), HELPER_SHA256, "DepotDownloader")
        license_data = checked(z.read("LICENSE"), LICENSE_SHA256, "LICENSE")
    source_data = fetch(source, SOURCE_URL, SOURCE_SHA256)
    output = Path(output)
    output.mkdir(parents=True, exist_ok=True)
    # Copy bytes verbatim, retaining the upstream signature and single-file bundle.
    for name, contents, mode in (
        ("LICENSE", license_data, 0o644),
        (f"{TAG}-source.zip", source_data, 0o644),
        ("DepotDownloader", binary, 0o755),
    ):
        with NamedTemporaryFile(dir=output, delete=False) as f:
            f.write(contents)
            os.fchmod(f.fileno(), mode)
        Path(f.name).replace(output / name)
    return output / "DepotDownloader"


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("output", type=Path)
    p.add_argument("--archive", type=Path, help="Local copy of the official ARM64 release zip")
    p.add_argument("--source", type=Path, help="Local copy of the corresponding source zip")
    print(stage(**vars(p.parse_args())))
