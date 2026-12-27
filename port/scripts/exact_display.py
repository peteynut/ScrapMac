#!/usr/bin/env python3
"""Prepare an isolated runtime display source preserving the requested aspect ratio."""

from argparse import ArgumentParser
from pathlib import Path

# A true 3440x1440 monitor is 43:18. The framework normally rounds it to
# 31:13, so the emulated desktop no longer appears in DXGI's mode list.
# Preserve exact dimensions in that aspect family including the physical mode.
RATIO_ENTRY = "static void snap_ratio(uint32_t *w, uint32_t *h) {"
RATIO_GUARD = r"""
    const char *desktop = getenv("RT_DESKTOP");
    const char *exact = getenv("SM_EXACT_DISPLAY");
    unsigned desired_w = 0;
    unsigned desired_h = 0;
    if ((!exact || exact[0] != '0') && desktop &&
        sscanf(desktop, "%ux%u", &desired_w, &desired_h) == 2 &&
        desired_w >= 640 && desired_h >= 480 &&
        (uint64_t)*w * desired_h == (uint64_t)*h * desired_w)
        return;
"""


def prepare(source):
    if source.count(RATIO_ENTRY) != 1:
        raise ValueError("Unsupported display.c revision: expected one snap_ratio definition")
    if '"SM_EXACT_DISPLAY"' in source:
        raise ValueError("Display source already contains the local mode override")
    source=source.replace(RATIO_ENTRY, RATIO_ENTRY + RATIO_GUARD, 1)
    # The game asks DXGI specifically for 60 Hz even on a high-refresh panel.
    # Enumerate a virtual mode only. This does not change the Mac refresh rate.
    call="add_mode(display, env_w, env_h, display->hz);"
    if source.count(call)!=1:
        raise ValueError("Unexpected display mode insertion point")
    return source.replace(call, call+"\n            add_mode(display, env_w, env_h, 60);")


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    if args.source.resolve() == args.destination.resolve() or args.destination.is_symlink():
        parser.error("Use a separate, nonsymlink destination inside the build tree.")
    updated = prepare(args.source.read_text(encoding="utf-8"))
    args.destination.parent.mkdir(parents=True, exist_ok=True)
    args.destination.write_text(updated, encoding="utf-8")


if __name__ == "__main__":
    main()
