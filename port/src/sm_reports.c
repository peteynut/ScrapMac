// Windows minidumps cannot describe a Mach-O process. The host crash logger
// already writes local diagnostics. Do not attach files or contact a server.
#include "rt.h"

static void local_report_destructor(CPU *c) {
    RET(A0);
}

void I_bugsplat64_dll___0MiniDmpSender__QEAA_PEB_W000K_Z(CPU *c) {
    static uint64_t table[1];
    if (!table[0])
        table[0] = rt_host_fn(local_report_destructor, "local crash report destructor");
    wr64(A0, G(table));
    rt_log("[diagnostics] Reporting locally through the native runtime.\n");
    RET(A0);
}
void I_bugsplat64_dll___1MiniDmpSender__UEAA_XZ(CPU *c) {
    local_report_destructor(c);
}
void I_bugsplat64_dll__sendAdditionalFile_MiniDmpSender__QEAAXPEB_W_Z(CPU *c) {
    (void)c;
}
void I_bugsplat64_dll__setCallback_MiniDmpSender__QEAAXP6A_NIPEAX0_Z_Z(CPU *c) {
    (void)c;
}
