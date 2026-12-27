"""Keep local tests separate from Steam's monitored Save folder."""
from pathlib import Path
from datetime import datetime
import hashlib
import os
import json
import re
import shutil
import sqlite3
import tempfile

USER_BASE=Path('AppData/Roaming/Axolot Games/Scrap Mechanic/User')
REL=Path('c/users/Player')/USER_BASE

def checksum(f):
    h=hashlib.sha1()
    with f.open('rb') as r:
        for block in iter(lambda:r.read(1024*1024),b''):
            h.update(block)
    return h.hexdigest()

def native_user(profile):
    local=profile/'saves'/REL
    users=[p for p in local.glob('User_*') if p.is_dir() and p.absolute()==p.resolve() and re.fullmatch('User_[0-9]+',p.name)]
    if len(users)!=1: raise ValueError('Start in local mode to initialize your profile.')
    return users[0]

def lookup(profile,steam):
    user=native_user(profile)
    steamuser=steam/'steamapps/compatdata/387990/pfx/drive_c/users/steamuser'
    src=steamuser/USER_BASE/user.name/'Save'
    if not src.is_dir() or src.absolute()!=src.resolve():
        raise ValueError('Steam Auto-Cloud folder unavailable')
    marker=f'Axolot Games/Scrap Mechanic/User/{user.name}/Save/'
    indices=list((steam/'userdata').glob('*/387990/remotecache.vdf'))
    candidates=[]
    for index in indices:
        records={}
        for key,data in re.findall(r'"([^"]+)"\s*\{([^{}]+)\}',index.read_text()):
            if key.startswith(marker) and key.lower().endswith('.db'):
                sha=re.search(r'"sha"\s*"([0-9a-fA-F]{40})"',data)
                if sha: records[key[len(marker):]]=sha[1].lower()
        if records: candidates.append(records)
    if len(candidates)!=1: raise ValueError('Check Steam Cloud for this account')
    return src,candidates[0]

def verify(src,expected):
    files=list(src.rglob('*'))
    if any(f.is_symlink() for f in files): raise ValueError('Unexpected link in the Cloud save folder.')
    if any(f.name.endswith(('-journal','-wal','-shm')) for f in files):
        raise ValueError('Quit the original game before using Cloud saves.')
    actual={f.relative_to(src).as_posix():checksum(f) for f in files if f.is_file() and f.suffix.lower()=='.db'}
    if not expected or actual!=expected:
        raise ValueError('Steam Cloud files differ from the local index. Resolve sync in Steam or play locally.')
    return actual

def prepare_cloud(profile,steam):
    src,expected=lookup(profile,steam)
    user=native_user(profile)
    verify(src,expected)
    # Store a backup outside Steam. Never replace original saves during setup.
    backups=profile/'cloud-backups'
    if backups.is_symlink(): raise ValueError('Unexpected backup mapping')
    backups.mkdir(exist_ok=True)
    stamp=datetime.now().strftime('%Y-%m-%d_%H-%M-%S_%f')
    with tempfile.TemporaryDirectory(dir=backups) as tmp:
        backup=Path(tmp)/'Save'
        shutil.copytree(src,backup,symlinks=True)
        verify(backup,expected)
        for db in backup.rglob('*.db'):
            conn=sqlite3.connect(db.as_uri()+'?mode=ro&immutable=1',uri=True)
            try:
                if conn.execute('PRAGMA quick_check').fetchall()!=[('ok',)]:
                    raise ValueError('A Cloud world failed SQLite validation. Launch stopped.')
            finally:conn.close()
        verify(src,expected)
        backup.rename(backups/stamp)
    root=profile/'cloud-profile'
    destination=root/REL/user.name
    if destination.resolve()!=destination.absolute(): raise ValueError('Unexpected profile mapping')
    destination.mkdir(exist_ok=True,parents=True)
    # Only the Save subtree is shared. Settings, appearance and UGC remain private.
    for item in user.iterdir():
        out=destination/item.name
        if item.name=='Save' or out.exists() or out.is_symlink(): continue
        if item.is_symlink(): raise ValueError('Unexpected link in local profile')
        if item.is_dir(): shutil.copytree(item,out,symlinks=True)
        elif item.is_file(): shutil.copy2(item,out)
    link=destination/'Save'
    if not link.exists() and not link.is_symlink(): link.symlink_to(src,target_is_directory=True)
    if not link.is_symlink() or link.resolve()!=src: raise ValueError('Unexpected Steam save mapping')
    print('Verified backup for',len(expected),'worlds in',backups/stamp,flush=True)
    return root
