"""Instrument macOS mouse-move cursor resets in a build-local copy of window.m."""

from argparse import ArgumentParser
from pathlib import Path


HEADERS = """#include <mach/mach_time.h>
#include <stdlib.h>
#include "sm_phase.h"
"""
STATE = "static BOOL keep_cursor;   // host_cursor_keep"
REQUEST = "        current_cursor = blank ? blank_cursor() : cursor ? (__bridge NSCursor *)cursor->cursor : nil;"
MOVE = """- (void)moved:(NSEvent *)event drag:(int)drag {
    if (current_cursor)
        [current_cursor set];   // AppKit may have put the arrow back (window edges, other apps)"""

GUARDED_MOVE = """- (void)moved:(NSEvent *)event drag:(int)drag {
    if (current_cursor) {
        // Avoid a synchronous AppKit round trip for an unchanged
        // cursor. Keep key-window, edge and pointer-change recovery.
        // A periodic forced set produced spikes even at four calls per second.
        BOOL unchanged = sm_guard_cursor && keep_cursor && [NSApp isActive] &&
            [self.window isKeyWindow] && [NSCursor currentCursor] == current_cursor &&
            NSPointInRect([self convertPoint:event.locationInWindow fromView:nil],
                          NSInsetRect(self.bounds, 2, 2));
        if (!unchanged) {
            if (sm_diag) {
                uint64_t t = mach_absolute_time();
                [current_cursor set];
                sm_cursor_ticks += mach_absolute_time() - t;
                ++sm_cursor_sets;
            } else {
                [current_cursor set];
            }
        }
    }"""


def prepare(text):
    if "sm_guard_cursor" in text or any(text.count(site) != 1 for site in (STATE, REQUEST, MOVE)):
        raise ValueError("Unexpected macOS window.m cursor implementation")
    text = text.replace(STATE, STATE + """
static BOOL sm_guard_cursor;""")
    # Read the flag only on explicit cursor changes, outside the hot path.
    text = text.replace(REQUEST, REQUEST + """
        const char *guard = getenv("SM_CURSOR_GUARD");
        sm_guard_cursor = guard && guard[0] == '1' && guard[1] == 0;""")
    return HEADERS + text.replace(MOVE, GUARDED_MOVE)


if __name__ == "__main__":
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    if args.destination.is_symlink() or args.source.resolve() == args.destination.resolve():
        parser.error("Choose a separate local path for the generated host source.")
    output = prepare(args.source.read_text(encoding="utf-8"))
    args.destination.write_text(output, encoding="utf-8")
