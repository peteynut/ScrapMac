"""Package only build inputs independent of the player's game."""
import argparse
import shutil
import subprocess
from pathlib import Path

PROJECT = Path(__file__).resolve().parents[1]
REVISIONS = {
    ".": "71aa9fae79a0b9bcdca6d847e604cc7819c933ec",
    "third_party/dxmt": "0060b56d03e841f345dd6c261342b43a8cf8ad4a",
    "third_party/dxmt/include/native/directx": "9df86f2341616ef1888ae59919feaa6d4fad693d",
}
DXMT_FILES = ("d3d10core.dylib", "d3d11.dylib", "dxgi.dylib", "winemetal.dylib",
              "PATCHES", "LICENSE-dxmt", "LICENSE-llvm.txt", "VERSION", "THIRD_PARTY.txt")


def stage(output, fw, dxmt, luajit, openssl, zstd):
    def put(src, dest):
        dest = output / dest
        dest.parent.mkdir(exist_ok=True, parents=True)
        if src.is_dir():
            shutil.copytree(src, dest, ignore=shutil.ignore_patterns('.git', '__pycache__', '*.pyc', '.DS_Store'))
        else:
            shutil.copyfile(src, dest)
    for sub, rev in REVISIONS.items():
        actual = subprocess.check_output(['git', '-C', fw / sub, 'rev-parse', 'HEAD'], text=True).strip()
        if actual != rev:
            raise ValueError(f'Wrong framework revision for {sub}')
    if REVISIONS["third_party/dxmt"] not in (dxmt / "VERSION").read_text():
        raise ValueError('Wrong DXMT build')
    output.mkdir(parents=True)
    # No generated translations, module binaries, caches or game files.
    paths = subprocess.check_output(['git', '-C', PROJECT, 'ls-files', '-z', 'port'], text=True)
    for name in paths.split('\0'):
        if name and not name.startswith('port/tests/'):
            put(PROJECT / name, name)
    for rel in ('LICENSE', 'host', 'win64/runtime', 'win64/win64.mk', 'win64/tools',
                'tools/ir', 'kosmickrisp/kosmickrisp.mk', 'dxmt/dxmt.mk', 'dxmt/patches',
                'third_party/vulkan', 'third_party/dxmt/include/native'):
        put(fw / rel, 'port/framework/' + rel)
    for rel in DXMT_FILES:
        put(dxmt / rel, 'port/build/dxmt/' + rel)
    put(fw / 'third_party/dxmt/COPYING.LIB', 'port/build/dxmt/COPYING.LIB')
    put(zstd / 'LICENSE', 'port/build/dxmt/LICENSE-zstd')
    for name in ['include', 'lib/libluajit-5.1.a', 'COPYRIGHT']:
        put(luajit / name, 'port/vendor/luajit/' + name)
    for name in ['include', 'lib/libssl.a', 'lib/libcrypto.a', 'LICENSE.txt']:
        put(openssl / name, 'port/vendor/openssl/' + name)
    for file in output.rglob('*'):
        if file.is_symlink() or file.suffix in ('.dll', '.exe', '.db', '.sbc', '.o'):
            raise ValueError(f'Unexpected payload entry {file}')


if __name__ == '__main__':
    p = argparse.ArgumentParser()
    p.add_argument('output', type=Path)
    for name in ('fw', 'dxmt', 'zstd'):
        p.add_argument('--' + name, type=Path, required=True)
    p.add_argument('--luajit', type=Path, default=Path('/opt/homebrew/opt/luajit'))
    p.add_argument('--openssl', type=Path, default=Path('/opt/homebrew/opt/openssl@3'))
    stage(**vars(p.parse_args()))
