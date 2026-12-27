# Maintaining ScrapMac

The standalone target is the SwiftUI app in `installer/ui` and `installer/updater`. Its signed resources contain a private Python interpreter, a restricted set of project scripts, the Steam helper and the game-independent build inputs. Run commands here from the repository root. Use Python 3.13 on Apple silicon with the current Apple SDK for the maintainer tools.

## Stage dependencies

Set `TOOLS` to a private, absolute build directory outside the checkout. Install ARM64 LuaJIT and OpenSSL 3 development packages or supply their roots with the packaging flags. The developer build uses Xcode and the Metal toolchain.

```sh
python3.13 -B installer/stage_python.py "$TOOLS/python" --cache "$TOOLS/python-cache"
python3.13 -B installer/stage_steam.py "$TOOLS/steam/staged"
python3.13 -B installer/stage_sparkle.py "$TOOLS/sparkle"
```

Run the [Steam helper notice staging steps](SteamNotices.md). Use the exact pinned Recomp-Framework, DXMT and DirectX revisions in [stage_payload.py](stage_payload.py). A developer build with `./build-native.sh "/path/to/Scrap Mechanic"` sets up the framework under port/framework. Set `FW` to that directory. Apply the [graphics build instructions](Graphics.md) to stage DXMT under `$TOOLS/graphics`. Set `ZSTD` to the matching zstd source directory containing LICENSE. Do not use binaries with personal paths or build a release from modified dependencies. Verify upstream revisions, licenses and notices when updating any dependency.

## Verify and build

```sh
python3.13 -B -m unittest discover -s port/tests
SPARKLE_TOOLS="$TOOLS/sparkle" python3.13 -B -m unittest discover -s installer/tests
python3.13 -B installer/package.py "$TOOLS/release/ScrapMac.app" \
  --tools "$TOOLS" --fw "$FW" --zstd "$ZSTD" \
  --version 0.1.0 --build 1 --identity "$DEVELOPER_ID_APPLICATION"
```

The output path must be new. Omit the identity for local ad hoc tests. Distribution signing checks the original Steam helper hash, adds Apple’s signature and JIT entitlement to the separate .NET helper, then pins the exact signed digest in the packaged adapter. Inspect the app and its archives for unexpected files, personally identifying paths, generated translations and secrets before distribution. Use a separate test account for a clean installation and save-preserving rebuild.

## What to increment

| Change | Steps |
| --- | --- |
| UI, download or update changes | Increase the launcher version and numeric build. Leave the game recipe unchanged. |
| Native code, graphics libraries, build options or game patches | Also increase RECIPE in driver.py. Test a rebuild from an installed game and verify the save directory is unchanged. |
| Steam game update | Test a clean copy in a separate development checkout. Update ID, VERSION, the supported hash manifest, COMPILED_BUILD in update_check.py, version defaults in status.py, game bundle version in bundle_game.py and the release notes. Validate offsets, imports, renderer, input, Steam and saves. Never publish an untested manifest to work around a mismatch. |

The manifest is a sorted JSON object produced by `pin_install.fingerprint` on a known, clean copy of the supported game. It contains file names and SHA-256 hashes of the executable and DLLs. Never upload that game copy. An incompatible release should leave the previously validated install usable.

## Sign, notarize and release

Use the personal Apple Developer ID Application identity for the release and a local notarytool profile authorized for that team. Build a submission archive with `ditto -c -k --keepParent`, submit with `xcrun notarytool submit` using `--keychain-profile` and `--wait`, and check for Accepted. Staple and validate the ticket on the app before creating final release artifacts. Check the extracted bundle separately with codesign and Gatekeeper.

Follow [Sparkle release signing](Sparkle.md). Keep the private signing key outside the checkout and retain an encrypted backup. The repository contains only the public key. Use the previous release ZIP to generate a signed delta when practical. Preserve old release URLs and keep only the new assets in the new release. Create a draft for the exact tag and source commit. Attach the signed ZIP, appcast.xml and any signed deltas together. Publish it as the latest release after reviewing all files. Check the public appcast URL, signature and ZIP digest after publishing.

Forks should use their own bundle identifier, signing key and feed in package.py before distributing a build. Never use a fork’s unreviewed artifacts with the production signing key.
