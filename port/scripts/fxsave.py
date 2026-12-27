"""Emit the SSE control fields used by FMOD's FXSAVE capability probe."""
from pathlib import Path
import sys
import re

def prepare(text):
    # Match the pinned translator's unsupported stack save. Refuse other
    # operand forms. This probe reads only the MXCSR and MXCSR_MASK fields.
    instr = re.compile(r'^ .*?bad_insn\(c, 0x[\da-f]+ull, "fxsave \[rsp \+ 0x10\]"\);.*?return; \} /\* fxsave \*/$',re.M)
    result, count = instr.subn('    { wrs32(R_rsp+0x28ull, C.mxcsr); wrs32(R_rsp+0x2cull, 0xffbfu); }',text)
    if count!=1:
        raise ValueError("Expected exactly one FMOD stack-based SSE control probe")
    return result

if __name__=='__main__':
    source=Path(sys.argv[1])
    dest=Path(sys.argv[2])
    if source.resolve()==dest.resolve() or dest.is_symlink():
        raise ValueError("Expected a new build file")
    dest.parent.mkdir(parents=True, exist_ok=True)
    dest.write_text(prepare(source.read_text()))
