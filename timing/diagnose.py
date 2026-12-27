#!/usr/bin/env python3
"""Correlate game-thread, shader and presentation timestamps from --diagnose."""
import argparse
from bisect import bisect_left
from collections import Counter, defaultdict
from pathlib import Path
from statistics import median, mean
import sys

PHASES = ('input','update','render','draw','finish','join','post','present','other')
FIELDS = PHASES + ('wait','thread','cursor')

REQUIRED = {'[cpu]': ('n', 'gate_count', 'gate_fps', 'cursor_sets') + tuple(k+'_us' for k in FIELDS),
            '[frame]': ('submit_us','gpu_start_us','gpu_end_us'), '[shader]': ('kind',)}


def parse(lines):
    groups = {'cpu': [], 'frame': [], 'shader': []}
    for line in lines:
        if not line.startswith(('[cpu] ', '[frame] ', '[shader] ')) or not line.endswith('\n'):
            continue
        tag, *fields = line.split()
        try:
            data = {k: (v if k == 'kind' else float(v) if k == 'gate_fps' else int(v))
                    for k,v in (field.split('=',1) for field in fields)}
            if data['end_us'] < data['start_us'] or data['duration_us'] < 0:
                continue
            if all(k in data for k in REQUIRED[tag]):
                groups[tag[1:-1]].append(data)
        except (KeyError, ValueError):
            continue
    for rows in groups.values():
        rows.sort(key=lambda r:r['end_us'])
    return groups


def rank(values, percent):
    return sorted(values)[(len(values)*percent+99)//100-1]


def summary(rows):
    if not rows:
        return 'no samples'
    us = [r['duration_us'] for r in rows]
    return (f'{len(us)} intervals, {1e6/mean(us):.1f} FPS, median {median(us)/1000:.2f} ms, '
            f'p95 {rank(us,95)/1000:.2f} ms, p99 {rank(us,99)/1000:.2f} ms, '
            f'{sum(t>18000 for t in us)} over 18 ms')


def shader_index(shaders):
    # Prefix maximum handles overlapping calls on different threads.
    starts, ends = [], []
    for event in sorted(shaders, key=lambda s:s['start_us']):
        starts.append(event['start_us'])
        ends.append(max(ends[-1] if ends else 0, event['end_us']))
    def overlaps(row, lookback=0):
        i = bisect_left(starts, row['end_us'])
        return i > 0 and ends[i-1] > row['start_us'] - lookback
    return overlaps


def select(groups, first=0, last=None):
    cpu = [r for r in groups['cpu'] if first<=r['n'] and (last is None or r['n']<=last)]
    if not cpu:
        raise ValueError('No foreground game intervals here. Use launch.py --diagnose and check the frame range.')
    a, b = cpu[0]['start_us'], cpu[-1]['end_us']
    frames = [f for f in groups['frame'] if a<=f['start_us'] and f['end_us']<=b]
    calls = [s for s in groups['shader'] if a<s['end_us'] and s['start_us']<b]
    return cpu, frames, calls


def pairs(frames):
    for p,f in zip(frames,frames[1:]):
        if p['end_us']!=f['start_us'] or not (p['gpu_end_us'] and f['gpu_end_us']>=f['gpu_start_us']>0):
            continue
        yield dict(f, bridge=f['submit_us']-p['submit_us'],
                   gpu_gap=f['gpu_end_us']-p['gpu_end_us'],
                   gpu=f['gpu_end_us']-f['gpu_start_us'],
                   after=f['end_us']-f['gpu_end_us'])


def slow_calls(events, frames):
    """Associate overlapping slow calls with the first later encoding, not a causal claim."""
    ordered = sorted(frames, key=lambda f:f['submit_us'])
    submitted = [f['submit_us'] for f in ordered]
    for event in events:
        if event['duration_us'] < 8000:
            continue
        pos = bisect_left(submitted,event['end_us'])
        if pos < len(ordered):
            yield event, ordered[pos]


def report(groups, first=0, last=None):
    cpu, frames, shaders = select(groups, first, last)
    print(f"Foreground game intervals {cpu[0]['n']}–{cpu[-1]['n']}")
    print('Game    ',summary(cpu))
    print('Display ',summary(frames))
    kinds = defaultdict(list)
    for s in shaders:
        kinds[s['kind']].append(s['duration_us'])
    print('Shader and pipeline calls', ', '.join(f'{k} {len(v)} (max {max(v)/1000:.3f} ms)' for k,v in sorted(kinds.items())) or 'none')
    for s,f in sorted(slow_calls(shaders,frames),key=lambda p:-p[0]['duration_us'])[:6]:
        print(f"  {s['kind']} at {(s['start_us']-cpu[0]['start_us'])/1e6:.3f} s took {s['duration_us']/1000:.3f} ms · "
              f"next Metal present encoded {(f['submit_us']-s['end_us'])/1000:.3f} ms later · "
              f"display interval {f['duration_us']/1000:.3f} ms")
    overlap = shader_index(groups['shader'])
    long_cpu = [r for r in cpu if r['duration_us']>18000]
    normal = [r for r in cpu if r['duration_us']<=18000]
    peak = [f for f in frames if 26000<=f['duration_us']<27000]
    for name, subset in [('Game >18 ms', long_cpu),('Display >18 ms',[r for r in frames if r['duration_us']>18000]),('Display 26–27 ms',peak)]:
        print(f'{name} · {len(subset)} intervals, {sum(overlap(r) for r in subset)} overlap a call, '
              f'{sum(overlap(r,33000) for r in subset)} including 33 ms lookback')
    print('Game deadline checks', dict(Counter(r['gate_fps'] for r in cpu)), 'frames with retries',
          sum(r['gate_count']>0 for r in cpu))
    for name,rows in [('Game ≤18 ms',normal),('Game >18 ms',long_cpu)]:
        if rows:
            print(name,'· mean ms', ' '.join(f"{k}={mean(r[k+'_us'] for r in rows)/1000:.2f}" for k in FIELDS),
                  'cursor sets',sum(r['cursor_sets'] for r in rows))
    print('Cursor resets over 5 ms on long game frames',sum(r['cursor_us']>5000 for r in long_cpu),
          '· max across all frames',f"{max(r['cursor_us'] for r in cpu)/1000:.2f} ms")
    exact = [r for r in frames if 26545<=r['duration_us']<26555]
    print(f"Display 26.55 ms · {len(exact)} intervals, "
          f"{sum(overlap(r,33000) for r in exact)} close to a shader or pipeline call, "
          f"{sum(0<r['gpu_end_us']<=r['end_us']-5000 for r in exact)} with GPU end ≥5 ms before display")
    delays = [r['end_us']-r['gpu_end_us'] for r in exact if 0<r['gpu_start_us']<=r['gpu_end_us']]
    following = [nxt for r,nxt in zip(frames,frames[1:]) if 26545<=r['duration_us']<26555
                 and nxt['start_us']==r['end_us'] and 0<nxt['gpu_end_us']<=r['end_us']]
    if delays:
        print(f"  Median GPU end to display {median(delays)/1000:.3f} ms · "
              f"{len(following)} with the next drawable's GPU work also finished")
    completed = list(pairs(frames))
    for name,rows in [('Display ≤18 ms',[r for r in completed if r['duration_us']<=18000]),
                      ('Display >18 ms',[r for r in completed if r['duration_us']>18000]),
                      ('Display 26–27 ms',[r for r in completed if 26000<=r['duration_us']<27000])]:
        if rows:
            print(name, f"· {len(rows)} pairs · median ms",
                  ' '.join(f"{k}={median(r[k] for r in rows)/1000:.2f}" for k in ('bridge','gpu_gap','gpu','after')))


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--start', type=int, default=0, help='first game Present number to include')
    parser.add_argument('--end',type=int, help='last game Present number to include')
    parser.add_argument('--previous',type=int,choices=range(5),default=0)
    parser.add_argument('--log',type=Path)
    args=parser.parse_args()
    if args.log is None:
        sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
        from launch import build_paths
        suffix = ("",".prev",".prev2",".prev3",".prev4")[args.previous]
        args.log = build_paths()[1]/'Library/Logs'/f'ScrapMechanic-recomp{suffix}.log'
    with args.log.open(errors='replace') as stream:
        report(parse(stream),args.start,args.end)


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError) as error:
        sys.exit(str(error))
