"""SteamRE DepotDownloader adapter for the player's own Scrap Mechanic install."""
import contextlib
import hashlib
import os
from pathlib import Path
import re
import secrets
import selectors
import signal
import subprocess
import tempfile
import time

HELPER_SHA256 = "e5588dff802b7395b22b308ee796dd57bacbbbb2decddb12fd94101cb4f40fa5"
_QR_PROMPT = "Use the Steam Mobile App to sign in with this QR code:"
_QR_ERROR = "Steam sent an incomplete QR code. Try signing in again."
_SIGN_IN = "Steam sign-in failed or expired. Try again with the Steam mobile app."
_ACCESS = "Steam did not grant access to Scrap Mechanic. Sign in with an account that owns the game."
_NETWORK = "Could not reach Steam. Check your internet connection and try again."
_DOWNLOAD = "Steam did not finish downloading Scrap Mechanic. Check your connection and try again."
_HELPER = "The Steam download helper is missing or damaged. Open a fresh copy of ScrapMac."


def _check_helper(tool):
    digest = hashlib.sha256()
    try:
        with tool.open("rb") as f:
            for block in iter(lambda: f.read(1024 * 1024), b""):
                digest.update(block)
    except OSError:
        raise RuntimeError(_HELPER) from None
    if digest.hexdigest() != HELPER_SHA256 or not os.access(tool, os.X_OK):
        raise RuntimeError(_HELPER)


def _private_environment(tool, home):
    # 3.4.0 writes a refresh token even without -remember-password. Its -V
    # path initializes the exact same .NET isolated store without networking.
    # Locate that store in a fresh private profile and discard account writes
    # before allowing the first sign-in attempt.
    env = {key: str(home) for key in (
        "HOME", "CFFIXED_USER_HOME", "DOTNET_CLI_HOME", "TMPDIR",
        "DOTNET_BUNDLE_EXTRACT_BASE_DIR", "XDG_CONFIG_HOME", "XDG_DATA_HOME",
    )}
    env.update(PATH="/usr/bin:/bin", LANG="en_US.UTF-8", LC_ALL="en_US.UTF-8",
               DOTNET_EnableDiagnostics="0")
    probe = subprocess.run([tool, "-V"], cwd=home, env=env, timeout=20,
                           stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                           stderr=subprocess.DEVNULL)
    if probe.returncode:
        raise RuntimeError(_HELPER)
    stores = list((home / "Library/Application Support/IsolatedStorage").rglob("AssemFiles"))
    if len(stores) != 1 or not stores[0].is_dir() or stores[0].resolve() != stores[0]:
        raise RuntimeError("Could not isolate Steam sign-in on this Mac. No sign-in was attempted.")
    (stores[0] / "account.config").symlink_to(os.devnull)
    return env


def _qr_row(rows, line):
    # QRCoder's GetLineByLineGraphic(1) uses two full blocks or two spaces
    # per module. Four white quiet-zone rows on each end are significant.
    width = len(line) // 2
    if (not 29 <= width <= 185 or (width - 29) % 4 or
            (rows and width != len(rows[0])) or line[::2] != line[1::2] or
            not set(line) <= {" ", "█"}):
        raise RuntimeError(_QR_ERROR)
    row = line[::2].replace("█", "1").replace(" ", "0")
    if ("1" in row[:4] + row[-4:] or
            (len(rows) < 4 or len(rows) >= width - 4) and "1" in row):
        raise RuntimeError(_QR_ERROR)
    rows.append(row)
    if len(rows) < width:
        return False
    finder = ["1111111", "1000001", "1011101", "1011101", "1011101", "1000001", "1111111"]
    for x, y in ((4, 4), (width - 11, 4), (4, width - 11)):
        if [r[x:x+7] for r in rows[y:y+7]] != finder:
            raise RuntimeError(_QR_ERROR)
    return True


class _Output:
    """Allowlist UI events. Never forward a transcript, account name or path."""

    def __init__(self, emit):
        self.emit = emit
        self.rows = None
        self.presented = False
        self.authorized = False
        self.depots = []
        self.active = None
        self.fraction = -1
        self.complete = False

    def _progress(self, value):
        # The helper reports a percentage per file, relative to its depot.
        # Limit UI updates and ignore out-of-order callbacks from workers.
        fraction = (self.depots.index(self.active) + value / 100) / len(self.depots)
        if self.fraction + .002 <= fraction < 1:
            self.fraction = fraction
            self.emit("progress", stage="Downloading", message="Downloading Scrap Mechanic from Steam…",
                      fraction=fraction)

    def line(self, line):
        if self.rows is not None:
            if _qr_row(self.rows, line):
                rows, self.rows = self.rows, None
                self.presented = True
                self.emit("qr", rows=rows)
            return
        if line == _QR_PROMPT:
            self.rows = []
            return
        if "is not available from this account" in line or line.startswith("No valid depot key for"):
            raise RuntimeError(_ACCESS)
        if line.startswith(("Failed to authenticate with Steam", "Unable to login to Steam3",
                            "Access token was rejected", "This account is protected by Steam Guard",
                            "No username given", "Logging anonymously", "Enter account password")):
            raise RuntimeError(_SIGN_IN)
        if line.startswith(("Could not connect to Steam", "Unable to get steam3 credentials",
                            "Error: InitializeSteam failed", "Unable to get license list")):
            raise RuntimeError(_NETWORK)
        if ("No space left on device" in line or "Failed to allocate file" in line or
                "Failed to resize file" in line or "Unable to create install directories" in line):
            raise RuntimeError("Steam could not write the game files. Check available disk space and try again.")
        if line.startswith(("Unable to download manifest", "Couldn't find any depots",
                            "App 387990 was not completely downloaded")):
            raise RuntimeError(_DOWNLOAD)
        if self.presented and not self.authorized and (
                line.startswith(("Success! Next time", "Using Steam3 suggested CellID:", "Using app branch:"))
                or re.fullmatch(r"Got \d+ licenses for account!", line)):
            self.authorized = True
            self.emit("progress", stage="Downloading", message="Checking access to Scrap Mechanic…",
                      fraction=0.0)
        if not self.authorized:
            return
        if match := re.fullmatch(r"Processing depot (\d+)", line):
            self.depots.append(match[1])
        elif match := re.fullmatch(r"Downloading depot (\d+)", line):
            if match[1] in self.depots:
                self.active = match[1]
                self._progress(0)
        elif self.active and (match := re.match(r"\s*(\d{1,3}(?:[.,]\d+)?)%\s", line)):
            self._progress(min(100, float(match[1].replace(",", "."))))
        elif match := re.fullmatch(r"Total downloaded: \d+ bytes \(\d+ bytes uncompressed\) from (\d+) depots", line):
            self.complete = int(match[1]) == len(self.depots) >= 2


def _read_output(pipe, output):
    # Pipe reads may split UTF-8 blocks or include many file progress lines.
    # Check for a closed UI or a stalled login even when the helper is silent.
    started = last = time.monotonic()
    parent = os.getppid()
    tail = b""
    with selectors.DefaultSelector() as selector:
        selector.register(pipe, selectors.EVENT_READ)
        while True:
            now = time.monotonic()
            if parent != os.getppid():
                raise RuntimeError("Steam download cancelled.")
            if not output.authorized and now - started > (300 if output.presented else 120):
                raise RuntimeError(_SIGN_IN if output.presented else _NETWORK)
            if now - last > 900:
                raise RuntimeError(_DOWNLOAD)
            if not selector.select(1):
                continue
            chunk = os.read(pipe.fileno(), 32768)
            if not chunk:
                if tail:
                    output.line(tail.rstrip(b"\r").decode("utf-8", errors="replace"))
                return
            last = time.monotonic()
            *lines, tail = (tail + chunk).split(b"\n")
            if len(tail) > 65536:
                raise RuntimeError(_DOWNLOAD)
            for line in lines:
                output.line(line.rstrip(b"\r").decode("utf-8", errors="replace"))


def _run(command, home, env, output):
    child = subprocess.Popen(command, cwd=home, env=env, start_new_session=True,
                             stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT)
    try:
        _read_output(child.stdout, output)
        code = child.wait(timeout=10)
    finally:
        child.stdout.close()
        if child.poll() is None:
            with contextlib.suppress(ProcessLookupError):
                os.killpg(child.pid, signal.SIGTERM)
            try:
                child.wait(timeout=2)
            except subprocess.TimeoutExpired:
                with contextlib.suppress(ProcessLookupError):
                    os.killpg(child.pid, signal.SIGKILL)
                child.wait()
    if output.rows is not None:
        raise RuntimeError(_QR_ERROR)
    if code or not output.complete:
        raise RuntimeError(_DOWNLOAD if output.authorized else _SIGN_IN)


def download(tool: Path, destination: Path, emit):
    """Fetch the current Windows x64 public branch into an installer-owned folder.

    Send only in-memory QR matrices and fixed progress messages to the UI.
    The caller handles clearing the QR on stage change, cancellation and error.
    """
    tool, destination = Path(tool).resolve(), Path(destination).resolve()
    _check_helper(tool)
    emit("progress", stage="Authorizing", message="Connecting to Steam…", fraction=0.0)
    command = [tool, "-app", "387990", "-os", "windows", "-osarch", "64", "-dir", destination,
               "-qr", "-validate", "-loginid", str(secrets.randbelow(2**31 - 1) + 1)]
    try:
        with tempfile.TemporaryDirectory(prefix="scrap-steam-") as tmp:
            home = Path(tmp).resolve()
            env = _private_environment(tool, home)
            _run(command, home, env, _Output(emit))
        if not ((destination / "Release/ScrapMechanic.exe").is_file() and (destination / "Data").is_dir()):
            raise RuntimeError(_DOWNLOAD)
    except (OSError, subprocess.SubprocessError):
        raise RuntimeError("Could not run the Steam download. Check disk space and try again.") from None
    emit("progress", stage="Downloading", message="Steam download complete.", fraction=1.0)
