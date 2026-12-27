// Included only when compiling the Win64 handle table. Record time asleep
// on a condition variable, separate from the deliberate pacing deadline.
#include <mach/mach_time.h>
#include <pthread.h>
#include <stdint.h>

_Thread_local uint64_t sm_wait_ticks;
static inline int sm_timed_wait(pthread_cond_t *cv, pthread_mutex_t *mutex,
                                const struct timespec *deadline) {
    uint64_t start = mach_absolute_time();
    int result = pthread_cond_timedwait(cv, mutex, deadline);
    sm_wait_ticks += mach_absolute_time() - start;
    return result;
}
#define pthread_cond_timedwait sm_timed_wait
