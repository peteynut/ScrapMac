"""Create one private Sparkle signing seed outside version control. Print only its public key."""
import argparse
import base64
import os
from pathlib import Path
import subprocess
import tempfile

PROJECT = Path(__file__).resolve().parents[1]


def public_key(seed):
    """Derive a raw Ed25519 public key with Apple's CryptoKit. Use a private stdin pipe."""
    source = """
import Foundation
import CryptoKit
let input = FileHandle.standardInput.readDataToEndOfFile()
let key = try Curve25519.Signing.PrivateKey(rawRepresentation: input)
FileHandle.standardOutput.write(key.publicKey.rawRepresentation)
"""
    with tempfile.TemporaryDirectory() as tmp:
        env = dict(PATH="/usr/bin:/bin", TMPDIR=tmp, HOME=tmp, CFFIXED_USER_HOME=tmp,
                   CLANG_MODULE_CACHE_PATH=tmp)
        result = subprocess.run(["/usr/bin/swift", "-module-cache-path", tmp, "-e", source],
                                env=env, input=seed, stdout=subprocess.PIPE, check=True)
    if len(result.stdout) != 32:
        raise RuntimeError("Unable to derive Sparkle public key")
    return base64.b64encode(result.stdout).decode("ascii")


def generate(directory):
    directory = Path(directory).expanduser().resolve()
    ancestors = (directory, *directory.parents)
    if PROJECT in ancestors or any((p / ".git").exists() for p in ancestors):
        raise ValueError("Use a private directory outside version control")
    directory.mkdir(mode=0o700, parents=True, exist_ok=True)
    stat = directory.stat()
    if stat.st_uid != os.getuid() or stat.st_mode & 0o077:
        raise ValueError("Use a private directory owned by you with permissions 0700")
    seed = os.urandom(32)
    public = public_key(seed)
    fd = os.open(directory / "sparkle.key", os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600)
    with os.fdopen(fd, "wb") as file:
        os.fchmod(file.fileno(), 0o600)
        file.write(base64.b64encode(seed) + b"\n")
        file.flush()
        os.fsync(file.fileno())
    return public


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path, help="Private directory for the new sparkle.key file")
    try:
        print(generate(parser.parse_args().directory))
    except (OSError, ValueError, RuntimeError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"Key creation failed. {error}\n")
