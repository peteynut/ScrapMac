"""Private, line-delimited JSON protocol between the signed app and its bundled build tools."""
import argparse
import contextlib
import ctypes
import fcntl
import hashlib
import json
import os
from pathlib import Path
import platform
import shutil
import signal
import sqlite3
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
PROJECT = HERE.parent
RESOURCES = PROJECT.parent
sys.path[:0] = [str(HERE), str(PROJECT)]

import compiler
import launch
import pin_install
import status
from bundle_game import bundle

ID = '27478613'
VERSION = '1.1.0.917'
# Advance only when the native code, libraries or game patches require recompilation.
RECIPE = 1
EXPECTED = json.loads((HERE / f'supported-{ID}.json').read_text())
DOWNLOADER = RESOURCES / 'steam/DepotDownloader'
ROOT = launch.SUPPORT / 'ScrapMac'
REQUIRED_GB = 28
GAME = Path('port/build/ScrapMac Game.app/Contents/MacOS/ScrapMacGame')


def emit(event, **fields):
    # The only reader is the app. Never mirror these events into a log.
    print(json.dumps(dict(event=event, **fields), separators=(',', ':')), flush=True)


def discover(support):
    candidates = [support / 'Steam/steamapps/common/Scrap Mechanic']
    candidates.extend(support.glob('*[Oo]belisk*/Games/Steam/steam-387990-windows'))
    for path in candidates:
        if (path / 'Release/ScrapMechanic.exe').is_file() and not path.is_symlink():
            return str(path)
    return ''


def free_gb(path):
    while not path.exists() and path != path.parent:
        path = path.parent
    return shutil.disk_usage(path).free / 1e9


def digest(path):
    with path.open('rb') as file:
        return hashlib.file_digest(file, 'sha256').hexdigest()


def validate_source(source):
    if not (source / 'Release/ScrapMechanic.exe').is_file():
        raise ValueError('Choose the Scrap Mechanic folder containing Release/ScrapMechanic.exe.')
    for name in pin_install.FOLDERS:
        path = source / name
        if path.is_symlink() or not path.is_dir() or not any(path.iterdir()):
            raise ValueError(f'Missing or incomplete {name} folder. Verify the game files in Steam.')
    if any(p.is_symlink() for p in (source / 'Release').iterdir()):
        raise ValueError('Use an unmodified game installation without linked release files.')
    shader = source / 'Cache/Shaders/Release/shaders.sbc'
    if shader.is_symlink() or not shader.is_file() or not shader.stat().st_size:
        raise ValueError('Missing the Steam shader package. Verify the installed Windows game files.')
    if pin_install.fingerprint(source) != EXPECTED:
        raise ValueError(f'This release supports Scrap Mechanic {VERSION} (Steam build {ID}). '
                         'These files differ. Check the game files or get an updated ScrapMac launcher.')


def check_tree(root):
    # No links inside the private game snapshot, including the cache that is copied on first play.
    def fail(error):
        raise error
    for directory, folders, files in os.walk(root, onerror=fail):
        if any(os.path.islink(os.path.join(directory, name)) for name in folders + files):
            raise ValueError('The game folder contains linked files. Choose a clean Steam installation.')


def receipt(install):
    files = [GAME, Path('pinned/revision.json')]
    files.extend(Path('port/build/dxmt') / (name + '.dylib') for name in ('d3d10core','d3d11','dxgi','winemetal'))
    for path in files:
        if (install / path).resolve() != install / path:
            raise ValueError('Unexpected link in the installed build.')
    return {'build': ID, 'recipe': RECIPE, 'version': VERSION,
            'files': {str(p): digest(install / p) for p in files}}


def installed_info(root):
    path = root / 'installed/receipt.json'
    invalid = 'The installation receipt is damaged. Install again to repair the game.'
    if path.is_symlink() or not path.is_file():
        raise ValueError(invalid)
    try:
        info = json.loads(path.read_text(encoding='utf-8'))
    except (ValueError, RecursionError):
        raise ValueError(invalid) from None
    if not isinstance(info, dict) or not isinstance(info.get('files'), dict):
        raise ValueError(invalid)
    build, recipe = info.get('build'), info.get('recipe')
    if (not isinstance(build, str) or not 1 <= len(build) <= 10 or not build.isascii()
            or not build.isdecimal() or build.startswith('0') or int(build) > 0xffffffff
            or type(recipe) is not int or recipe < 0):
        raise ValueError(invalid)
    # The version is a display label. A known build already determines it,
    # so a missing label alone should never trigger another compilation.
    if build == ID:
        info['version'] = VERSION
    elif not isinstance(info.get('version'), str) or not info['version'].strip():
        raise ValueError(invalid)
    return info


def paths(root):
    installed = root / 'installed'
    result = launch.build_paths(installed, root / 'session')
    # Keep the last verified, compatible pair playable while waiting for new game files.
    if not result[0].samefile(installed / GAME) or installed_info(root).get('files') != receipt(installed)['files']:
        raise ValueError('The native game files changed. Install again to repair the game.')
    return result


def rebuild_source(root):
    pinned = root / 'installed/pinned'
    if json.loads((pinned / 'revision.json').read_text()) == EXPECTED:
        return pinned
    found = discover(launch.SUPPORT)
    if found:
        try:
            validate_source(Path(found))
            return Path(found)
        except (ValueError, OSError):
            pass
    return None


def read_status(root):
    data = status.status(lambda: paths(root), launch.STEAM)
    if not (root / 'installed').exists():
        data['error'] = ''
    data.update(version=VERSION, build=ID, gamePath=discover(launch.SUPPORT),
                steamInstalled=launch.STEAM_API.is_file(), downloadAvailable=os.access(DOWNLOADER, os.X_OK),
                tools=bool(compiler.check_clt()), freeGB=free_gb(root), requiredGB=REQUIRED_GB,
                rebuild=False, rebuildLocal=False, rebuildText='')
    if data['ready']:
        info = installed_info(root)
        data.update(version=info['version'], build=info['build'])
        if (int(info['build']), info['recipe']) < (int(ID), RECIPE):
            local = rebuild_source(root) is not None
            data.update(rebuild=True, rebuildLocal=local,
                        rebuildText=('A new native build can use your installed files.' if local else
                                     f'Sign in to Steam to update to {VERSION}. Your current build stays playable.'))
    return data


@contextlib.contextmanager
def exclusive(root):
    if root.resolve() != root:
        raise ValueError('Use a local Application Support directory for ScrapMac.')
    root.mkdir(mode=0o700, parents=True, exist_ok=True)
    for path in ('installer.lock','installed','session','build.log','download'):
        if (root / path).is_symlink():
            raise ValueError('Unexpected link in ScrapMac’s application data.')
    with (root / 'installer.lock').open('a') as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            raise ValueError('ScrapMac is busy in another window.') from None
        if status.running(root / 'session'):
            raise ValueError('Quit the running game before starting another session.')
        yield


def relay(event, **fields):
    if event == 'qr':
        emit('qr', rows=fields['rows'])
    elif event == 'progress':
        n = fields.get('fraction', -1)
        emit('progress', stage=fields.get('stage','Downloading'), message=fields.get('message',''),
             fraction=.02+.37*min(1, n) if n is not None and n >= 0 else -1)


def check_replaceable(active):
    entries = {p.name: p for p in active.iterdir()}
    if (entries.keys() != {'receipt.json', 'port', 'pinned'}
            or any(p.is_symlink() for p in entries.values())
            or not entries['receipt.json'].is_file()
            or not entries['port'].is_dir() or not entries['pinned'].is_dir()):
        raise ValueError('Unexpected files in the installation folder. They were left untouched.')


def activate(finished, root):
    """Publish only a validated build. Keep the session outside all build directories."""
    active = root / 'installed'
    if not active.exists():
        finished.rename(active)
        return
    check_replaceable(active)
    try:
        previous_build = installed_info(root)['build']
    except ValueError:
        # An explicit repair can replace a corrupt receipt. Its old shader
        # caches cannot be assumed to match the newly verified game.
        previous_build = None
    # renamex_np(RENAME_SWAP) atomically exchanges the two trees on APFS. The
    # old build is left in the job's private temporary directory for cleanup.
    swap = ctypes.CDLL(None, use_errno=True).renamex_np
    swap.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint]
    swap.restype = ctypes.c_int
    caches = []
    try:
        if previous_build != ID:
            for path in (root/'session/game/Cache', root/'session/dxmt-cache'):
                if path.is_dir() and path.resolve() == path:
                    old = finished.parent / ('obsolete-' + path.name)
                    path.rename(old)
                    caches.append((old, path))
        if swap(os.fsencode(finished), os.fsencode(active), 2):
            raise OSError(ctypes.get_errno(), 'Cannot replace the old build safely on this volume.')
    except BaseException:
        for old, path in caches:
            old.rename(path)
        raise


def install(root, folder, rebuild=False):
    if platform.machine() != 'arm64':
        raise RuntimeError('ScrapMac requires an Apple silicon Mac.')
    if not compiler.check_clt():
        raise RuntimeError('Install Apple Command Line Tools and check again.')
    current = root / 'installed'
    if (current / 'receipt.json').is_file():
        try:
            paths(root)
            pin_install.check(current / 'pinned')
        except (ValueError, OSError):
            if rebuild:
                raise ValueError('Repair the installed files before rebuilding.') from None
        else:
            info = installed_info(root)
            if (int(info['build']),info['recipe']) >= (int(ID),RECIPE):
                emit('done', message='This build is already installed.')
                return
    # Reject an unsafe destination before spending time on downloads or a
    # build. Recheck it immediately before publishing in case it changed.
    if current.exists():
        check_replaceable(current)
    source = folder.expanduser().resolve(strict=True) if folder else None
    if rebuild:
        source = rebuild_source(root)
        if not source:
            raise ValueError('This release needs an updated copy from Steam.')
    elif source and (root.is_relative_to(source) or source.is_relative_to(root)):
        raise ValueError('Choose the original game directory outside the ScrapMac install folder.')
    need = 6 if source and source.stat().st_dev == root.stat().st_dev else REQUIRED_GB
    if free_gb(root) < need:
        raise ValueError(f'Free at least {need} GB on your Mac before installing.')
    emit('progress', stage='Preparing', fraction=.01, message='Checking the local build tools')
    with tempfile.TemporaryDirectory(prefix='install-', dir=root) as work:
        temporary = Path(work)
        if source is None:
            if not os.access(DOWNLOADER, os.X_OK):
                raise RuntimeError('The Steam download helper is missing. Choose your existing game folder.')
            import steam_download
            source = temporary / 'download'
            if (current / 'pinned/revision.json').is_file():
                # Never use hard links for writable updates. Each cloned file
                # shares disk blocks until the downloader actually changes it.
                check_tree(current / 'pinned')
                pin_install.snapshot(current / 'pinned', source)
                (source / 'revision.json').unlink()
            steam_download.download(DOWNLOADER, source, relay)
        emit('progress', stage='Checking files', fraction=.40, message=f'Verifying Steam build {ID}')
        validate_source(source)
        final = temporary / 'ready'
        pinned = final / 'pinned'
        emit('progress', stage='Checking files', fraction=.42, message='Making a private copy of the game')
        pin_install.snapshot(source, pinned)
        validate_source(pinned)
        check_tree(pinned)
        # The trusted build recipe and the player's data remain in separate trees.
        stage = temporary / 'build'
        shutil.copytree(RESOURCES / 'recipe', stage)
        (stage / 'pinned').symlink_to(pinned, target_is_directory=True)
        log = root / 'build.log'
        log.write_text(f'ScrapMac build {ID}\n')
        compiler.build(stage, log, emit)
        emit('progress', stage='Finishing', message='Signing the local game and checking its files', fraction=.97)
        compiled = stage / 'port/build'
        bundle(compiled)
        keep = final / 'port/build'
        keep.mkdir(parents=True)
        for name in ('ScrapMac Game.app', 'dxmt'):
            (compiled / name).rename(keep / name)
        # Both launcher paths share the one signed Mach-O on disk.
        os.link(final / GAME, keep / 'boot')
        pin_install.check(pinned)
        (final / 'receipt.json').write_text(json.dumps(receipt(final), sort_keys=True))
        emit('progress', stage='Finishing', message='Saving the verified build', fraction=.99)
        activate(final, root)
    emit('done', message='Scrap Mechanic is installed.')


def play(root, args):
    if not status.steam_open() or not launch.STEAM_API.is_file():
        raise ValueError('Open Steam for Mac and sign in with the account that owns Scrap Mechanic.')
    flags = ['--limit',str(args.limit)]
    if args.display:
        flags.extend(['--display',args.display])
    if args.cloud:
        flags.append('--cloud')
    emit('progress', stage='Running', message='Starting Scrap Mechanic', fraction=-1)
    with open(os.devnull, 'w') as sink, contextlib.redirect_stdout(sink):
        result = launch.main(flags, paths=lambda: paths(root))
    if result:
        raise RuntimeError(f'The game closed unexpectedly (code {result}). Check Steam and the game log.')
    emit('done', message='The game closed.')


def cancelled(*_):
    raise compiler.Cancelled()


def main(argv=None):
    os.umask(0o077)
    parser = argparse.ArgumentParser()
    commands = parser.add_subparsers(dest='action', required=True)
    commands.add_parser('status')
    choice = commands.add_parser('install').add_mutually_exclusive_group(required=True)
    choice.add_argument('--steam', action='store_true')
    choice.add_argument('--rebuild', action='store_true')
    choice.add_argument('--folder', type=Path)
    game = commands.add_parser('play')
    game.add_argument('--display')
    game.add_argument('--limit', type=int, default=0, choices=(0,60,90,120,144))
    game.add_argument('--cloud', action='store_true')
    args = parser.parse_args(argv)
    try:
        if args.action == 'status':
            emit('status', **read_status(ROOT))
            return 0
        with exclusive(ROOT):
            if args.action == 'install':
                signal.signal(signal.SIGTERM, cancelled)
                signal.signal(signal.SIGINT, cancelled)
                install(ROOT, args.folder, args.rebuild)
            else:
                play(ROOT, args)
    except compiler.Cancelled:
        emit('error', message='Installation cancelled. Your saves are unchanged.')
        return 130
    except BrokenPipeError:
        return 1
    except (OSError, RuntimeError, ValueError, subprocess.SubprocessError, sqlite3.Error) as e:
        if isinstance(e, subprocess.SubprocessError):
            message = 'A build tool failed. Check Apple Command Line Tools and the build log.'
        elif isinstance(e, OSError):
            message = f'File access failed. {e.strerror or "Check available space and permissions."}'
        else:
            message = str(e)
        emit('error', message=message)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
