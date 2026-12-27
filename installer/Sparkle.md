# Signed launcher updates

These tools run on a Mac with Apple’s developer tools and access to Launch Services. They prepare local GitHub Release assets. They never upload files or update the player’s game. Keep the app’s bundle name, bundle ID, update public key and feed URL stable across releases.

## Initial setup

In the project root, set `TOOLS` to an absolute path outside the project. Use a new directory for the staged framework. The download is pinned to [Sparkle 2.11.1](https://github.com/sparkle-project/Sparkle/releases/tag/2.11.1) and checked against its SHA-256 digest and macOS signature.

```sh
python3 -B installer/stage_sparkle.py "$TOOLS/sparkle"
SPARKLE_TOOLS="$TOOLS/sparkle" python3 -B installer/tests/test_sparkle.py
```

You can stage offline with `--archive /path/to/Sparkle-2.11.1.tar.xz`. The test uses two small synthetic applications and a disposable signing key. It verifies the feed, ZIP and delta signatures, applies the patch and checks the resulting app’s code signature.

For a new signing identity, set `PRIVATE_DIR` to an absolute, private directory outside version control and backup sync folders. Generate a key **once**. If an update key is already in use, keep it.

```sh
python3 -B installer/sparkle_key.py "$PRIVATE_DIR"
```

Only the public key is printed. The script creates `$PRIVATE_DIR/sparkle.key` with mode 0600 and refuses to replace an existing file. It uses the modern Sparkle key format, a base64-encoded 32-byte Ed25519 seed. Keep an encrypted backup of the private file separate from the build and the source tree. No Keychain entry is read or created.

The launcher needs the public key in `SUPublicEDKey` and a feed at `https://github.com/OWNER/REPOSITORY/releases/latest/download/appcast.xml` in `SUFeedURL`. Enable `SUVerifyUpdateBeforeExtraction`, `SURequireSignedFeed` and `SURequireFeedBundleIdentifier`. The release script checks each setting. These keys are described in [Sparkle’s security settings](https://sparkle-project.org/documentation/customization/).

## Prepare a release

Use an incremented positive integer string for `CFBundleVersion` and a display version in `CFBundleShortVersionString`. Build and sign the launcher first. Sparkle signing is separate from Apple Developer ID signing and notarization. Complete any stapling before packaging. Use a new release folder and the exact planned GitHub release tag.

```sh
python3 -B installer/publish.py "$APP" "$TOOLS/releases/v1.1.0" \
  --sparkle "$TOOLS/sparkle" --tag v1.1.0 \
  --key-file "$PRIVATE_DIR/sparkle.key" \
  --previous "$TOOLS/releases/v1.0.0/ScrapMac-v1.0.0.zip" \
  --notes "$TOOLS/notes.txt"
```

For the initial release omit `--previous`. Plain text notes are optional and embedded. Repeat `--previous` for each trusted prior ZIP that should receive a small direct update. The tool refuses a duplicate build number or mismatched signing identity. If Sparkle rejects a delta, resolve the issue or omit that prior release to offer the full ZIP for it. The complete ZIP is always included for new installs, older unlisted versions and failed patches. See [how Sparkle selects a delta](https://sparkle-project.org/documentation/delta-updates/).

The script assembles an archive with `ditto`, signs the feed and enclosures, verifies their signatures and stages only the current ZIP, `appcast.xml` and requested deltas. No prior release archives or extracted copies are staged. The signing secret reaches Sparkle through stdin. For an isolated CI job, the script can also read a secret supplied through stdin or the `SPARKLE_PRIVATE_KEY` environment variable.

Keep asset names and bytes unchanged after signing. The feed uses the specific release tag in each download URL. The app only discovers a published release when GitHub’s latest stable release points to it and the assets are publicly readable. Keep prior release ZIPs available for future delta generation.
