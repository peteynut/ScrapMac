"""Offline tests for the launcher's cached build comparison."""

import json
import os
from pathlib import Path
import struct
import sys
import tempfile
import time
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
import update_check as updates


def split_vdf(build, *, index_id=387990, record_id=387990, branch="public"):
    """Build a v42 shard with misleading title, beta and manifest values."""
    keys = []

    def field(tag, key, value=b""):
        if key not in keys:
            keys.append(key)
        return struct.pack("<BI", tag, keys.index(key)) + value

    def number(key, value):
        if isinstance(value, str):
            return field(1, key, value.encode() + b"\0")
        return field(2, key, struct.pack("<I", value))

    def group(key, *children):
        return field(0, key, b"".join(children) + b"\x08")

    def entry(app, version):
        return bytes(20) + group(
            "appinfo", number("appid", app),
            group("common", field(1, "name", b"Scrap Mechanic\0")),
            group("depots",
                  group("manifests", group("public", number("buildid", 99999999))),
                  group("branches", group("beta", number("buildid", 88888888)),
                        group(branch, number("buildid", version))))
        ) + b"\x08"

    other = entry(12345, 77777777)
    target = entry(record_id, build)
    data = other + target
    table = b"".join(key.encode() + b"\0" for key in keys)
    index = struct.pack("<III68xIII68x", 12345, 0, len(other), index_id, len(other), len(target))
    header = struct.pack("<11I", 0x0756442A, 1, 0x9A, 256, 2, len(index),
                         len(keys), len(table), len(data), 0, 0)
    return header + index + table + data


class LocalUpdateTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        home = Path(temp.name)
        redirect = patch.object(Path, "home", return_value=home)
        redirect.start()
        self.addCleanup(redirect.stop)
        support = home / "Library/Application Support"
        self.steam = support / "Steam/appcache/appinfo/appinfo_9a.vdf"
        self.obelisk = support / "local.example.obelisk/library-cache.json"
        for path in (self.steam, self.obelisk):
            path.parent.mkdir(parents=True)

    def cache_obelisk(self, version):
        def game(app, build):
            branches = {"public": {"buildid": build}, "test": {"buildid": "99999999"}}
            return {"appId": app, "pics": {"depots": {"branches": branches}}}
        games = [game(11, "12345678"), game("387990", version)]
        self.obelisk.write_text(json.dumps({"steam": {"example": games}}))

    def test_public_branches_match(self):
        self.steam.write_bytes(split_vdf(27478613))
        self.cache_obelisk("27478613")
        changed, message = updates.check_updates()
        self.assertFalse(changed)
        self.assertIn("Steam and Obelisk", message)
        self.assertIn("27478613", message)

    def test_new_obelisk_build_with_stale_steam(self):
        self.steam.write_bytes(split_vdf(27478613))
        when = time.time() - 4 * 86400
        os.utime(self.steam, (when, when))
        self.cache_obelisk("27478614")
        changed, message = updates.check_updates()
        self.assertTrue(changed)
        self.assertIn("Caches differ", message)
        self.assertIn("Steam 27478613", message)
        self.assertIn("Obelisk 27478614", message)
        self.assertIn("recompile a separate copy", message)

    def test_higher_steam_build_with_more_recent_obelisk_file(self):
        self.steam.write_bytes(split_vdf(27478615))
        when = time.time() - 2 * 86400
        os.utime(self.steam, (when, when))
        self.cache_obelisk("27478614")
        changed, message = updates.check_updates()
        self.assertTrue(changed)
        self.assertIn("Steam 27478615", message)
        self.assertIn("Obelisk 27478614", message)
        self.assertIn("recompile", message)

    def test_conflicting_older_versions_do_not_offer_a_downgrade(self):
        for steam, obelisk in [(27478613, 27478611), (27478610, 27478613), (27478612, 27478611)]:
            with self.subTest(steam=steam, obelisk=obelisk):
                self.steam.write_bytes(split_vdf(steam))
                self.cache_obelisk(obelisk)
                changed, message = updates.check_updates()
                self.assertFalse(changed)
                self.assertIn("Caches differ", message)
                self.assertIn(f"Steam {steam}", message)
                self.assertIn(f"Obelisk {obelisk}", message)
                self.assertNotIn("recompile", message)

    def test_invalid_obelisk_keeps_valid_steam(self):
        self.steam.write_bytes(split_vdf(27478614))
        self.obelisk.write_text("{")
        changed, message = updates.check_updates()
        self.assertTrue(changed)
        self.assertIn("Steam cache", message)
        self.assertNotIn("Obelisk", message)

    def test_newer(self):
        self.steam.write_bytes(split_vdf("27478614"))
        changed, message = updates.check_updates()
        self.assertTrue(changed)
        self.assertIn("recompile", message)
        self.assertIn("27478614", message)

    def test_older_and_stale(self):
        self.steam.write_bytes(split_vdf(27478612))
        when = time.time() - 4 * 86400
        os.utime(self.steam, (when, when))
        changed, message = updates.check_updates()
        self.assertFalse(changed)
        self.assertIn("older", message)
        self.assertIn("may be stale", message)
        self.assertNotIn("recompile", message)

    def test_fallback_on_invalid_or_missing_entry(self):
        self.cache_obelisk("27478615")
        for raw in [b"", split_vdf(0), split_vdf(1)[:-2], split_vdf(1, record_id=1),
                    split_vdf(1, index_id=1), split_vdf(1, branch="private")]:
            self.steam.write_bytes(raw)
            changed, message = updates.check_updates()
            self.assertTrue(changed)
            self.assertIn("Obelisk cache", message)
            self.assertIn("27478615", message)
            self.assertNotIn("example", message)

    def test_bad_json_or_missing_build_is_inconclusive(self):
        self.assertFalse(updates.check_updates()[0])
        self.obelisk.write_text("{")
        self.assertFalse(updates.check_updates()[0])
        for bad in [None, False, True, 0, "beta", -1, "12345678901"]:
            self.cache_obelisk(bad)
            changed, message = updates.check_updates()
            self.assertFalse(changed)
            self.assertIn("No usable", message)


if __name__ == "__main__":
    unittest.main()
