// A serialized timer callback for each ConcRT timer, on a guest-aware thread.
// Deadlines use a monotonic clock. Windows absolute FILETIME is converted once.
#include "rt.h"
#include <pthread.h>
#include <time.h>
#include <stdbool.h>
#include <stdint.h>

extern uint64_t rt_create_thread(uint64_t, uint64_t, uint64_t, uint32_t, uint32_t *);
void I_kernel32_dll_CloseHandle(CPU *);

typedef struct {
    pthread_mutex_t lock;
    pthread_cond_t changed;
    uint64_t callback, context;
    uint64_t due, period;
    bool active, closed, executing;
    unsigned waiting;
} SMWinTimer;

static uint64_t sm_monotonic(void) {
    return clock_gettime_nsec_np(CLOCK_MONOTONIC);
}
static void timer_dispose(SMWinTimer *t) {
    pthread_cond_destroy(&t->changed);
    pthread_mutex_destroy(&t->lock);
    free(t);
}
static void run_timer(CPU *c) {
    SMWinTimer *t = PTR(A0);
    pthread_mutex_lock(&t->lock);
    while (!t->closed) {
        if (!t->active) {
            pthread_cond_wait(&t->changed, &t->lock);
            continue;
        }
        uint64_t now = sm_monotonic();
        if (t->due > now) {
            uint64_t delay = t->due - now;
            struct timespec interval = { (time_t)(delay/1000000000), (long)(delay%1000000000) };
            pthread_cond_timedwait_relative_np(&t->changed, &t->lock, &interval);
            continue;
        }
        // Queue one callback. A rearm inside it overrides this deadline.
        if (t->period)
            t->due = now + t->period;
        else
            t->active = false;
        t->executing = true;
        pthread_mutex_unlock(&t->lock);
        uint64_t args[] = {G(t), t->context, G(t)};
        guest_call(c, t->callback, 3, args);
        pthread_mutex_lock(&t->lock);
        t->executing = false;
        pthread_cond_broadcast(&t->changed);
    }
    while (t->waiting)
        pthread_cond_wait(&t->changed, &t->lock);
    pthread_mutex_unlock(&t->lock);
    timer_dispose(t);
    RET(0);
}

void I_kernel32_dll_CreateThreadpoolTimer(CPU *c) {
    SMWinTimer *t = calloc(1, sizeof(*t));
    if (!t || !A0) {
        set_last_error(t ? 87 : 8);
        free(t);
        RET(0);
        return;
    }
    pthread_mutex_init(&t->lock, NULL);
    pthread_cond_init(&t->changed, NULL);
    t->callback = A0;
    t->context = A1;
    uint64_t start = rt_host_fn(run_timer, "Scrap Mechanic timer");
    uint64_t worker = rt_create_thread(0, start, G(t), 0, NULL);
    if (!worker) {
        timer_dispose(t);
        set_last_error(8);
        RET(0);
        return;
    }
    A0 = worker;
    I_kernel32_dll_CloseHandle(c);
    RET(G(t));
}
void I_kernel32_dll_SetThreadpoolTimer(CPU *c) {
    SMWinTimer *t = PTR(A0);
    if (!t) return;
    pthread_mutex_lock(&t->lock);
    t->active = A1 != 0;
    if (t->active) {
        uint64_t value = rd64(A1);
        uint64_t now = sm_monotonic();
        uint64_t wall = 116444736000000000ULL + clock_gettime_nsec_np(CLOCK_REALTIME)/100;
        uint64_t delta = (int64_t)value < 0 ? 0-value : value > wall ? value-wall : 0;
        t->due = delta > (UINT64_MAX - now)/100 ? UINT64_MAX : now + delta * 100;
        t->period = (uint64_t)(uint32_t)A2 * 1000000;
    }
    pthread_cond_broadcast(&t->changed);
    pthread_mutex_unlock(&t->lock);
}
void I_kernel32_dll_WaitForThreadpoolTimerCallbacks(CPU *c) {
    SMWinTimer *t = PTR(A0);
    if (!t) return;
    pthread_mutex_lock(&t->lock);
    ++t->waiting;
    while (t->executing)
        pthread_cond_wait(&t->changed, &t->lock);
    --t->waiting;
    pthread_cond_broadcast(&t->changed);
    pthread_mutex_unlock(&t->lock);
}
void I_kernel32_dll_CloseThreadpoolTimer(CPU *c) {
    SMWinTimer *t = PTR(A0);
    if (!t) return;
    pthread_mutex_lock(&t->lock);
    t->closed = true;
    pthread_cond_broadcast(&t->changed);
    pthread_mutex_unlock(&t->lock);
}
