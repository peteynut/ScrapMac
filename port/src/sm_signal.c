// ConcRT uses SignalObjectAndWait for its worker handoff. Keep the target alive
// across the transition into h_wait, which handles timeouts and auto-reset.
#include "rt.h"
#include "handles.h"

extern void I_kernel32_dll_CloseHandle(CPU *);

void I_kernel32_dll_SignalObjectAndWait(CPU *c) {
    const uint64_t source = A0;
    uint64_t target = A1 == ~UINT64_C(1) ? thread_self_handle() : A1;
    const uint32_t timeout = (uint32_t)A2;
    enum { INVALID_HANDLE = 6, NOT_OWNER = 288, TOO_MANY_POSTS = 298 };
    uint32_t error = 0;
    h_lock();
    HObj *from = h_get(source), *to = h_get(target);
    if (!from || !to) {
        error = INVALID_HANDLE;
    } else if (from->type == HT_EVENT) {
        from->state = 1;
        h_wake(from);
    } else if (from->type == HT_SEMAPHORE) {
        if (from->max && from->count >= from->max) error = TOO_MANY_POSTS;
        else {
            ++from->count;
            h_wake(from);
        }
    } else if (from->type == HT_MUTEX) {
        if (!from->recursion || from->owner != rt_thread_id()) error = NOT_OWNER;
        else if (!--from->recursion) {
            from->owner = 0;
            h_wake(from);
        }
    } else error = INVALID_HANDLE;
    if (!error) ++to->refs;
    h_unlock();

    if (error) {
        set_last_error(error);
        RET(UINT32_MAX);
        return;
    }
    // Like the framework's WaitForSingleObjectEx, this runtime has no queued
    // user APC dispatcher. The alertable flag cannot add a completion here.
    uint32_t result = h_wait(1, &target, 0, timeout);
    CPU release = {.rcx = target};
    I_kernel32_dll_CloseHandle(&release);
    RET(result);
}
