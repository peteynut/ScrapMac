"""Do not mistake a game's first SetCursor(NULL) for a redundant hide."""
from pathlib import Path
import sys


def prepare(text):
    old = 'if (hwnd == g_cursor)\n        return;'
    if text.count(old) != 1:
        raise ValueError("Unexpected cursor implementation in window.c")
    # The default zero handle is not a previous request to hide the cursor.
    return text.replace(old, '''if (hwnd == g_cursor && (hwnd || cursor_set_to_none))
        return;
    if (getenv("SM_CURSOR_LOG"))
        rt_log("[cursor] %s\\n", hwnd ? "visible" : "hidden");''')


if __name__ == "__main__":
    Path(sys.argv[2]).write_text(prepare(Path(sys.argv[1]).read_text()))
