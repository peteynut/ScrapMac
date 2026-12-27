#!/usr/bin/env python3
"""Compare frame samples in a chosen region of a ScrapMac runtime log."""
from argparse import ArgumentParser
from pathlib import Path
import re
from statistics import median
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from launch import build_paths

MARK = re.compile(r"\[resources\] presentation (\d+) ")
SAMPLE = re.compile(r"\[(submit|timing)\] ([\d.]+) FPS \| median ([\d.]+) ms \| p95 ([\d.]+) ms \| p99 ([\d.]+) ms(?: \| dropped (\d+))?")


def samples(lines, low, high):
    result = {"submit":[], "timing":[]}
    frame = 0
    for line in lines:
        mark = MARK.match(line)
        if mark:
            frame = int(mark[1])
            continue
        if frame < low or (high is not None and frame>high):
            continue
        m = SAMPLE.match(line)
        if m:
            result[m[1]].append(tuple(float(v) for v in m.groups()[1:5])+(int(m[6] or 0),))
    return result


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('--previous',type=int,choices=range(5),default=0,
                        help="0 for latest, 1 for preceding session, etc.")
    parser.add_argument('--start',type=int,default=0,help="first 300-frame log marker to include")
    parser.add_argument('--end',type=int,help="last marker to include")
    args = parser.parse_args()
    if args.start < 0 or (args.end is not None and args.end < args.start):
        parser.error("Invalid marker range")
    suffix = ("",".prev",".prev2",".prev3",".prev4")[args.previous]
    log = build_paths()[1]/'Library/Logs'/f'ScrapMechanic-recomp{suffix}.log'
    with log.open(errors="replace") as stream:
        windows = samples(stream, args.start, args.end)
    if not any(windows.values()):
        parser.error("No complete timing samples in this range")
    print("Medians of 480-interval samples. Includes menus and loading unless excluded.")
    for key, label in (("submit","Game"),("timing","Display")):
        rows=windows[key]
        if not rows:
            continue
        fps, typical, p95, p99, _ = (median(col) for col in zip(*rows))
        print(f"{label} · {len(rows)} samples · {fps:.1f} FPS · median {typical:.2f} ms · p95 {p95:.2f} ms · p99 {p99:.2f} ms")
        if key=="timing":
            print(f"Metal reported {sum(row[4] for row in rows)} skipped drawables")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError) as error:
        sys.exit(str(error))
