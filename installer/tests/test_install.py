"""Offline installer tests using synthetic game files and a temporary profile."""
from contextlib import ExitStack
import fcntl
import hashlib
import json
import os
from pathlib import Path
import signal
import sys
import tempfile
import unittest
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import driver
import steam_download
import update_check


def write(path, contents=b"fixture"):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(contents)
    return path


def game(path, revision):
    for name in driver.pin_install.FOLDERS:
        if name != "Release":
            write(path / name / "data")
    write(path / "Release/ScrapMechanic.exe", revision)
    write(path / "Release/fixture.dll")
    write(path / "Cache/Shaders/Release/shaders.sbc")
    return path


@unittest.skipUnless(sys.platform == "darwin", "Exercises macOS clonefile and renamex_np")
class InstallerTests(unittest.TestCase):
    def setUp(self):
        self.stack = ExitStack()
        self.addCleanup(self.stack.close)
        self.base = Path(self.stack.enter_context(tempfile.TemporaryDirectory())).resolve()
        support = self.base / "Application Support"
        self.root = support / "ScrapMac"
        self.current = self.root / "installed"
        self.session = self.root / "session"
        self.steam = support / "Steam"
        self.original = game(self.base / "Windows game", b"first")
        resources = self.base / "Resources"
        write(resources / "recipe/port/recipe.txt")
        tool = write(resources / "steam/DepotDownloader")
        tool.chmod(0o700)
        self.override(driver, RESOURCES=resources, DOWNLOADER=tool, ROOT=self.root,
                      ID="100", VERSION="1.0", RECIPE=1,
                      EXPECTED=driver.pin_install.fingerprint(self.original),
                      free_gb=lambda _: 100, emit=Mock(), bundle=Mock())
        # The shipping interpreter has file_digest. Allow local /usr/bin/python3
        # (3.9) to exercise the same fixture hashes when running from source.
        if not hasattr(hashlib, "file_digest"):
            self.override(driver, digest=lambda p: hashlib.sha256(p.read_bytes()).hexdigest())
        self.override(driver.platform, machine=lambda: "arm64")
        self.override(driver.launch, SUPPORT=support, STEAM=self.steam, STEAM_API=self.steam / "api",
                      main=Mock(side_effect=AssertionError("must not launch a game")))
        self.override(driver.status, steam_open=lambda: False)
        self.override(update_check, check_updates=lambda: (False, "offline"))
        self.override(driver.compiler, check_clt=lambda: True, build=Mock(side_effect=self.compile))
        self.override(steam_download, download=Mock(side_effect=AssertionError("must not contact Steam")))
        self.world = write(self.session / "saves" / driver.status.cloud.REL / "User_123/Save/world.db", b"local")
        self.backup = write(self.session / "cloud-backups/prior/world.db", b"backup")
        steam_user = self.steam / "steamapps/compatdata/387990/pfx/drive_c/users/steamuser"
        self.cloud = write(steam_user / driver.status.cloud.USER_BASE / "User_123/Save/world.db", b"cloud")
        index = (f'"Axolot Games/Scrap Mechanic/User/User_123/Save/world.db" '
                 f'{{ "sha" "{driver.status.cloud.checksum(self.cloud)}" }}')
        write(self.steam / "userdata/123/387990/remotecache.vdf", index.encode())
        self.saves = {p: (p.read_bytes(), p.stat().st_ino, p.stat().st_mtime_ns)
                      for p in (self.world, self.backup, self.cloud)}
        self.addCleanup(self.assert_preserved)

    def override(self, target, **values):
        self.stack.enter_context(patch.multiple(target, **values))

    def assert_preserved(self):
        for p, expected in self.saves.items():
            self.assertEqual((p.read_bytes(), p.stat().st_ino, p.stat().st_mtime_ns), expected)
        self.assertFalse(list(self.root.glob("install-*")))

    def compile(self, stage, log, emit):
        # Exercise the real snapshot, receipt, hard link and atomic publication.
        # Only the compiler and signing tools are simulated.
        self.assertTrue((stage / "port/recipe.txt").is_file())
        self.assertEqual(driver.pin_install.fingerprint(stage / "pinned"), driver.EXPECTED)
        executable = write(stage / driver.GAME, f"fixture {driver.ID} {driver.RECIPE}".encode())
        executable.chmod(0o700)
        for name in ("d3d10core", "d3d11", "dxgi", "winemetal"):
            write(stage / "port/build/dxmt" / (name + ".dylib"))

    def main(self, *args):
        # The real entry point changes the process umask and signal handlers.
        mask = os.umask(0o077)
        try:
            with patch.object(signal, "signal"):
                return driver.main(list(args))
        finally:
            os.umask(mask)

    def advance_game(self):
        other = game(self.base / "New revision", b"second")
        self.override(driver, ID="101", VERSION="2.0", RECIPE=1,
                      EXPECTED=driver.pin_install.fingerprint(other))

    def caches(self):
        return [write(self.session / folder / "entry", b"cached")
                for folder in ("game/Cache", "dxmt-cache")]

    def test_clean_status_discovers_windows_copy_without_installing(self):
        self.assertEqual(self.main("status"), 0)
        fields = driver.emit.call_args.kwargs
        self.assertEqual((fields["ready"], fields["rebuild"], fields["error"]), (False, False, ""))
        self.assertTrue(fields["tools"] and fields["downloadAvailable"])
        self.assertFalse(fields["steamInstalled"] or self.current.exists())
        copy = game(self.root.parent / "local.Obelisk/Games/Steam/steam-387990-windows", b"first")
        self.assertEqual(driver.read_status(self.root)["gamePath"], str(copy))

    def test_install_is_private_and_rebuilds_only_for_a_new_recipe(self):
        self.assertEqual(self.main("install", "--folder", str(self.original)), 0)
        boot, profile, pinned = driver.paths(self.root)
        self.assertEqual(profile, self.session)
        self.assertTrue(boot.samefile(self.current / driver.GAME))
        self.assertEqual(driver.read_status(self.root)["worlds"], 1)
        self.assertTrue(driver.read_status(self.root)["cloudReady"])
        old = boot.read_bytes()
        caches = self.caches()
        write(self.original / "Release/ScrapMechanic.exe", b"changed outside the app")
        driver.pin_install.check(pinned)
        self.assertFalse(driver.read_status(self.root)["rebuild"])
        self.override(driver, RECIPE=2)
        info = driver.read_status(self.root)
        self.assertTrue(info["ready"] and info["rebuild"] and info["rebuildLocal"])
        self.assertEqual(driver.rebuild_source(self.root), pinned)
        self.assertEqual(self.main("install", "--rebuild"), 0)
        self.assertNotEqual(boot.read_bytes(), old)
        self.assertEqual(driver.installed_info(self.root)["recipe"], 2)
        self.assertFalse(driver.read_status(self.root)["rebuild"])
        self.assertTrue(all(p.read_bytes() == b"cached" for p in caches))
        self.assertEqual(self.main("install", "--steam"), 0)
        self.override(driver, RECIPE=1)
        self.assertEqual(self.main("install", "--rebuild"), 0)
        self.assertEqual(driver.compiler.build.call_count, 2)
        steam_download.download.assert_not_called()

    def test_revision_change_keeps_previous_build_playable_until_verified_replacement(self):
        driver.install(self.root, self.original)
        caches = self.caches()
        self.advance_game()
        candidate = game(self.steam / "steamapps/common/Scrap Mechanic", b"wrong revision")
        info = driver.read_status(self.root)
        self.assertEqual((info["build"], info["version"]), ("100", "1.0"))
        self.assertTrue(info["ready"] and info["rebuild"])
        self.assertFalse(info["rebuildLocal"])
        self.assertEqual(self.main("install", "--rebuild"), 1)
        self.assertTrue(driver.paths(self.root)[0].is_file())
        game(candidate, b"second")
        self.assertTrue(driver.read_status(self.root)["rebuildLocal"])
        self.assertEqual(self.main("install", "--rebuild"), 0)
        self.assertFalse(any(p.exists() for p in caches))
        info = driver.read_status(self.root)
        self.assertEqual((info["build"], info["version"], info["rebuild"]), ("101", "2.0", False))
        self.assertTrue(info["ready"])

    def test_cancelled_download_cannot_modify_old_revision(self):
        driver.install(self.root, self.original)
        self.advance_game()
        old = self.current / "pinned/Release/ScrapMechanic.exe"

        def interrupt(tool, dest, relay):
            clone = dest / "Release/ScrapMechanic.exe"
            self.assertFalse(clone.samefile(old))
            self.assertFalse((dest / "revision.json").exists())
            clone.write_bytes(b"partial update")
            driver.cancelled()

        steam_download.download.side_effect = interrupt
        self.assertEqual(self.main("install", "--steam"), 130)
        self.assertEqual(old.read_bytes(), b"first")
        self.assertTrue(driver.read_status(self.root)["ready"])
        self.assertEqual(driver.compiler.build.call_count, 1)

    def test_cancelled_build_never_publishes_partial_files(self):
        driver.install(self.root, self.original)
        self.override(driver, RECIPE=2)
        before = driver.installed_info(self.root)
        driver.compiler.build.side_effect = driver.compiler.Cancelled()
        self.assertEqual(self.main("install", "--rebuild"), 130)
        self.assertIn("cancelled", driver.emit.call_args.kwargs["message"])
        self.assertEqual(driver.installed_info(self.root), before)
        self.assertTrue(driver.read_status(self.root)["ready"])
        self.assertEqual(driver.bundle.call_count, 1)

    def test_swap_failure_restores_caches_and_old_build(self):
        driver.install(self.root, self.original)
        caches = self.caches()
        self.advance_game()
        stage = self.base / "job/ready"
        stage.mkdir(parents=True)
        libc = Mock()
        libc.CDLL.return_value.renamex_np.return_value = -1
        libc.get_errno.return_value = 5
        with patch.object(driver, "ctypes", libc), self.assertRaises(OSError):
            driver.activate(stage, self.root)
        self.assertTrue(all(p.read_bytes() == b"cached" for p in caches))
        self.assertEqual(driver.installed_info(self.root)["build"], "100")
        self.assertTrue(driver.read_status(self.root)["ready"])

    def test_activation_refuses_to_replace_unexpected_contents(self):
        driver.install(self.root, self.original)
        foreign = write(self.current / "unrelated.db", b"keep")
        self.override(driver, RECIPE=2)
        with self.assertRaisesRegex(ValueError, "Unexpected files"):
            driver.install(self.root, None, rebuild=True)
        self.assertEqual(foreign.read_bytes(), b"keep")
        self.assertEqual(driver.installed_info(self.root)["recipe"], 1)
        self.assertEqual(driver.compiler.build.call_count, 1)

    def test_malformed_receipt_offers_explicit_repair(self):
        driver.install(self.root, self.original)
        receipt = self.current / "receipt.json"
        good = driver.installed_info(self.root)
        for malformed in (
            [], None, {}, dict(good, files=[]), dict(good, build="unknown"), dict(good, build=100),
            dict(good, build="000100"), dict(good, build="0"), dict(good, build="9" * 5000),
            dict(good, recipe=None), dict(good, recipe=True), dict(good, recipe=-1),
            {k: v for k, v in good.items() if k != "build"},
            {k: v for k, v in good.items() if k != "recipe"},
        ):
            with self.subTest(value=str(malformed)[:80]):
                receipt.write_text(json.dumps(malformed))
                self.assertEqual(self.main("status"), 0)
                info = driver.emit.call_args.kwargs
                self.assertFalse(info["ready"] or info["rebuild"])
                self.assertIn("receipt", info["error"])
                self.assertEqual(self.main("install", "--rebuild"), 1)
        self.assertEqual(driver.compiler.build.call_count, 1)
        caches = self.caches()
        for raw in (b'{"partial":', b"\xff", b"[]"):
            receipt.write_bytes(raw)
            self.assertFalse(driver.read_status(self.root)["ready"])
            self.assertEqual(self.main("install", "--folder", str(self.original)), 0)
            self.assertEqual(driver.installed_info(self.root), good)
            self.assertTrue(driver.read_status(self.root)["ready"])
        self.assertFalse(any(p.exists() for p in caches))

    def test_known_build_recovers_display_version_without_recompiling(self):
        driver.install(self.root, self.original)
        receipt = self.current / "receipt.json"
        good = driver.installed_info(self.root)
        for malformed in (dict(good, version=None), dict(good, version="stale"),
                          {k: v for k, v in good.items() if k != "version"}):
            receipt.write_text(json.dumps(malformed))
            info = driver.read_status(self.root)
            self.assertEqual(info["version"], driver.VERSION)
            self.assertTrue(info["ready"] and not info["rebuild"])
            self.assertEqual(self.main("install", "--steam"), 0)
        self.assertEqual(driver.compiler.build.call_count, 1)
        steam_download.download.assert_not_called()
        self.advance_game()
        self.assertFalse(driver.read_status(self.root)["ready"])

    def test_linked_receipt_never_reads_or_replaces_external_metadata(self):
        driver.install(self.root, self.original)
        receipt = self.current / "receipt.json"
        original = receipt.read_bytes()
        external = receipt.rename(self.base / "external.json")
        receipt.symlink_to(external)
        self.assertFalse(driver.read_status(self.root)["ready"])
        self.assertEqual(self.main("install", "--steam"), 1)
        self.assertEqual(external.read_bytes(), original)
        self.assertTrue(receipt.is_symlink())
        self.assertEqual(driver.compiler.build.call_count, 1)
        steam_download.download.assert_not_called()

    def test_bad_revision_incomplete_shader_and_links_never_reach_compiler(self):
        for name, mutation in (
            ("unknown", lambda p: write(p / "Release/unexpected.dll")),
            ("shader", lambda p: write(p / "Cache/Shaders/Release/shaders.sbc", b"")),
            ("empty", lambda p: (p / "Survival/data").unlink()),
            ("release link", lambda p: (p / "Release/link").symlink_to(self.world)),
            ("nested link", lambda p: (p / "Data/link").symlink_to(self.world)),
        ):
            with self.subTest(name=name):
                source = game(self.base / name, b"first")
                mutation(source)
                self.assertEqual(self.main("install", "--folder", str(source)), 1)
                self.assertFalse(self.current.exists())
        driver.compiler.build.assert_not_called()

    def test_replaced_launcher_and_damaged_game_fail_status_and_rebuild(self):
        driver.install(self.root, self.original)
        boot, _, pinned = driver.paths(self.root)
        boot.unlink()
        write(boot, (self.current / driver.GAME).read_bytes()).chmod(0o700)
        self.assertFalse(driver.read_status(self.root)["ready"])
        boot.unlink()
        os.link(self.current / driver.GAME, boot)
        self.assertTrue(driver.read_status(self.root)["ready"])
        write(pinned / "Release/fixture.dll", b"changed")
        self.assertFalse(driver.read_status(self.root)["ready"])
        self.assertEqual(self.main("install", "--rebuild"), 1)
        self.assertEqual(driver.compiler.build.call_count, 1)

    def test_exclusive_lock_session_and_source_guards(self):
        with driver.exclusive(self.root):
            self.assertEqual(self.main("install", "--steam"), 1)
        with (self.session / "native.lock").open("w") as lock:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
            self.assertEqual(self.main("install", "--steam"), 1)
        self.assertEqual(self.main("install", "--folder", str(self.session)), 1)
        self.assertEqual(self.main("install", "--folder", str(self.base)), 1)
        (self.root / "build.log").symlink_to(self.world)
        self.assertEqual(self.main("install", "--folder", str(self.original)), 1)
        driver.compiler.build.assert_not_called()
        steam_download.download.assert_not_called()


if __name__ == "__main__":
    unittest.main()
