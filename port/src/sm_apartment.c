// Per-thread desktop Windows Runtime semantics used by the concurrency library.
#include "rt.h"
#include <string.h>
#include <pthread.h>

static _Thread_local uint32_t apartment_mode;
static _Thread_local unsigned apartment_references;

void I_combase_dll_RoInitialize(CPU *c) {
    if ((uint32_t)A0 > 1) {
        RET(0x80070057u); // E_INVALIDARG
        return;
    }
    if (apartment_references && apartment_mode != (uint32_t)A0) {
        RET(0x80010106u); // RPC_E_CHANGED_MODE
        return;
    }
    apartment_mode = (uint32_t)A0;
    RET(apartment_references ? 1 : 0);
    ++apartment_references;
}
void I_combase_dll_RoUninitialize(CPU *c) {
    if (apartment_references)
        --apartment_references;
    (void)c;
}
void I_combase_dll_RoGetActivationFactory(CPU *c) {
    // This desktop port provides no WinRT classes.
    if (A2) wr64(A2, 0);
    RET(0x80040154u); // REGDB_E_CLASSNOTREG
}
void I_combase_dll_CoGetApartmentType(CPU *c) {
    if (!A0 || !A1) {
        RET(0x80070057u);
        return;
    }
    if (!apartment_references) {
        RET(0x800401f0u); // CO_E_NOTINITIALIZED
        return;
    }
    wr32(A0, apartment_mode);
    wr32(A1, 0);
    RET(0);
}
void I_ole32_dll_CoGetApartmentType(CPU *c) {
    I_combase_dll_CoGetApartmentType(c);
}

void I_kernel32_dll_GetThreadGroupAffinity(CPU *c) {
    if (!A1) {
        set_last_error(87);
        RET(0);
        return;
    }
    wr64(A1, rt_cpu_mask());
    wr64(A1 + 8, 0);
    RET(1);
}
void I_kernel32_dll_GetCurrentProcessorNumberEx(CPU *c) {
    // The runtime represents all of the Mac's cores in Win64 group zero.
    uint64_t tid = 0;
    pthread_threadid_np(NULL, &tid);
    if (A0) {
        wr16(A0, 0);
        wr8(A0 + 2, (uint8_t)(tid % rt_ncpu()));
        wr8(A0 + 3, 0);
    }
}

void I_kernel32_dll_QueryDepthSList(CPU *c) {
    RET(rd16(A0 + 8));
}
