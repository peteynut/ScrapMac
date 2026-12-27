"""Coalesce contiguous stores into the write-discard render buffer only."""
from pathlib import Path
import sys

# Restrict to a single profiled routine in the supported build. Its worker
# tasks have joined before Map(WRITE_DISCARD), with Unmap after these copies.
# Do not change ordering in the scheduler, shared state, or any other loops.
START = "void F_140c3a540(CPU *c) {"
WIDTHS = (32,32,32,32,16,16,16,16,32,32,64,16,16,32)


def addr(reg, offset):
    return reg if not offset else f"{reg} + 0x{offset:x}ull"


def fields(src, dst, base):
    """Match every width, offset, temporary and instruction in the copy."""
    lines = []
    offset = 0
    for width in WIDTHS:
        value = f"rd{width}((uint64_t)({addr(src,offset)}))"
        if width == 16:
            value = "(uint32_t)" + value
        lines.append(f"    R_rax = (uint{max(32,width)}_t)({value});")
        out = "R_rax" if width == 64 else f"(uint{width}_t)R_rax"
        lines.append(f"    wr{width}((uint64_t)({addr(dst,base+offset)}), (uint{width}_t)({out}));")
        offset += width // 8
    return "\n".join(lines)


def coalesce(src, dst, base):
    # Keep the exact scalar sequence on aliasing. Preserve the last read
    # in RAX and never read back from write-combined GPU memory.
    return f"""    {{
        uint64_t in_addr = {src}, out_addr = {addr(dst,base)};
        if (__builtin_expect(out_addr - in_addr >= 48 && in_addr - out_addr >= 48, 1)) {{
            unsigned char data[48];
            uint32_t last;
            __builtin_memcpy(data, (void *)(uintptr_t)in_addr, 48);
            __builtin_memcpy(&last, data + 44, 4);
            __builtin_memcpy((void *)(uintptr_t)out_addr, data, 48);
            R_rax = last;
        }} else {{
{fields(src,dst,base)}
        }}
    }}"""


def prepare(text):
    if text.count(START) != 1:
        raise ValueError("Unexpected streaming routine")
    a = text.index(START)
    b = text.index("\n}",a)
    fn = text[a:b]
    begin = fn.index("F_140a27810(c)")
    end = fn.index("F_140a27fd0(c)")
    if fn.index("RunAndWait") >= begin or end <= begin:
        raise ValueError("Unexpected render buffer lifetime")
    body = fn[begin:end]
    for args in (("R_rcx","R_r8",0), ("R_rcx","R_r8",48),
                 ("R_rcx","R_rdx",0), ("R_rdx","R_rcx",0)):
        pattern = fields(*args)
        if body.count(pattern) != 4:
            raise ValueError("Streaming copy changed. Review the new translation.")
        body = body.replace(pattern, coalesce(*args))
    return text[:a+begin] + body + text[a+end:]


if __name__ == "__main__":
    source, dest = map(Path, sys.argv[1:])
    if source.resolve() == dest.resolve() or dest.is_symlink():
        raise ValueError("Refusing to overwrite input")
    dest.write_text(prepare(source.read_text()))
