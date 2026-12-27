# ScrapMac

ScrapMac is an experimental Apple silicon launcher for the Steam edition of **Scrap Mechanic**. It builds an ARM64 game executable on your Mac from your own Windows game files. The launcher includes the translation tools, a Win64 compatibility runtime and DXMT graphics libraries. You need to own Scrap Mechanic on Steam. The game and its assets are never included in a launcher release.

[Download ScrapMac from GitHub Releases](https://github.com/peteynut/ScrapMac/releases/latest)

![ScrapMac setup showing the Steam download and existing folder options](installer/FirstLaunch.png)

## First launch

Use an Apple silicon Mac running macOS 26 or later. Allow about 28 GB free for a Steam download. Reusing a game on the same APFS volume usually needs about 6 GB of temporary space. The supported game version is **1.1.0.917**, Steam build **27478613**.

1. Install [Steam for Mac](https://store.steampowered.com/about/) and sign in with the account that owns the game.
2. Unzip the launcher, move **ScrapMac.app** into Applications and open it. If prompted, use the button in ScrapMac to request Apple’s Command Line Tools. Approve Apple’s installer, then return to ScrapMac and check again. No Terminal, Homebrew, Python setup or full Xcode installation is needed to play.
3. Choose **Download from Steam** and approve the QR code in Steam Mobile. The download uses [SteamRE DepotDownloader](https://github.com/SteamRE/DepotDownloader), a separate third-party client. The launcher does not ask for your password. You can also choose an existing Windows game folder containing Release and Data, including an Obelisk installation.
4. Leave ScrapMac open while it checks the game files and builds the Mac executable. Click **Play** when it finishes. Start in local mode. Choose borderless at your display’s native resolution and quit through the game menu.

A newer Steam release may be incompatible. If setup reports a version mismatch, wait for a compatible ScrapMac release or select a previously installed copy of the supported version.

## Updates and storage

ScrapMac checks the [signed release feed](https://github.com/peteynut/ScrapMac/releases/latest/download/appcast.xml) daily while open. Use **ScrapMac → Check for Launcher Updates** for a manual check. Sparkle can use smaller signed patches when the release includes one for your installed version. Automatic updates wait for the launcher to be idle.

* Launcher-only changes reuse the existing game build.
* A new native build recipe can trigger one automatic rebuild from compatible local files. The launcher checks free space and leaves your current game playable if the build fails.
* Steam’s cached version is advisory and may lag behind. A new game version needs a compatible release and matching game files. When a download is needed, approve it in Steam Mobile. The downloader validates existing files and requests missing or changed chunks.
* The launcher stages a private copy using APFS copy-on-write where possible, verifies the replacement and switches installations atomically. Temporary build products and the old copy are cleaned up after success.

The app stores the installed game, build log and isolated session in `~/Library/Application Support/ScrapMac/`. Keep the **session** directory safe. The launcher has its own save directory and never imports a development profile automatically.

## Saves and compatibility

Steam Cloud is opt-in. It needs a local Steam Cloud index and a matching, complete set of worlds. The launcher verifies the files and makes a dated backup under `session/cloud-backups` before opening them. Steam manages the actual sync. Backups are retained and can grow over time. Wait for Steam to finish syncing before switching devices. Local test worlds stay separate.

Native resolution, four reported processors and no software frame cap are the defaults. The launcher also offers 60, 90, 120 and 144 FPS limits. See the [frame timing tests](timing/Survival.md). The stable game path has been tested in Survival on an M5 Max. Multiplayer, Workshop content, cross-device save sync and a complete fresh download through Steam Mobile still need further testing.

## Development

See the [maintainer guide](installer/README.md) for staging, packaging, signing and releasing the app. For a development build using your own Steam files, see `./build-native.sh --help`. Keep the original game, generated code, compiled game binaries, Steam profiles, saves, crash reports and signing keys out of Git and release assets.

ScrapMac is an independent project. It uses [Recomp-Framework](https://github.com/NightSightProductions/Recomp-Framework), [DXMT](https://github.com/3Shain/dxmt), [Sparkle](https://sparkle-project.org/) and other third-party software. The app contains the relevant licenses, notices and source archives. Scrap Mechanic belongs to its respective owners.
