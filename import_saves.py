#!/usr/bin/env python3
"""Import missing game data from a matching local profile without enabling cloud writes."""
import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import sqlite3
import tempfile
from launch import build_paths, SUPPORT, STEAM

CATEGORIES = ('Save','Blueprints','Worlds','Progress','Tiles','Challenges')
def digest(file):
    result=hashlib.sha1()
    with file.open('rb') as stream:
        for buf in iter(lambda:stream.read(1024*1024),b''):
            result.update(buf)
    return result.hexdigest()

def validate_database(path):
    for ext in ('-wal','-shm','-journal'):
        if path.with_name(path.name+ext).exists():
            raise ValueError('An original save has active database files. Quit the original game first.')
    with path.open('rb') as f:
        if f.read(16)!=b'SQLite format 3\x00':
            raise ValueError('Unexpected world database format.')
    db=sqlite3.connect(path.as_uri()+'?mode=ro&immutable=1',uri=True)
    try:
        if db.execute('PRAGMA quick_check').fetchall()!=[('ok',)]:
            raise ValueError('An original save did not pass the SQLite consistency check.')
    finally:
        db.close()

def copy_missing(source, dest, root, expected):
    if dest.exists() or dest.is_symlink():
        return 'present' if dest.is_file() and not dest.is_symlink() and digest(dest)==expected else 'conflict'
    if dest.resolve()!=dest.absolute() or root not in dest.parents:
        raise ValueError('Unexpected save folder mapping.')
    dest.parent.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(dir=dest.parent) as tmp:
        staged=Path(tmp)/'verified'
        shutil.copy2(source,staged)
        if digest(staged)!=expected or digest(source)!=expected:
            raise ValueError('An original file changed during the copy.')
        try:
            os.link(staged,dest)
        except FileExistsError:
            return 'conflict'
        if dest.samefile(source) or digest(dest)!=expected:
            raise ValueError('Save copy verification failed.')
    return 'copied'

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--apply',action='store_true',help='copy missing files after validating the save set')
    args=parser.parse_args()
    profile=build_paths()[1]
    relative=Path('AppData/Roaming/Axolot Games/Scrap Mechanic/User')
    users=profile/'saves/c/users/Player'/relative
    dirs=[p for p in users.glob('User_*') if p.is_dir() and p.resolve()==p.absolute()]
    if len(dirs)!=1:
        raise ValueError('Launch the game to create one local profile first.')
    target=dirs[0]
    originals = [p/relative/target.name for p in SUPPORT.glob(
        '*[Oo]belisk*/Prefixes/arm64-steam-387990-windows/drive_c/users/crossover')
        if (p/relative/target.name).is_dir()]
    if len(originals) != 1:
        raise ValueError('Expected a single matching local Obelisk profile.')
    original = originals[0]
    if not original.is_dir() or original.resolve()!=original.absolute():
        raise ValueError('No matching local Obelisk profile.')
    # Check the cached Cloud manifest for this exact profile and path.
    entries={}
    for f in (STEAM/'userdata').glob('*/387990/remotecache.vdf'):
        vdf=f.read_text()
        for name,block in re.findall(r'"([^"]+)"\s*\{([^{}]+)\}',vdf):
            prefix='Axolot Games/Scrap Mechanic/User/'+target.name+'/'
            sha=re.search(r'"sha"\s*"([0-9a-fA-F]{40})"',block)
            if name.startswith(prefix) and sha:
                entries[name[len(prefix):]]=sha[1].lower()
    pending=[]
    worlds=survival=matched=0
    for item in sorted(original.rglob('*')):
        rel=item.relative_to(original)
        if rel.parts[0] not in CATEGORIES and rel.as_posix()!='menublueprints.json':
            continue
        if not item.is_file() or item.resolve()!=item.absolute() or item.suffix.lower() not in ('.db','.json','.png','.dco'):
            continue
        value=digest(item)
        if item.suffix.lower()=='.db':
            validate_database(item)
            worlds+=1
            survival+=int(rel.parts[1]=='Survival')
            if entries.get(rel.as_posix())==value:
                matched+=1
        pending.append((item,target/rel,value))
    print(f'{worlds} valid worlds ({survival} Survival), {matched} match the local Steam Cloud index by path and checksum.')
    if not args.apply:
        print(f'Checked {len(pending)} files. Run with --apply to add missing files.')
        return
    if not worlds or worlds!=matched:
        raise ValueError('Save set differs from the cached Steam Cloud index. No files copied.')
    totals={'copied':0,'present':0,'conflict':0}
    for item,dest,value in pending:
        result=copy_missing(item,dest,target,value)
        totals[result]+=1
    print(totals)
    print('Existing files were left in place. No data was sent to Steam.')
if __name__=='__main__':
    try:main()
    except (ValueError,OSError,sqlite3.Error) as exc:
        raise SystemExit(str(exc))
