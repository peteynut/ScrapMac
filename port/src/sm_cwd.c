// Steam launches this depot in Release, while the data lives one level up.
#include "rt.h"
void win32_init(int argc, char **argv);
void I_kernel32_dll_SetCurrentDirectoryA(CPU *);

void sm_win32_init(int argc, char **argv) {
    win32_init(argc, argv);
    CPU args = { .rcx = G("Release") };
    I_kernel32_dll_SetCurrentDirectoryA(&args);
    if (!args.rax) {
        rt_log("[boot] Cannot access the Release directory in the installed game.\n");
        exit(1);
    }
}
