"""Launcher status from local build metadata and the last completed samples."""
import fcntl
import json
import re
import subprocess
from pathlib import Path
import cloud
import pin_install

def running(profile):
    try:
        with (profile/'native.lock').open('r') as f:
            fcntl.flock(f,fcntl.LOCK_EX|fcntl.LOCK_NB)
    except FileNotFoundError: return False
    except BlockingIOError: return True
    return False

def steam_open():
    return subprocess.run(['/usr/bin/pgrep','-x','steam_osx'],stdout=subprocess.DEVNULL,
                          stderr=subprocess.DEVNULL).returncode==0

def timing(profile):
    for suffix in ('','.prev','.prev2'):
        p=profile/f'Library/Logs/ScrapMechanic-recomp{suffix}.log'
        if not p.is_file(): continue
        with p.open('rb') as f:
            f.seek(max(p.stat().st_size-262144,0))
            data=f.read().decode('utf8','replace')
        # These are independent windows. Do not substitute one for the other
        # when the compositor has stopped providing presentation timestamps.
        latest = {}
        for key,fps,median,p95 in re.findall(
                r'\[(timing|submit)\]\s+([\d.]+) FPS \| median ([\d.]+) ms \| p95 ([\d.]+) ms',data):
            latest[key] = (fps,median,p95)
        rows = []
        for key, label in (("timing", "Display"), ("submit", "Game")):
            if key in latest:
                fps,median,p95 = latest[key]
                rows.append(f"{label} {fps} fps · {median} ms median · {p95} ms p95")
        if rows:
            return "\n".join(rows)
    return 'No frame samples yet'

def status(build_paths,steam):
    data=dict(ready=False,running=False,steam=steam_open(),update=False,updateText='Steam build unknown',
              error='',version='1.1.0.917',build='27478613',worlds=0,cloudReady=False,
              cloudText='Check Steam Cloud status',timing='No frame samples yet')
    try:
        from update_check import check_updates
        data['update'],data['updateText']=check_updates()
    except (ImportError,OSError,ValueError): pass
    try:
        binary,profile,game=build_paths()
        data['running']=running(profile)
        data['timing']=timing(profile)
        pin_install.check(game)
        data['ready']=True
        try:
            user=cloud.native_user(profile)
            data['worlds']=len(list((user/'Save').rglob('*.db')))
            root,entries=cloud.lookup(profile,steam)
            cloud.verify(root,entries)
            data['cloudReady']=True
            data['cloudText']=f'{len(entries)} worlds · backup before play'
        except (ValueError,OSError): pass
    except (ValueError,OSError) as e:
        data['error']=str(e)
    return data
