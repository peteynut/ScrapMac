"""Compare ScrapMac's compiled build with local public-branch metadata only."""

import json
from pathlib import Path
import struct
import time


APP_ID = 387990
COMPILED_BUILD = 27478613  # 1.1.0.917
_HEADER = struct.Struct("<11I")
_INDEX = struct.Struct("<III68x")
_U32 = struct.Struct("<I")
_PUBLIC = (b"appinfo", b"depots", b"branches", b"public", b"buildid")


def _build_number(value):
    if isinstance(value, (str, bytes)):
        if not value.isdigit() or len(value) > 10:
            return None
        value = int(value)
    return value if type(value) is int and 0 < value <= 0xffffffff else None


def _public_build(record, keys):
    """Read one indexed binary KeyValues tree, ignoring depot IDs and beta branches."""
    stack = []
    pos = 0
    app_id = build = None
    while pos < len(record):
        tag = record[pos]
        pos += 1
        if tag == 8:
            if not stack:
                return build if app_id == APP_ID and pos == len(record) else None
            stack.pop()
            continue
        index, = _U32.unpack_from(record, pos)
        pos += 4
        key = keys[index]
        if tag == 0:
            stack.append(key)
            continue
        if tag == 1:
            end = record.index(0, pos)
            value = record[pos:end]
            pos = end + 1
        elif tag == 2:
            value, = _U32.unpack_from(record, pos)
            pos += 4
        elif tag in (3, 4, 6, 7, 10):
            pos += 8 if tag in (7, 10) else 4
            continue
        else:
            return None
        if key == b"appid" and stack == [b"appinfo"]:
            app_id = _build_number(value)
        elif key == b"buildid" and (*stack, key) == _PUBLIC:
            build = _build_number(value)
    return None


def _steam_build(path):
    # Split appinfo v42. The header gives the sizes of the index, the key
    # dictionary and the data area. Each indexed record starts with a 20-byte
    # digest followed by KeyValues using numeric indexes into the dictionary.
    with path.open("rb") as file:
        size = file.seek(0, 2)
        file.seek(0)
        (magic, universe, bucket, buckets, count, index_size, key_count,
         key_size, data_size, _, _) = _HEADER.unpack(file.read(_HEADER.size))
        if ((magic, universe, bucket, buckets) != (0x0756442A, 1, 0x9A, 256)
                or count * _INDEX.size != index_size
                or _HEADER.size + index_size + key_size + data_size != size):
            return None
        for _ in range(count):
            app_id, offset, length = _INDEX.unpack(file.read(_INDEX.size))
            if app_id == APP_ID:
                break
        else:
            return None
        if length <= 20 or offset + length > data_size:
            return None
        file.seek(_HEADER.size + index_size)
        keys = file.read(key_size).split(b"\0")
        if len(keys) != key_count + 1 or keys.pop() != b"":
            return None
        file.seek(offset + 20, 1)
        return _public_build(file.read(length - 20), keys)


def _obelisk_build(path):
    with path.open(encoding="utf-8") as file:
        library = json.load(file)
    builds = []
    for games in library["steam"].values():
        if not isinstance(games, list):
            continue
        for game in games:
            if not isinstance(game, dict) or _build_number(game.get("appId")) != APP_ID:
                continue
            try:
                build = _build_number(game["pics"]["depots"]["branches"]["public"]["buildid"])
            except (KeyError, TypeError):
                continue
            if build:
                builds.append(build)
    return max(builds, default=None)


def check_updates() -> tuple[bool, str]:
    """Report an update only when a local public branch lists a higher build."""
    support = Path.home() / "Library/Application Support"
    sources = (
        ("Steam", support / "Steam/appcache/appinfo/appinfo_9a.vdf", _steam_build),
        *(("Obelisk", path, _obelisk_build) for path in support.glob("*[Oo]belisk*/library-cache.json")),
    )
    cached = []
    for name, path, read in sources:
        try:
            build = read(path)
            if not build:
                continue
            days = max(0, int((time.time() - path.stat().st_mtime) // 86400))
        except (OSError, ValueError, TypeError, AttributeError, LookupError, struct.error, RecursionError):
            continue
        cached.append((build, name, days))
    if not cached:
        return False, "No usable local build information. Open Steam to refresh its cache."

    # Both files cover many games. A recent file timestamp can reflect an
    # unrelated change, so compare the validated public build IDs themselves.
    cached.sort(reverse=True)
    build, name, _ = cached[0]
    disagree = build != cached[-1][0]
    if disagree:
        other_build, other_name, _ = cached[-1]
        summary = f"Caches differ. {name} {build}, {other_name} {other_build}."
    else:
        source = f"{name} cache shows" if len(cached) == 1 else "Steam and Obelisk caches agree on"
        qualifier = "an older " if build < COMPILED_BUILD else ""
        summary = f"{source} {qualifier}build {build}."
        if all(age for _, _, age in cached):
            summary += " Cached data may be stale."
    if build > COMPILED_BUILD:
        return True, f"{summary} Verify before you recompile a separate copy."
    if build < COMPILED_BUILD or disagree:
        return False, f"{summary} Keep your pinned build."
    return False, summary
