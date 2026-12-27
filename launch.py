#!/usr/bin/env python3
"""Run an experimental native Scrap Mechanic build with a separate local profile."""

import argparse
import os
import re
from pathlib import Path
import fcntl
import pin_install
import cloud
import json
import sqlite3
import status
import shutil
import subprocess
import sys
import tempfile
import time

PACKAGE = Path(__file__).resolve().parent
SUPPORT = Path.home() / "Library/Application Support"
STEAM = SUPPORT / "Steam"
STEAM_API = STEAM / ("Steam.AppBundle/Steam/Contents/MacOS/Frameworks/"
                     "Steam Helper.app/Contents/MacOS/libsteam_api.dylib")
GAME_DIRS = ("Release", "Data", "ChallengeData", "Challenges", "Survival", "ParticleEditorData")


def build_paths(install=None, profile=None):
    """Resolve the active local build without falling back to a developer folder."""
    install = install or PACKAGE
    binary = install / "port/build/boot"
    profile = profile or install / "session"
    if not binary.is_file() or not os.access(binary, os.X_OK):
        raise ValueError("Missing native executable. Run ./build-native.sh in the project first.")
    if binary.resolve() != binary:
        raise ValueError(f"Unexpected link in native executable path: {binary}")
    for lib in ("d3d11", "dxgi", "winemetal"):
        library = binary.parent / "dxmt" / f"{lib}.dylib"
        if not library.is_file():
            raise ValueError(f"Missing DXMT library: {library}")
    return binary, profile, install / 'pinned'


def local_folder(path, check):
    if path.is_symlink() or (path.exists() and not path.is_dir()):
        raise ValueError(f"Expected a local session folder at {path}")
    if not check:
        path.mkdir(exist_ok=True)


def map_folder(link, target, check):
    if not target.is_dir():
        raise ValueError(f"Required folder is missing: {target}")
    if link.is_symlink():
        if link.resolve() != target.resolve():
            raise ValueError(f"Unexpected mapping at {link}. Use a separate project for a different install.")
    elif link.exists():
        raise ValueError(f"Refusing to replace an existing folder or file: {link}")
    elif not check:
        link.symlink_to(target, target_is_directory=True)


def seed_cache(source, destination, check):
    """Clone missing folders into an isolated cache. Never merge into existing folders."""
    if not source.is_dir():
        return
    for folder in sorted(source.iterdir()):
        if not folder.is_dir():
            continue
        target = destination / folder.name
        if folder.is_symlink() or target.is_symlink() or (target.exists() and not target.is_dir()):
            raise ValueError(f"Unexpected cache mapping for {folder.name}")
        if target.exists() or check:
            continue
        # cp -cR uses copy-on-write on APFS, with a regular copy on other filesystems.
        # Publish the completed tree only after copying, so an interrupted run can retry.
        with tempfile.TemporaryDirectory(dir=destination) as staging:
            copy = Path(staging) / folder.name
            subprocess.run(["/bin/cp", "-cR", folder, copy], check=True)
            if any(p.is_symlink() for p in copy.rglob("*")):
                raise ValueError(f"Refusing to use a cache with nested links in {folder.name}")
            if not target.exists():
                copy.rename(target)
    # Older sessions sometimes have a Shaders directory without the seed file.
    shader = Path("Shaders/Release/shaders.sbc")
    original, cached = source / shader, destination / shader
    if original.is_file():
        local_folder(destination / "Shaders", check)
        local_folder(cached.parent, check)
        if cached.is_symlink() or (cached.exists() and not cached.is_file()):
            raise ValueError(f"Unexpected shader cache mapping at {cached}")
        if not check and not cached.exists():
            with original.open("rb") as reader, cached.open("xb") as writer:
                shutil.copyfileobj(reader, writer)


def prepare(profile, game, check):
    if not (game / "Release/ScrapMechanic.exe").is_file():
        raise ValueError("The pinned copy is missing Release/ScrapMechanic.exe.")
    if not STEAM_API.is_file():
        raise ValueError("Install and sign in to Steam for Mac with the account that owns Scrap Mechanic.")
    # Validate every writable parent before creating directories or links below it.
    for rel in (".", "game", "game/Cache", "game/Logs", "saves", "Library", "Library/Logs",
                "Library/Application Support", "Library/Application Support/scrapmechanic-recomp",
                "tmp", "dxmt-cache"):
        local_folder(profile / rel, check)
    data = profile / "game"
    support = profile / "Library/Application Support"
    # The runtime consults a remembered path before checking the environment.
    saved = support / "scrapmechanic-recomp/game-dir.txt"
    if saved.is_symlink() or (saved.exists() and Path(saved.read_text().strip()).resolve() != data):
        raise ValueError(f"An unexpected saved game folder overrides the isolated profile: {saved}")
    for name in GAME_DIRS:
        map_folder(data / name, game / name, check)
    map_folder(support / "Steam", STEAM, check)
    seed_cache(game / "Cache", data / "Cache", check)


def result_code(code, profile, start_ns):
    # This pinned guest leaves an address in its return register on normal
    # shutdown. Only recognize the exact observed CRT signature and a fresh,
    # complete shutdown in the game log. Keep failures and signals visible.
    if code != 8:
        return code if code >= 0 else 128 - code
    try:
        host = profile / "Library/Logs/ScrapMechanic-recomp.log"
        log = max((profile / "game/Logs").glob("game-*.log"), key=lambda p: p.stat().st_mtime_ns)
        for file, marker in ((host,b"[ucrt] exit(1096893704)"), (log,b"Shutting down...")):
            if file.is_symlink() or file.stat().st_mtime_ns < start_ns:
                return code
            with file.open("rb") as stream:
                stream.seek(max(0,file.stat().st_size-512))
                if not stream.read().rstrip().endswith(marker):
                    return code
        return 0
    except (OSError, ValueError):
        return code


def main(argv=None, *, paths=build_paths):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--seconds", type=int, default=0, help="stop a diagnostic after N seconds, default unlimited")
    parser.add_argument("--strict", action="store_true", help="stop at the first unimplemented import")
    parser.add_argument("--check", action="store_true", help="validate paths without launching or writing")
    parser.add_argument("--cloud",action="store_true",help="back up and use Steam-monitored worlds")
    parser.add_argument("--diagnose",action="store_true",help="Trace frame phases, Metal and shader timing for this run.")
    parser.add_argument("--limit",type=int,choices=(0,60,90,120,144),default=0)
    parser.add_argument("--status-json",action="store_true",help="read launcher status without starting the game")
    parser.add_argument("--display", help="Current screen in pixels, for example 2560x1440")
    args = parser.parse_args(argv)
    if args.display:
        match = re.fullmatch(r'([0-9]{3,5})x([0-9]{3,5})', args.display)
        if not match or not 640 <= int(match[1]) <= 16384 or not 480 <= int(match[2]) <= 16384:
            raise ValueError("Invalid display size.")
    if args.status_json:
        print(json.dumps(status.status(paths, STEAM)))
        return 0
    if args.cloud and args.seconds:
        parser.error("Do not use forced timeouts with Cloud saves.")
    if args.seconds < 0:
        parser.error("--seconds must be zero or positive")
    binary, profile, game = paths()
    pin_install.check(game)
    print(f"Native executable: {binary}\nIsolated profile: {profile}", flush=True)
    prepare(profile, game, True)
    if args.check:
        print("Paths validated. No files changed and no game launched.")
        return 0
    if args.seconds:
        print(f"Diagnostic mode stops the native process after {args.seconds}s. Avoid saving or playing during this test.",flush=True)
    else:
        print("Experimental native build. Quit from the game menu. Local and Steam Cloud modes use separate profiles.", flush=True)
    profile.mkdir(exist_ok=True)
    lock = (profile / 'native.lock').open('a')
    try:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        raise ValueError("This native game profile is already in use.")
    prepare(profile, game, False)
    if args.cloud and not status.steam_open():
        raise ValueError("Start Steam before using Cloud worlds.")
    saves=cloud.prepare_cloud(profile, STEAM) if args.cloud else profile / "saves"
    env = os.environ.copy()
    for key in ('DXMT_CONFIG','SM_TEMPORAL','SM_FRAMEGEN','SM_VALIDATE_FX'):
        env.pop(key,None)
    env['DXMT_METALFX_SPATIAL_SWAPCHAIN']='0'
    env.pop('RT_DESKTOP', None)
    if args.display:
        env['RT_DESKTOP'] = args.display
    env['SM_TIMING']='1'
    env['SM_DIAG']='1' if args.diagnose else '0'
    env['DXMT_LOG_LEVEL']='error'
    if args.diagnose:
        env['SM_CURSOR_LOG']='1'
    env.setdefault('SM_CURSOR_GUARD', '1')
    env.setdefault('SM_DISPLAY_SYNC', '1')
    env['SM_FRAME_LIMIT'] = str(args.limit)
    env['DXMT_CONFIG'] = 'd3d11.preferredMaxFrameRate=0'
    env.setdefault("RT_NCPU", "4")
    env.update(HOME=str(profile), TMPDIR=str(profile / "tmp"),
               SCRAPMECHANIC_GAME_DIR=str(profile / "game"),
               SCRAPMECHANIC_DATA_DIR=str(saves),
               SCRAPMECHANIC_STEAM_API=str(STEAM_API), RT_MODULE_DIR=str(game / "Release"),
               RT_DXMT_DIR=str(binary.parent / "dxmt"), DXMT_LOG_PATH=str(profile / "Library/Logs"),
               DXMT_SHADER_CACHE_PATH=str(profile / "dxmt-cache"))
    env.pop("RT_STRICT", None)
    if args.strict:
        env["RT_STRICT"] = "1"
    bundle=binary.parent/"ScrapMac Game.app/Contents/MacOS/ScrapMacGame"
    if bundle.is_file() and bundle.stat().st_mtime_ns>=binary.stat().st_mtime_ns:
        binary=bundle
    start_ns = time.time_ns()
    try:
        result = subprocess.run([binary], cwd=profile, env=env, timeout=args.seconds or None, pass_fds=(lock.fileno(),))
    except subprocess.TimeoutExpired:
        print("Diagnostic time limit reached. The native process was stopped.", file=sys.stderr)
        return 124
    print(f"Native process exit code: {result.returncode}")
    code = result_code(result.returncode, profile, start_ns)
    if code:
        message = f"Scrap Mechanic stopped unexpectedly (code {code})."
        if args.cloud:
            message += " Check your pre-launch backup and Steam Cloud before playing again."
        else:
            message += " This session used the local test profile."
        print(message, file=sys.stderr)
    return code


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (ValueError, OSError, subprocess.CalledProcessError, sqlite3.Error) as error:
        sys.exit(f"Launch stopped. {error}")
