"""Build verified Sparkle GitHub release assets locally. This command never uploads anything."""
import argparse
import base64
import os
from pathlib import Path
import plistlib
import re
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
from zipfile import ZipFile, BadZipFile

if __package__:
    from .sparkle_key import public_key
else:
    from sparkle_key import public_key

NS = "{http://www.andymatuschak.org/xml-namespaces/sparkle}"
FEED = re.compile(r"(https://github\.com/[A-Za-z0-9-]+/[A-Za-z0-9_.-]+/releases)/latest/download/appcast\.xml")
ASSET = re.compile(r"[A-Za-z0-9][A-Za-z0-9._-]*")


def signing_key(key_file, app):
    if key_file is not None:
        if key_file.resolve().is_relative_to(app):
            raise ValueError("The signing key must be outside the application")
        with key_file.open("rb") as file:
            if os.fstat(file.fileno()).st_mode & 0o077:
                raise ValueError("Keep the private signing key readable only by its owner (0600)")
            key = file.read(1024)
    elif "SPARKLE_PRIVATE_KEY" in os.environ:
        key = os.environ["SPARKLE_PRIVATE_KEY"].encode()
    elif not sys.stdin.isatty():
        key = sys.stdin.buffer.read(1024)
    else:
        raise ValueError("Provide --key-file, SPARKLE_PRIVATE_KEY or a private key via stdin")
    key = key.strip()
    try:
        seed = base64.b64decode(key, validate=True)
    except ValueError:
        seed = b""
    if len(seed) != 32:
        raise ValueError("Expected a Sparkle base64-encoded 32-byte Ed25519 seed")
    return key + b"\n", public_key(seed)


def version(info):
    value = info.get("CFBundleVersion", "")
    if not isinstance(value, str) or not re.fullmatch(r"[1-9][0-9]*", value):
        raise ValueError("Use a positive integer string for CFBundleVersion")
    return value


def prior_version(archive, name, info):
    with ZipFile(archive) as file:
        entry = name + "/Contents/Info.plist"
        if entry not in file.namelist():
            raise ValueError("Use a previous release ZIP of the same application")
        previous = plistlib.loads(file.read(entry))
    for field in ("CFBundleIdentifier", "SUPublicEDKey", "SUFeedURL"):
        if previous.get(field) != info[field]:
            raise ValueError(f"Previous archive has a different {field}")
    number = version(previous)
    if int(number) >= int(version(info)):
        raise ValueError("Increment CFBundleVersion before making a release")
    return number


def verify_assets(feed, info, prefix, archive, previous, verify):
    verify(feed)
    channel = ET.parse(feed).getroot().find("channel")
    if channel is None or channel.findtext(NS + "bundleIdentifier") != info["CFBundleIdentifier"]:
        raise ValueError("Appcast needs a matching signed bundle identifier")
    items = channel.findall("item")
    if len(items) != 1 or items[0].findtext(NS + "version") != version(info):
        raise ValueError("Expected only the current release in this appcast")
    item = items[0]
    enclosures = item.findall("enclosure")
    if len(enclosures) != 1 or enclosures[0].get("url") != prefix + archive.name:
        raise ValueError("Missing full release ZIP in the appcast")
    files = [feed]
    for entry in enclosures + item.findall(NS + "deltas/enclosure"):
        url = entry.get("url", "")
        name = url.removeprefix(prefix)
        if not url.startswith(prefix) or not ASSET.fullmatch(name):
            raise ValueError("Use simple GitHub asset names without spaces or URL escapes")
        path = feed.parent / name
        if path != archive:
            source = entry.get(NS + "deltaFrom")
            if source not in previous or path.suffix != ".delta":
                raise ValueError("Unexpected delta in appcast")
            previous.remove(source)
        signature = entry.get(NS + "edSignature")
        if not signature or entry.get("length") != str(path.stat().st_size):
            raise ValueError("Missing signature or incorrect length for " + name)
        verify(path, signature)
        files.append(path)
    if previous:
        raise ValueError("Sparkle omitted the delta from build(s) " + ", ".join(sorted(previous))
                         + ". Confirm the old ZIP is valid or omit --previous for a full-only update.")
    return files


def publish(app, output, sparkle, tag, previous=(), key_file=None, notes=None):
    app = app.resolve(strict=True)
    if output.exists() or output.is_symlink() or output.resolve().is_relative_to(app):
        raise ValueError("Choose a new release directory outside the app")
    output = output.resolve()
    if not ASSET.fullmatch(tag) or app.suffix != ".app" or not ASSET.fullmatch(app.stem):
        raise ValueError("Use a GitHub-safe tag and app name")
    info = plistlib.loads((app / "Contents/Info.plist").read_bytes())
    build = version(info)
    feed_match = FEED.fullmatch(info.get("SUFeedURL", ""))
    if not feed_match or not info.get("CFBundleIdentifier"):
        raise ValueError("Expected a bundle ID and a GitHub releases/latest/download/appcast.xml feed")
    for flag in ("SURequireSignedFeed", "SURequireFeedBundleIdentifier", "SUVerifyUpdateBeforeExtraction"):
        if info.get(flag) is not True:
            raise ValueError(f"Enable {flag} in the application before signing it")
    prefix = feed_match[1] + "/download/" + tag + "/"
    key, public = signing_key(key_file, app)
    if public != info.get("SUPublicEDKey"):
        raise ValueError("The signing key does not match the app’s SUPublicEDKey")
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        workspace = Path(tmp)
        # Isolate Sparkle's extracted-archive cache. Never forward environment secrets.
        env = dict(PATH="/usr/bin:/bin", HOME=tmp, CFFIXED_USER_HOME=tmp, TMPDIR=tmp)
        archives = workspace / "archives"
        archives.mkdir()
        sources = set()
        for prior in previous:
            number = prior_version(prior, app.name, info)
            if number in sources:
                raise ValueError("Supply only one previous ZIP for each build")
            sources.add(number)
            shutil.copyfile(prior, archives / f"previous-{number}.zip")
        archive = archives / f"{app.stem}-{tag}.zip"
        subprocess.run(["/usr/bin/codesign", "--verify", "--deep", "--strict", app], check=True, env=env)
        subprocess.run(["/usr/bin/ditto", "-c", "-k", "--sequesterRsrc", "--keepParent", app, archive],
                       check=True, env=env)
        if notes:
            shutil.copyfile(notes, archive.with_suffix(".txt"))

        def signed(tool, *args):
            cmd = [sparkle / "bin" / tool, "--ed-key-file", "-", *args]
            process = subprocess.run(cmd, input=key, env=env, capture_output=True)
            if process.returncode:
                # Keep tool output private. Some versions of macOS need Launch Services
                # to identify extracted .app bundles inside the appcast generator.
                if b"No supported items" in process.stdout + process.stderr:
                    raise RuntimeError("Sparkle could not identify the Mac app in a ZIP. Check its structure "
                                       "and run this command in a Mac session with access to Launch Services.")
                raise RuntimeError(f"Sparkle {tool} failed (code {process.returncode}). "
                                   "Check the signatures, app structure, supplied archives and file permissions.")

        feed = archives / "appcast.xml"
        signed("generate_appcast", "--versions", build, "--maximum-versions", "1",
               "--maximum-deltas", str(len(sources)), "--download-url-prefix", prefix,
               "--embed-release-notes", "-o", feed, archives)
        assets = verify_assets(feed, info, prefix, archive, sources,
                               lambda *args: signed("sign_update", "--verify", *args))
        ready = workspace / "release"
        ready.mkdir()
        for file in assets:
            file.rename(ready / file.name)
        ready.rename(output)
    return sorted(output.iterdir())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("app", type=Path)
    parser.add_argument("output", type=Path, help="New output directory for this release")
    parser.add_argument("--sparkle", type=Path, required=True, help="Directory produced by stage_sparkle.py")
    parser.add_argument("--tag", required=True, help="Planned GitHub release tag, e.g. v1.0.1")
    parser.add_argument("--previous", type=Path, action="append", default=[], help="Trusted prior release ZIP (repeatable)")
    parser.add_argument("--key-file", type=Path, help="Private file outside the project, otherwise SPARKLE_PRIVATE_KEY or stdin")
    parser.add_argument("--notes", type=Path, help="Plain text release notes to embed in the signed feed")
    try:
        for asset in publish(**vars(parser.parse_args())):
            print(f"{asset.name} ({asset.stat().st_size:,} bytes)")
    except (OSError, ValueError, RuntimeError, BadZipFile, ET.ParseError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"Release preparation failed. {error}\n")
