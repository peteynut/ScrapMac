# Steam helper notices

The launcher invokes the unmodified [SteamRE DepotDownloader 3.4.0](https://github.com/SteamRE/DepotDownloader/releases/tag/DepotDownloader_3.4.0) as a separate program. Keep its GPL text and source archive from `stage_steam.py` together with the staged notices. Use the helper before any local signing steps.

The helper’s `-V` output identifies .NET 9.0.4. Its embedded .NET dependency manifest identifies the managed runtime assemblies. The [project file](https://github.com/SteamRE/DepotDownloader/blob/DepotDownloader_3.4.0/DepotDownloader/DepotDownloader.csproj) also lists CsWin32 as a build dependency. The script below matches those package versions against pinned NuGet archives, checks the managed assembly bytes in the helper and stages the notices. Source revisions come from package metadata. It includes the [SteamKit 3.2.0](https://github.com/SteamRE/SteamKit/releases/tag/3.2.0) source archive with its generated C# bindings. The separate schema development submodule is outside GitHub’s source ZIP.

Run these commands from the project root with `TOOLS` set to the local staging directory and `$TOOLS/steam/staged/DepotDownloader` already prepared. Copy the resulting `notices` directory next to the helper in the bundled application. This is a maintainer-side download step. The installed application does not fetch license data.

```sh
"$TOOLS/steam/staged/DepotDownloader" -V
sed -n '/^```python$/,/^```$/p' installer/SteamNotices.md | sed '1d;$d' | \
  python3 -B - "$TOOLS/steam/staged/DepotDownloader" "$TOOLS/steam/notices"
```

Use a new or empty output directory. When changing the helper, check its [build recipe](https://github.com/SteamRE/DepotDownloader/blob/DepotDownloader_3.4.0/.github/workflows/build.yml), dependencies and upstream notices again. The SHA-256 hashes identify the exact download inputs. Do not replace them automatically when a verification fails.

```python
from concurrent.futures import ThreadPoolExecutor
import hashlib
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile

helper, output = map(Path, sys.argv[1:])
binary = helper.read_bytes()
if hashlib.sha256(binary).hexdigest() != "e5588dff802b7395b22b308ee796dd57bacbbbb2decddb12fd94101cb4f40fa5":
    raise ValueError("Use the unmodified official DepotDownloader 3.4.0 macOS ARM64 executable")
out = output.resolve()
if out.exists() and any(out.iterdir()):
    raise ValueError("Choose a new or empty notice directory")
out.parent.mkdir(parents=True, exist_ok=True)
start = binary.index(b'"runtimeTarget":') - 4
metadata, _ = json.JSONDecoder().raw_decode(binary[start:start+180000].decode("utf-8", errors="ignore"))
runtime = metadata["targets"][metadata["runtimeTarget"]["name"]]

packages = {
    "runtimepack.Microsoft.NETCore.App.Runtime.osx-arm64/9.0.4":
        ("4e91884a7a929f244dc91ba08bbfb3c107d5a48c9bdba7709fc623fc90b9e853",
         {"LICENSE.TXT": "DotNet-MIT.txt", "THIRD-PARTY-NOTICES.TXT": "DotNet-ThirdParty.txt"}),
    "System.IO.Hashing/9.0.4":
        ("adb710cc49dc07756e51921cb04d6dab7d2cb9fe6bbd11381e413ed2547fb245",
         {"LICENSE.TXT": "System.IO.Hashing-MIT.txt", "THIRD-PARTY-NOTICES.TXT": "System.IO.Hashing-ThirdParty.txt"}),
    "SteamKit2/3.2.0":
        ("841ff7e9f3fd91ffb5988c7e85310b50c1def1992648ac4e2b8d59cce6816b71",
         {"license.txt": "SteamKit2-Notice.txt"}),
    "protobuf-net/3.2.52": ("a615deae806de4a6c762402992431ad264425640d8f9db4e3975cd63e8b9d049", {}),
    "protobuf-net.Core/3.2.52": ("ffd263dbab6e48a79825bf6e7707b0e62e4456f6a878dbbfbc108a4b45614904", {}),
    "QRCoder/1.6.0": ("d84bffe9decf1fa2b8755610407959f998209029c3b6b95a1b282ceb9983a36f", {}),
    "ZstdSharp.Port/0.8.5": ("f94405794eb899dd0b9527fd9cc5e27fa8479df6042a6f9647261dd15a3642f2", {}),
    "Microsoft.Windows.CsWin32/0.3.183":
        ("6e7d2b1d8a152d14ea899aa4929eaedcf30ab60d0d37103617efb57bffb7261c",
         {"NOTICE.txt": "CsWin32-Notice.txt"}),
}
expected = {k for k in runtime if "runtime" in runtime[k] and k != "DepotDownloader/3.4.0"}
if expected != set(packages) - {"Microsoft.Windows.CsWin32/0.3.183"}:
    raise ValueError("The embedded dependency list changed")

raw = "https://raw.githubusercontent.com/"
proto = raw + "protobuf-net/protobuf-net/f4db4afce39c3da09aac2c539df53452319c5983/"
files = {
    "SteamKit2-3.2.0-source.zip":
        ("https://codeload.github.com/SteamRE/SteamKit/zip/c31ce16a766c35a0a3a94a6802f13e9bbd2a1281",
         "f32b5e2b93bfc58be930542307caf39642a8fe9ea29f50205ffdfa5e23d3cf8e"),
    "QRCoder-MIT.txt":
        (raw + "codebude/QRCoder/bd980577640c47f8bb881cf24c8443415a579d36/LICENSE.txt",
         "044bd5eeee412a603a6e2b6201c7256da386788aaa4392be9870a5e899adea05"),
    "ZstdSharp-MIT.txt":
        (raw + "oleg-st/ZstdSharp/033a60cc132a437ff64467fd0a531b45638ce2f2/LICENSE",
         "9a6a7216e532c4ee4f78881d31fb641c27148eb01b2d0e8e3235ffe9a70a662c"),
    "Zstandard-1.5.6-BSD.txt":
        (raw + "facebook/zstd/v1.5.6/LICENSE",
         "7055266497633c9025b777c78eb7235af13922117480ed5c674677adc381c9d8"),
    "CsWin32-MIT.txt":
        (raw + "microsoft/CsWin32/73e6125f79f96951179dedcd614fd7f79238a855/LICENSE",
         "b5cb7ff7859e7d282d98fc43ab081b0dda5dc659dc3385cf65740c759a7e6a6c"),
    "protobuf-net-Notice.txt":
        (proto + "Licence.txt",
         "2054377b5c04fb70c67fe91ca12417e9d413e533169f1270ef69bd815f3053f3"),
    "Protocol-Buffers-BSD.txt":
        (proto + "src/protogen.site/wwwroot/protoc/LICENSE_protobuf",
         "af67c58de2e18677a0b8cb5fffbe2232aabb8eb2930e8cd684769cef3d74a262"),
    "protobuf-net-Apache-2.0.txt":
        ("https://www.apache.org/licenses/LICENSE-2.0.txt",
         "cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30"),
}

def fetch(url, digest):
    data = subprocess.check_output(["/usr/bin/curl", "-q", "--proto", "=https", "-fsSL",
                                    "--max-time", "180", url])
    if hashlib.sha256(data).hexdigest() != digest:
        raise ValueError("Unexpected SHA-256 for " + url)
    return data

def collect(name):
    if name in packages:
        ident, version = name.replace("runtimepack.", "").lower().split("/")
        url = f"https://api.nuget.org/v3-flatcontainer/{ident}/{version}/{ident}.{version}.nupkg"
        digest, members = packages[name]
        with zipfile.ZipFile(io.BytesIO(fetch(url, digest))) as package:
            by_name = {Path(p).name: p for p in package.namelist()}
            for asset in runtime[name].get("runtime", {}):
                entry = asset if asset in package.namelist() else by_name[Path(asset).name]
                if package.read(entry) not in binary:
                    raise ValueError("Runtime assembly did not match " + asset)
            for source, destination in members.items():
                (staged / destination).write_bytes(package.read(source))
    else:
        url, digest = files[name]
        data = fetch(url, digest)
        (staged / name).write_bytes(data)
        if name.endswith(".zip"):
            with zipfile.ZipFile(io.BytesIO(data)) as source:
                license_file = next(p for p in source.namelist() if p.count("/") == 1 and p.endswith("/LICENSE"))
                (staged / "SteamKit2-LGPL-2.1.txt").write_bytes(source.read(license_file))
    return f"{name}\n{url}\nSHA-256 {digest}\n"

with tempfile.TemporaryDirectory(dir=out.parent) as tmp:
    staged = Path(tmp) / "notices"
    staged.mkdir()
    with ThreadPoolExecutor(4) as pool:
        records = list(pool.map(collect, [*packages, *files]))
    intro = """Components used by SteamRE DepotDownloader 3.4.0 for Apple silicon

The unmodified executable, SteamRE license and its corresponding source ZIP accompany this folder.
The helper runs as a separate program. It includes .NET 9.0.4 and SteamKit2 3.2.0.
The SteamKit2 source archive includes the generated C# bindings. See its LICENSE and SteamKit2-Notice.txt.
Microsoft.Windows.CsWin32 is a build-time code generator. The remaining NuGet entries below
provide runtime assemblies. Their contents match the embedded managed libraries byte for byte.
ZstdSharp.Port 0.8.5 is based on Zstandard 1.5.6. The protobuf-net notices cover both assemblies.
The checksums below refer to the downloaded source files or package archives.

"""
    (staged / "Contents.txt").write_text(intro + "\n".join(records), encoding="utf-8")
    staged.replace(out)
print("Staged notices and checked", sum(len(runtime[k].get("runtime", {})) for k in packages), "assemblies")
```
