// Win64 UCRT startup for the game's wWinMain entry point.
#include <errno.h>
#include "rt.h"
#include "ucrt.h"

#define RUNTIME(name) void I_api_ms_win_crt_runtime_l1_1_0_dll_##name(CPU *c)

void I_kernel32_dll_GetCommandLineW(CPU *c);

RUNTIME(_configure_wide_argv) {
    // No arguments, unexpanded arguments, and wildcard expansion are valid modes.
    // This build only imports the raw wWinMain tail, never __wargv or __argc.
    if ((uint32_t)A0 > 2) {
        ucrt_set_errno(EINVAL);
        RET(EINVAL);
        return;
    }
    RET(0);
}

RUNTIME(_initialize_wide_environment) {
    // The kernel32 guest environment is already live. This build doesn't import
    // the CRT's _wenviron array, so no second, process-local copy is needed.
    RET(0);
}

RUNTIME(_get_wide_winmain_command_line) {
    // Keep the original UTF-16 arguments and their quoting. The returned pointer
    // remains valid for the lifetime of the command line owned by kernel32.
    static uint16_t empty[1];
    I_kernel32_dll_GetCommandLineW(c);
    uint16_t *cursor = PTR(c->rax);
    if (!cursor) {
        RET(G(empty));
        return;
    }
    int quoted = 0;
    while (*cursor && (quoted || *cursor > ' ')) {
        if (*cursor == '"')
            quoted = !quoted;
        ++cursor;
    }
    while (*cursor && *cursor <= ' ')
        ++cursor;
    RET(G(cursor));
}
