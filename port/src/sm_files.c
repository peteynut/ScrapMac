// Adapt the extra Win64 UCRT imports to NightSight's virtual paths and FILE streams.
#include "rt.h"
#include "ucrt.h"
#include <errno.h>
#include <math.h>
#include <limits.h>
#include <malloc/malloc.h>
#define CRT(group, name) I_api_ms_win_crt_##group##_l1_1_0_dll_##name
void CRT(stdio, _fseeki64)(CPU *);
void CRT(stdio, _ftelli64)(CPU *);
void CRT(filesystem, _stat64)(CPU *);
void I_kernel32_dll_SetCurrentDirectoryA(CPU *);
void I_kernel32_dll_GetFullPathNameA(CPU *);
void I_kernel32_dll_GetFullPathNameW(CPU *);
void I_msvcp140_dll___Fiopen_std__YAPEAU_iobuf__PEBDHH_Z(CPU *);

void CRT(stdio, fgetpos)(CPU *c) {
    uint64_t position = A1;
    if (!position) {
        ucrt_set_errno(EINVAL);
        RET(-1);
        return;
    }
    CRT(stdio, _ftelli64)(c);
    if (c->rax == UINT64_MAX)
        return;
    wr64(position, c->rax);
    RET(0);
}

void CRT(stdio, fsetpos)(CPU *c) {
    if (!A1) {
        ucrt_set_errno(EINVAL);
        RET(-1);
        return;
    }
    A1 = rd64(A1);
    A2 = SEEK_SET;
    CRT(stdio, _fseeki64)(c);
}

// The host owns buffering. Expose an empty get/put area to the guest so it
// uses the regular underflow and overflow functions to request each refill.
void CRT(stdio, _get_stream_buffer_pointers)(CPU *c) {
    static _Thread_local struct { uint64_t base, next; int count; } empty;
    if (!A0) {
        RET(EINVAL);
        return;
    }
    if (A1) wr64(A1, G(&empty.base));
    if (A2) wr64(A2, G(&empty.next));
    if (A3) wr64(A3, G(&empty.count));
    RET(0);
}

static void with_utf8_path(CPU *c, void (*fn)(CPU *), uint64_t failure) {
    char *path = A0 ? w16_to_utf8(PTR(A0)) : NULL;
    if (!path) {
        ucrt_set_errno(EINVAL);
        RET(failure);
        return;
    }
    A0 = G(path);
    fn(c);
    free(path);
}
void CRT(filesystem, _wstat64)(CPU *c) {
    with_utf8_path(c, CRT(filesystem, _stat64), UINT64_MAX);
}
void I_msvcp140_dll___Fiopen_std__YAPEAU_iobuf__PEB_WHH_Z(CPU *c) {
    with_utf8_path(c, I_msvcp140_dll___Fiopen_std__YAPEAU_iobuf__PEBDHH_Z, 0);
}
void CRT(filesystem, _chdir)(CPU *c) {
    I_kernel32_dll_SetCurrentDirectoryA(c);
    if (!c->rax) {
        ucrt_set_errno(ENOENT);
        RET(-1);
    } else {
        RET(0);
    }
}

static void absolute_path(CPU *c, int wide) {
    uint64_t dest = A0, src = A1, units = A2;
    static uint16_t wideDot[] = {'.', 0};
    if (!src || (wide ? !rd16(src) : !rd8(src))) src = wide ? G(wideDot) : G(".");
    int allocated = !dest;
    if (allocated) {
        units = 4096;
        dest = G(malloc(units * (wide ? 2 : 1)));
        if (!dest) {
            ucrt_set_errno(ENOMEM);
            RET(0);
            return;
        }
    }
    A0 = src;
    A1 = units > UINT32_MAX ? UINT32_MAX : units;
    A2 = dest;
    A3 = 0;
    if (wide) I_kernel32_dll_GetFullPathNameW(c);
    else I_kernel32_dll_GetFullPathNameA(c);
    if (!c->rax || c->rax >= units) {
        if (allocated) free(PTR(dest));
        ucrt_set_errno(c->rax ? ERANGE : EINVAL);
        RET(0);
        return;
    }
    RET(dest);
}
void CRT(filesystem, _fullpath)(CPU *c) { absolute_path(c, 0); }
void CRT(filesystem, _wfullpath)(CPU *c) { absolute_path(c, 1); }

void CRT(heap, _expand)(CPU *c) {
    if (A0 && malloc_size(PTR(A0)) >= A1) {
        RET(A0);
        return;
    }
    ucrt_set_errno(ENOMEM);
    RET(0);
}

void CRT(math, cbrtf)(CPU *c) { RETF(cbrtf(AF(0))); }
void CRT(math, ilogb)(CPU *c) { RET((uint32_t)ilogb(AD(0))); }
void CRT(math, scalbn)(CPU *c) { RETD(scalbn(AD(0), (int)A1)); }
void I_kernel32_dll_AreFileApisANSI(CPU *c) { RET(1); }

// In the C locale the CRT uses CP_ACP.
void I_api_ms_win_crt_locale_l1_1_0_dll____lc_codepage_func(CPU *c) {
    RET(0);
}
