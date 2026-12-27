"""Offline tests. Only a synthetic, locally generated helper is executed."""
import contextlib
import hashlib
import io
import os
from pathlib import Path
import shlex
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import stage_steam
import steam_download as steam


def matrix(n, center):
    """Finder patterns and quiet zones only. No encoded URL or login data."""
    rows = [["0"] * n for _ in range(n)]
    for x, y in ((4, 4), (4, n - 11), (n - 11, 4)):
        for dx in range(7):
            for dy in range(7):
                rows[y + dy][x + dx] = "0" if max(abs(dx - 3), abs(dy - 3)) == 2 else "1"
    rows[n // 2][n // 2] = center
    return ["".join(row) for row in rows]


def art(rows):
    lines = ["Use the Steam Mobile App to sign in with this QR code:"]
    lines.extend(row.replace("0", "  ").replace("1", "██") for row in rows)
    return "\r\n".join(lines) + "\r\n"


FIRST, NEXT = matrix(29, "1"), matrix(41, "0")
FIXTURE = """
import os, signal, sys, time
from pathlib import Path
home = Path.cwd()
assert home == Path(os.environ["HOME"]) == Path(os.environ["CFFIXED_USER_HOME"])
assert "INHERITED_SECRET" not in os.environ
assert sys.stdin.read(1) == ""
store = home / "Library/Application Support/IsolatedStorage/mock/AssemFiles"
if sys.argv[1:] == ["-V"]:
    store.mkdir(parents=True)
    sys.exit(0)
account = store / "account.config"
assert account.is_symlink() and account.resolve() == Path(os.devnull)
account.write_text("mock-private-token")
assert not account.read_bytes()
args = sys.argv[1:]
destination = Path(args[args.index("-dir") + 1])
assert args == ["-app", "387990", "-os", "windows", "-osarch", "64", "-dir", str(destination),
                "-qr", "-validate", "-loginid", args[-1]]
assert 0 < int(args[-1]) < 2**32
destination.mkdir(exist_ok=True)
(destination / "home").write_text(str(home))
(destination / "pid").write_text(str(os.getpid()))
print("mock-private-stderr", file=sys.stderr, flush=True)
print("Logging in with QR code...", flush=True)
"""
LOGIN = """
print("Success! Next time you can login with -username mock-private-account -remember-password instead of -qr.")
print("Got 4 licenses for account!")
print("Using app branch: 'public'.")
"""
GAME = """
(destination / "Release").mkdir()
(destination / "Release/ScrapMechanic.exe").touch()
(destination / "Data").mkdir()
print("Processing depot 387992")
print("Downloading depot 387992 manifest")
print("Processing depot 387993")
print("Downloading depot 387993 manifest")
print("Downloading depot 387992")
print(" 50.00% /mock-private-path")
print(" 12.00% /mock-private-path")
print("100.00% /mock-private-path")
print("Downloading depot 387993")
print(" 50,00% /mock-private-path")
print("100.00% /mock-private-path")
print("Total downloaded: 0 bytes (0 bytes uncompressed) from 2 depots")
"""


class DownloadTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name).resolve()
        self.helper = self.root / "Test helper"
        self.game = self.root / "Scrap Mechanic"
        self.events = []
        self.helper.write_text("#!/bin/sh\nexec " + shlex.quote(sys.executable) +
                               ' -I -B ' + shlex.quote(str(self.root / "fixture.py")) + ' "$@"\n')
        self.helper.chmod(0o700)
        helper_digest = hashlib.sha256(self.helper.read_bytes()).hexdigest()
        for p in (patch.object(steam, "HELPER_SHA256", helper_digest),
                  patch.dict(os.environ, INHERITED_SECRET="mock-private-env")):
            p.start()
            self.addCleanup(p.stop)

    def emit(self, event, **data):
        self.events.append((event, data))

    def exercise(self, body, header=FIXTURE, emit=None):
        (self.root / "fixture.py").write_text(header + body)
        captured = io.StringIO()
        try:
            with contextlib.redirect_stdout(captured), contextlib.redirect_stderr(captured):
                steam.download(self.helper, self.game, emit or self.emit)
        finally:
            self.assertEqual(captured.getvalue(), "")
            self.assertNotIn("mock-private", repr(self.events))
            if (self.game / "home").is_file():
                self.assertFalse(Path((self.game / "home").read_text()).exists())
                with self.assertRaises(ProcessLookupError):
                    os.kill(int((self.game / "pid").read_text()), 0)

    def test_sign_in_rotation_download_and_cleanup(self):
        transcript = art(FIRST) + "\nThe QR code has changed:\n" + art(NEXT)
        # Split a UTF-8 full block inside the first matrix.
        raw = transcript.encode()
        split = raw.index("█".encode()) + 1
        self.exercise(f"os.write(1, {raw[:split]!r})\ntime.sleep(.03)\nos.write(1, {raw[split:]!r})\n"
                      + LOGIN + GAME)
        self.assertEqual([e["rows"] for k, e in self.events if k == "qr"], [FIRST, NEXT])
        self.assertEqual([k for k, e in self.events[:4]], ["progress", "qr", "qr", "progress"])
        self.assertEqual(self.events[0][1]["stage"], "Authorizing")
        self.assertEqual(self.events[3][1]["stage"], "Downloading")
        progress = [e["fraction"] for k, e in self.events if k == "progress"]
        self.assertEqual(progress, sorted(progress))
        self.assertEqual(set(progress), {0, .25, .5, .75, 1})

    def test_deny_missing_license_including_exit_zero(self):
        for line in ("App 387990 (mock-private-name) is not available from this account.",
                     "Depot 387993 is not available from this account.",
                     "No valid depot key for 387993, unable to download."):
            with self.subTest(line=line), self.assertRaisesRegex(RuntimeError, "owns the game"):
                self.exercise(f"print({line!r})")

    def test_failure_and_redaction(self):
        for line, expected in (
            ("Failed to authenticate with Steam: mock-private-detail", "sign-in"),
            ("Could not connect to Steam after 10 tries", "internet"),
            ("Failed to allocate file /mock-private-path", "disk space"),
            ("mock-private-unknown", "sign-in"),
        ):
            with self.subTest(line=line), self.assertRaisesRegex(RuntimeError, expected) as error:
                self.exercise(f"print({line!r}, file=sys.stderr)\nsys.exit(1)")
            self.assertNotIn("mock-private", str(error.exception))

    def test_qr_corruption_and_truncation(self):
        for text in (art(FIRST).replace("█", " ", 1), art(FIRST)[:-5], art(FIRST)[:120],
                     art(["0" * 29] * 29)):
            with self.subTest(length=len(text)), self.assertRaisesRegex(RuntimeError, "incomplete QR"):
                self.exercise(f"os.write(1, {text.encode()!r})")
        self.assertFalse(any(k == "qr" for k, _ in self.events))

    def test_incomplete_download_never_reports_completion(self):
        with self.assertRaisesRegex(RuntimeError, "finish downloading"):
            self.exercise(f"os.write(1, {art(FIRST).encode()!r})\n" + LOGIN +
                          GAME.replace("from 2 depots", "from 1 depots"))
        self.assertFalse(any(e.get("fraction") == 1 for _, e in self.events))

    def test_cancellation_reaps_child_and_removes_profile(self):
        class Cancelled(BaseException):
            pass

        def cancel(event, **data):
            if event == "qr":
                raise Cancelled
            self.emit(event, **data)

        with self.assertRaises(Cancelled):
            self.exercise(f"os.write(1, {art(FIRST).encode()!r})\ntime.sleep(60)", emit=cancel)

    def test_unrecognized_store_fails_before_authentication(self):
        with self.assertRaisesRegex(RuntimeError, "isolate Steam"):
            self.exercise("", header="")
        self.assertFalse(self.game.exists())

    def test_tampered_helper_and_archive_fail_closed(self):
        self.helper.write_text("tampered")
        with self.assertRaisesRegex(RuntimeError, "damaged"):
            self.exercise("")
        target = self.root / "untrusted"
        with self.assertRaisesRegex(RuntimeError, "SHA-256"):
            stage_steam.stage(target, self.helper, self.helper)
        self.assertFalse(target.exists())


if __name__ == "__main__":
    unittest.main()
