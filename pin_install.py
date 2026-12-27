"""Keep each native build on the same locally supplied game revision."""
import ctypes
import errno
import shutil
import hashlib
import os
from pathlib import Path
import json
import tempfile

FOLDERS=("Release","Data","ChallengeData","Challenges","Survival","ParticleEditorData")
def fingerprint(game):
    release=game/'Release'
    paths=[release/'ScrapMechanic.exe']+sorted(release.glob('*.dll'))
    versions={}
    for p in paths:
        with p.open('rb') as f:
            digest=hashlib.sha256()
            for buf in iter(lambda:f.read(1024*1024),b''):
                digest.update(buf)
            versions[p.name]=digest.hexdigest()
    return versions

def snapshot(source,target):
    if target.exists():
        check(target)
        if fingerprint(source)!=fingerprint(target):
            raise ValueError('The existing revision differs. Use a fresh build directory.')
        return
    expected=fingerprint(source)
    libc=ctypes.CDLL(None,use_errno=True)
    clone=libc.clonefile
    clone.argtypes=[ctypes.c_char_p,ctypes.c_char_p,ctypes.c_int]
    clone.restype=ctypes.c_int
    target.parent.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(dir=target.parent) as tmp:
        ready=Path(tmp)/'staged'
        ready.mkdir()
        for name in (*FOLDERS,'Cache'):
            src=source/name
            if name=='Cache' and not src.exists():
                continue
            if not src.is_dir() or src.is_symlink():
                raise ValueError('Expected a regular folder at '+str(src))
            if clone(os.fsencode(src),os.fsencode(ready/name),0):
                error = ctypes.get_errno()
                if error not in (errno.EXDEV, errno.ENOTSUP, errno.ENOSYS):
                    raise OSError(error, 'Cannot make the private game copy. Check permissions and disk space.')
                shutil.copytree(src, ready / name, symlinks=True)
        if fingerprint(ready)!=expected or fingerprint(source)!=expected:
            raise ValueError('Game changed during snapshot. Wait for updates to complete.')
        (ready/'revision.json').write_text(json.dumps(expected,sort_keys=True,indent=2)+'\n')
        ready.rename(target)
def check(target):
    rev=target/'revision.json'
    if not rev.is_file() or fingerprint(target)!=json.loads(rev.read_text()):
        raise ValueError('Pinned game files changed. Rebuild using a fresh directory before launching.')
if __name__=='__main__':
    import sys
    snapshot(Path(sys.argv[1]),Path(sys.argv[2]))
    print('Checked local game snapshot.')
