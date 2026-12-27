"""Build the standalone app on Apple silicon. Never stage a player's installation."""
import argparse
import base64
from concurrent.futures import ThreadPoolExecutor
import hashlib
import os
from pathlib import Path
import plistlib
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile

import stage_payload
import steam_download

ROOT = Path(__file__).resolve().parents[1]
INSTALLER = ROOT / 'installer'
FEED = 'https://github.com/peteynut/ScrapMac/releases/latest/download/appcast.xml'
DEFAULT_VERSION = '0.1.0'
DEFAULT_BUILD = 1


def run(*command, **kwargs):
    subprocess.run(command, check=True, **kwargs)


def info(version, build):
    public = (INSTALLER/'update-public-key.txt').read_text().strip()
    if len(base64.b64decode(public, validate=True)) != 32 or build < 1 or not re.fullmatch(r'\d+\.\d+\.\d+', version):
        raise ValueError('Invalid public key, version or build number')
    return dict(CFBundleName='ScrapMac', CFBundleDisplayName='ScrapMac', CFBundleExecutable='ScrapMac',
                CFBundleIdentifier='com.github.peteynut.ScrapMac', CFBundleShortVersionString=version,
                CFBundleVersion=str(build), CFBundleIconFile='ScrapMac.icns', CFBundlePackageType='APPL',
                LSMinimumSystemVersion='26.0', NSHighResolutionCapable=True, NSPrincipalClass='NSApplication',
                LSApplicationCategoryType='public.app-category.games',
                NSDocumentsFolderUsageDescription='Read the game folder you selected to install Scrap Mechanic.',
                SUFeedURL=FEED, SUPublicEDKey=public, SURequireSignedFeed=True, SURequireFeedBundleIdentifier=True,
                SUVerifyUpdateBeforeExtraction=True, SUSignedFeedFailureExpirationInterval=0,
                SUAllowsKeyRotationBeforeExtraction=False, SUAllowsPackageUpdates=False,
                SUEnableAutomaticChecks=True, SUAutomaticallyUpdate=True, SUScheduledCheckInterval=86400,
                SUSendProfileInfo=False)


def sources(resources, fw):
    # Include DXMT's corresponding source, direct dependencies, bridge patches and build instructions.
    target = resources/'GraphicsSource.tar.gz'
    src = fw/'third_party/dxmt'
    for sub in (src, src/'include/native/directx'):
        untracked = subprocess.check_output(['git', '-C', sub, 'ls-files', '-o', '--exclude-standard'], text=True)
        if set(untracked.splitlines()) - {'src/util/wsi_host.hpp'}:
            raise ValueError('Use a clean DXMT source tree with only the framework patches')
    def clean(member):
        if any(p in ('.git', '__pycache__', '.DS_Store') for p in Path(member.name).parts):
            return None
        if not member.isdir() and not member.isfile():
            raise ValueError('Unexpected graphics source entry ' + member.name)
        member.uid = member.gid = member.mtime = 0
        member.uname = member.gname = ''
        member.pax_headers = {}
        return member
    with tarfile.open(target, 'w:gz', compresslevel=6) as archive:
        for item, name in [(src, 'dxmt'), (fw/'dxmt', 'framework/dxmt'), (fw/'LICENSE','framework/LICENSE'),
                           (ROOT/'timing/build.py','timing/build.py'), (ROOT/'timing/Timing.h','timing/Timing.h'),
                           (INSTALLER/'Graphics.md', 'README.md')]:
            archive.add(item, arcname=name, filter=clean)


def payload(resources, tools, fw, zstd, luajit, openssl):
    stage_payload.stage(resources/'recipe', fw, tools/'graphics', luajit, openssl, zstd)
    sources(resources, fw)
    for folder, name in [('python', 'python'), ('steam/staged', 'steam'), ('steam/notices', 'steam/notices')]:
        shutil.copytree(tools/folder, resources/name, symlinks=True,
                        ignore=shutil.ignore_patterns('__pycache__','*.pyc','.DS_Store'))
    if not (resources/'steam/notices/SteamKit2-3.2.0-source.zip').is_file():
        raise ValueError('Stage the Steam helper notices before packaging')
    shutil.copyfile(tools/'sparkle/LICENSE', resources/'Sparkle-LICENSE.txt')
    (resources/'project/installer').mkdir(parents=True)
    for filename in ('bundle_game.py','cloud.py','launch.py','pin_install.py','status.py','update_check.py',
                     'installer/driver.py','installer/compiler.py','installer/steam_download.py'):
        shutil.copyfile(ROOT/filename, resources/'project'/filename)
    revision = re.search(r"^ID = '(\d+)'$", (INSTALLER/'driver.py').read_text(), re.M)[1]
    name = 'supported-' + revision + '.json'
    shutil.copyfile(INSTALLER/name, resources/'project/installer'/name)
    steam_download._check_helper(resources/'steam/DepotDownloader')
    for item in resources.rglob('*'):
        if item.is_symlink() or item.suffix.lower() in {
                '.exe','.dll','.key','.pem','.p8','.p12','.db','.sbc','.log','.sqlite','.vdf','.dmp'}:
            raise ValueError('Unexpected file in launcher payload ' + item.name)


def build_ui(contents, temp, sparkle):
    env = dict(os.environ, CLANG_MODULE_CACHE_PATH=str(temp/'modules'))
    swift = ['/usr/bin/xcrun','swiftc','-swift-version','6','-parse-as-library',
             '-target','arm64-apple-macosx26.0','-O', ROOT/'launcher/Mark.swift']
    run(*swift, ROOT/'launcher/Icon.swift','-o',temp/'icon',env=env)
    run(temp/'icon', contents/'Resources/ScrapMac.icns')
    run(*swift, '-D','SCRAPMAC_UPDATER', '-F',sparkle, '-framework','Sparkle',
        '-Xlinker','-rpath','-Xlinker','@executable_path/../Frameworks',
        *sorted((INSTALLER/'ui').glob('*.swift')), INSTALLER/'updater/Updates.swift',
        '-o',contents/'MacOS/ScrapMac',env=env)


def sign_sparkle(framework, seal):
    # The upstream bundle contains ad hoc helper signatures. Apple scans each
    # executable, so sign inside out before sealing the framework and app.
    version = framework/'Versions/B'
    for item in ('Autoupdate', 'Updater.app', 'XPCServices/Installer.xpc', 'XPCServices/Downloader.xpc'):
        seal(version/item)
    seal(framework)


def sign(app, temp, identity):
    resources = app/'Contents/Resources'
    framework = app/'Contents/Frameworks/Sparkle.framework'
    def seal(item, *extra):
        options = ['--timestamp','--options','runtime'] if identity != '-' else ['--timestamp=none']
        run('/usr/bin/codesign','--force','--sign',identity,*options,*extra,item)
    if identity != '-':
        # Only the .NET process uses JIT. The launcher and Python stay fully hardened.
        entitlements = temp/'dotnet.plist'
        entitlements.write_bytes(plistlib.dumps({'com.apple.security.cs.allow-jit':True}))
        helper = resources/'steam/DepotDownloader'
        seal(helper, '--entitlements', entitlements)
        # Timestamping changes the executable digest. Bind the runtime verifier
        # to the exact signed bytes, after checking upstream hashes at staging.
        adapter = resources/'project/installer/steam_download.py'
        original = adapter.read_text()
        if original.count(steam_download.HELPER_SHA256) != 1:
            raise ValueError('Unexpected Steam adapter')
        digest = hashlib.sha256(helper.read_bytes()).hexdigest()
        adapter.write_text(original.replace(steam_download.HELPER_SHA256, digest))
        libs = [p for p in resources.rglob('*') if p.suffix in {'.so','.dylib'}]
        with ThreadPoolExecutor(max_workers=4) as pool:
            list(pool.map(seal, libs))
        seal(resources/'python/bin/python3')
        sign_sparkle(framework, seal)
    seal(app)
    run('/usr/bin/codesign','--verify','--deep','--strict',app)
    run(resources/'python/bin/python3','-B','-I','-c',
        'import sys, tempfile, pathlib, lief, capstone; sys.path.insert(0,sys.argv[1]); '
        'import driver, steam_download; steam_download._check_helper(driver.DOWNLOADER); '
        'home=tempfile.TemporaryDirectory(); '
        'steam_download._private_environment(driver.DOWNLOADER, pathlib.Path(home.name).resolve()); '
        'home.cleanup()',resources/'project/installer')


def package(output, tools, fw, zstd, luajit, openssl, identity, version, build):
    if output.name != 'ScrapMac.app' or output.is_symlink() or output.exists():
        raise ValueError('Choose a new path ending in ScrapMac.app')
    output = output.absolute()
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent, prefix='.scrapmac-stage-') as folder:
        temp = Path(folder)
        app = temp/output.name
        contents = app/'Contents'
        resources = contents/'Resources'
        for d in [resources, contents/'Frameworks', contents/'MacOS']:
            d.mkdir(parents=True)
        (contents/'Info.plist').write_bytes(plistlib.dumps(info(version,build)))
        run('/usr/bin/ditto', tools/'sparkle/Sparkle.framework', contents/'Frameworks/Sparkle.framework')
        payload(resources, tools, fw, zstd, luajit, openssl)
        build_ui(contents, temp, tools/'sparkle')
        sign(app, temp, identity)
        app.rename(output)
    print(output)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path)
    for name in ('tools','fw','zstd'):
        parser.add_argument('--'+name, type=Path, required=True)
    parser.add_argument('--luajit', type=Path, default=Path('/opt/homebrew/opt/luajit'))
    parser.add_argument('--openssl', type=Path, default=Path('/opt/homebrew/opt/openssl@3'))
    parser.add_argument('--identity', default='-', help='Developer ID Application identity for distribution')
    parser.add_argument('--version', default=DEFAULT_VERSION)
    parser.add_argument('--build', default=DEFAULT_BUILD, type=int)
    package(**vars(parser.parse_args()))
