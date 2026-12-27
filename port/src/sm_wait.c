// One-shot waits for the default Windows thread pool. Workers use the runtime's
// guest stacks and TEBs, and are reused after disarm, timeout or callback return.
#include "rt.h"
#include "handles.h"
#include "host/time.h"
#include <stdbool.h>
#include <time.h>

extern uint64_t rt_create_thread(uint64_t, uint64_t, uint64_t, uint32_t, uint32_t *);
extern void I_kernel32_dll_CloseHandle(CPU *);

typedef struct {
    uint64_t callback, context, target, changed, drained;
    uint64_t generation, cancel_epoch, due;
    unsigned refs, callbacks;
    bool assigned, closed;
} SMWait;

typedef struct WaitWorker {
    pthread_cond_t ready;
    SMWait *job;
    struct WaitWorker *next;
} WaitWorker;

static pthread_mutex_t wait_lock = PTHREAD_MUTEX_INITIALIZER;
static WaitWorker *idle;
static _Thread_local SMWait *this_callback;
enum { SM_TIMEOUT = 258 };

static void close_handle(uint64_t handle) {
    if (!handle) return;
    CPU tmp = {.rcx = handle};
    I_kernel32_dll_CloseHandle(&tmp);
}
static bool retain_handle(uint64_t handle) {
    h_lock();
    HObj *obj = h_get(handle);
    bool ok = obj && obj->type != HT_MUTEX;
    if (ok) ++obj->refs;
    h_unlock();
    return ok;
}
static uint64_t manual_event(bool signaled) {
    HObj *event = h_alloc(HT_EVENT);
    event->manual = 1;
    event->state = signaled;
    return h_new(event);
}
static void set_event(uint64_t handle, bool on) {
    h_lock();
    HObj *event = h_get(handle);
    event->state = on;
    if (on) h_wake(event);
    h_unlock();
}

// FILETIME is expressed in 100 ns ticks. Negative means relative to set time,
// positive means UTC since 1601. h_wait reserves UINT32_MAX for infinity.
static uint64_t deadline_ticks(uint64_t timeout) {
    if (!timeout) return UINT64_MAX;
    uint64_t ft = rd64(timeout);
    uint64_t now = host_uptime_ns() / 100;
    uint64_t utc = UINT64_C(116444736000000000) + clock_gettime_nsec_np(CLOCK_REALTIME) / 100;
    uint64_t ticks = (int64_t)ft < 0 ? 0 - ft : ft > utc ? ft - utc : 0;
    return now + ticks; // ticks is at most 2^63
}
static uint32_t remaining_ms(uint64_t due) {
    if (due == UINT64_MAX) return UINT32_MAX;
    uint64_t now = host_uptime_ns() / 100;
    if (due <= now) return 0;
    uint64_t ms = (due - now + 9999) / 10000;
    return ms >= UINT32_MAX ? UINT32_MAX - 1 : (uint32_t)ms;
}

// wait_lock protects owner, worker and callback-waiter references.
static void release_wait(SMWait *w) {
    if (--w->refs) return;
    close_handle(w->changed);
    close_handle(w->drained);
    free(w);
}

// Enter and leave with wait_lock held. The changed event comes first so that
// a replacement cannot accidentally consume an auto-reset signal on the old
// target when both handles are ready. The worker pins its own target reference.
static void process_wait(CPU *c, SMWait *w) {
    while (w->target && !w->closed) {
        uint64_t handles[] = {w->changed, w->target};
        uint64_t generation = w->generation, due = w->due;
        retain_handle(handles[1]);
        set_event(w->changed, false);
        pthread_mutex_unlock(&wait_lock);
        uint32_t result;
        do {
            result = h_wait(2, handles, 0, remaining_ms(due));
        } while (result == SM_TIMEOUT && remaining_ms(due));
        close_handle(handles[1]);
        pthread_mutex_lock(&wait_lock);
        if (w->generation != generation || result == 0) continue;

        w->target = 0;
        w->assigned = false; // a callback may rearm the same wait
        bool dispatch = result == 1 || result == SM_TIMEOUT;
        uint64_t epoch = w->cancel_epoch;
        if (dispatch && ++w->callbacks == 1) set_event(w->drained, false);
        pthread_mutex_unlock(&wait_lock);
        close_handle(handles[1]); // release registration after the worker's reference
        pthread_mutex_lock(&wait_lock);
        if (dispatch) {
            if (epoch == w->cancel_epoch) {
                // The instance is opaque to the guest and valid for this call.
                uint64_t instance = G(w);
                uint64_t args[] = {G(&instance), w->context, G(w), result == 1 ? 0 : SM_TIMEOUT};
                this_callback = w;
                pthread_mutex_unlock(&wait_lock);
                guest_call(c, w->callback, 4, args);
                pthread_mutex_lock(&wait_lock);
                this_callback = NULL;
            }
            if (!--w->callbacks) set_event(w->drained, true);
        }
        return;
    }
    w->assigned = false;
}

static void wait_worker(CPU *c) {
    WaitWorker worker = {.ready = PTHREAD_COND_INITIALIZER, .job = PTR(A0)};
    pthread_mutex_lock(&wait_lock);
    for (;;) {
        process_wait(c, worker.job);
        release_wait(worker.job);
        worker.job = NULL;
        worker.next = idle;
        idle = &worker;
        while (!worker.job) pthread_cond_wait(&worker.ready, &wait_lock);
    }
}
static bool assign_worker(SMWait *w) {
    if (idle) {
        WaitWorker *worker = idle;
        idle = worker->next;
        worker->job = w;
        pthread_cond_signal(&worker->ready);
    } else {
        uint64_t start = rt_host_fn(wait_worker, "Scrap Mechanic thread-pool wait");
        uint64_t handle = rt_create_thread(0, start, G(w), 0, NULL);
        if (!handle) return false;
        close_handle(handle);
    }
    w->assigned = true;
    ++w->refs;
    return true;
}

void I_kernel32_dll_CreateThreadpoolWait(CPU *c) {
    SMWait *w = A0 ? calloc(1, sizeof *w) : NULL;
    if (!w) { set_last_error(A0 ? 8 : 87); RET(0); return; }
    w->refs = 1;
    w->callback = A0;
    w->context = A1;
    w->changed = manual_event(false);
    w->drained = manual_event(true);
    RET(G(w));
}
void I_kernel32_dll_SetThreadpoolWait(CPU *c) {
    SMWait *w = PTR(A0);
    uint64_t target = A1;
    if (!w) return;
    if (target && !retain_handle(target)) { set_last_error(6); return; }
    uint64_t due = target ? deadline_ticks(A2) : UINT64_MAX;
    pthread_mutex_lock(&wait_lock);
    if (w->closed) {
        pthread_mutex_unlock(&wait_lock);
        close_handle(target);
        return;
    }
    uint64_t old = w->target;
    w->target = target;
    w->due = due;
    ++w->generation;
    if (w->assigned) set_event(w->changed, true);
    else if (target && !assign_worker(w)) {
        w->target = 0;
        close_handle(target);
        set_last_error(8);
    }
    pthread_mutex_unlock(&wait_lock);
    close_handle(old);
}
void I_kernel32_dll_WaitForThreadpoolWaitCallbacks(CPU *c) {
    SMWait *w = PTR(A0);
    if (!w) return;
    pthread_mutex_lock(&wait_lock);
    ++w->refs;
    if ((uint32_t)A1) ++w->cancel_epoch; // suppress queued callbacks only
    bool drain = w->callbacks && this_callback != w;
    pthread_mutex_unlock(&wait_lock);
    if (drain) h_wait(1, &w->drained, 0, UINT32_MAX);
    pthread_mutex_lock(&wait_lock);
    release_wait(w);
    pthread_mutex_unlock(&wait_lock);
}
void I_kernel32_dll_CloseThreadpoolWait(CPU *c) {
    SMWait *w = PTR(A0);
    if (!w) return;
    pthread_mutex_lock(&wait_lock);
    uint64_t target = w->target;
    w->target = 0;
    w->closed = true;
    ++w->generation;
    if (w->assigned) set_event(w->changed, true);
    release_wait(w); // outstanding callbacks own their own references
    pthread_mutex_unlock(&wait_lock);
    close_handle(target);
}
