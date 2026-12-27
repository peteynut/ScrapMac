"""Prepare a local, ad-hoc signed game bundle for macOS app recognition."""
import hashlib
from pathlib import Path
import plistlib
import shutil
import subprocess
import sys

def bundle(folder):
    exe=folder/'boot'
    app=folder/'ScrapMac Game.app'
    contents=app/'Contents'
    mac=contents/'MacOS'
    mac.mkdir(parents=True,exist_ok=True)
    info=dict(CFBundleName='ScrapMac Game', CFBundleDisplayName='Scrap Mechanic',CFBundleExecutable='ScrapMacGame',
              CFBundleIdentifier='local.scrapmac.game', CFBundleShortVersionString='1.1.0',CFBundleVersion='917',
              CFBundlePackageType='APPL',NSHighResolutionCapable=True,LSMinimumSystemVersion='26.0',
              LSApplicationCategoryType='public.app-category.games',NSPrincipalClass='NSApplication',
              NSSupportsAutomaticGraphicsSwitching=True)
    (contents/'Info.plist').write_bytes(plistlib.dumps(info))
    shutil.copy2(exe,mac/'ScrapMacGame')
    subprocess.run(['/usr/bin/codesign','--force','--sign','-',str(app)],check=True)
    subprocess.run(['/usr/bin/codesign','--verify','--strict',str(app)],check=True)

if __name__=='__main__':
    bundle(Path(sys.argv[1]))
