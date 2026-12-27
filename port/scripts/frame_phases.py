"""Time high-level call boundaries in the local translation of the supported build."""
from pathlib import Path
import sys

# Return addresses identify individual call sites, never absolute host PCs.
SITES = {
    "1402e7f6e": ("I_user32_dll_PeekMessageW", "SM_INPUT", None),
    "1402e8127": ("F_1402eabb0", "SM_UPDATE", None),
    "1402e8898": ("F_1402e9030", "SM_RENDER", "SM_UPDATE"),
    "1402ea237": ("F_140866d20", "SM_DRAW", "SM_RENDER"),
    "1402ea27c": ("F_140e9d220", "SM_FINISH", "SM_RENDER"),
    "1402e88d0": ("RunAndWait", "SM_JOIN", "SM_POST"),
}


def prepare(text):
    a = text.index("void F_1402e7410(CPU *c) {")
    b = text.index("\n}", text.index("void F_1402e9030(CPU *c) {", a))
    body = text[a:b].splitlines()
    gate = body.index("L_1402e7ba0:;") + 2
    if "X_0.d[0] = X_0.d[0] / X_1.d[0];" not in body[gate] or "if (cf) goto L_1402e8e5b;" not in body[gate+2]:
        raise ValueError("Review main-loop deadline check for the new build")
    body[gate+2] = ("    if (sm_diag) { sm_gate_fps = X_1.d[0]; sm_gate_retries += !!cf; }\n"
                    + body[gate+2])
    for address, (callee, before, after) in SITES.items():
        indices = [i for i,line in enumerate(body)
                   if f"PUSHL(0x{address}ull)" in line and callee in line]
        if len(indices) != 1:
            raise ValueError(f"Review frame timing site {address} for the new build")
        i = indices[0]
        body[i] = f"    if (sm_diag) sm_phase_change({before});\n" + body[i]
        if after:
            body[i] += f"\n    if (sm_diag) sm_phase_change({after});"
    return '#include "sm_phase.h"\n' + text[:a] + "\n".join(body) + text[b:]


if __name__ == "__main__":
    Path(sys.argv[2]).write_text(prepare(Path(sys.argv[1]).read_text()))
