// Exercise the real Present hooks with a controllable clock, then make one
// actual Mach wait. No window, GPU, Steam client or translated code is needed.
#include <assert.h>
#include <dispatch/dispatch.h>
#include <mach/mach_time.h>
#include <math.h>
#include <stdbool.h>
#include <stdlib.h>

static uint64_t ticks, wake_late, deadline, focus = 1;
static unsigned waits;
static bool interrupt_wait, real_clock;
static void *report;
_Thread_local uint64_t sm_wait_ticks;
int sm_diag;
void sm_phase_present(uint64_t a, uint64_t b, uint64_t w) { (void)a; (void)b; (void)w; }
void sm_phase_resume(void) {}

uint64_t win_focus(void) { return focus; }
static uint64_t test_now(void) { return real_clock ? mach_absolute_time() : ticks; }
static kern_return_t test_wait(uint64_t until) {
    ++waits;
    if (real_clock)
        return mach_wait_until(until);
    assert(until > ticks);
    deadline = until;
    if (interrupt_wait) {
        interrupt_wait = false;
        ++ticks;
        return KERN_ABORTED;
    }
    ticks = until + wake_late;
    return KERN_SUCCESS;
}
static void capture(dispatch_queue_t queue, void *copy, dispatch_function_t work) {
    assert(queue && work && !report);
    report = copy;
}

#define mach_absolute_time test_now
#define mach_wait_until test_wait
#define dispatch_async_f capture
#include "sm_pacing.c"
#undef dispatch_async_f
#undef mach_absolute_time
#undef mach_wait_until

static int chain, replacement;

static void configure(const char *limit, const char *timing) {
    sm_pacer = (SMPacer){0};
    if (limit) setenv("SM_FRAME_LIMIT", limit, 1); else unsetenv("SM_FRAME_LIMIT");
    if (timing) setenv("SM_TIMING", timing, 1); else unsetenv("SM_TIMING");
    ticks = 100;
    waits = wake_late = 0;
}

static void present(void) {
    assert(sm_pacing_before_present(&chain, 0));
    sm_pacing_submitted(1);
}

int main(void) {
    configure(NULL, NULL);
    present();
    present();
    assert(!sm_pacer.period && !sm_pacer.timing && !waits);
    assert(!sm_frame_limit("0") && !sm_frame_limit("-60") && !sm_frame_limit("120x"));
    assert(!sm_frame_limit("175") && !sm_frame_limit("60.0"));
    const char *limits[] = {"60", "90", "120", "144"};
    for (unsigned i = 0; i < 4; ++i) {
        configure(limits[i], "0");
        present();
        uint64_t period = sm_pacer.period;
        double target = 1000.0 / atoi(limits[i]);
        assert(period * sm_pacer.ms_per_tick >= target - 1e-10);
        assert(period * sm_pacer.ms_per_tick <= target + sm_pacer.ms_per_tick);
        assert(!waits && !sm_pacer.timing);
        assert(!sm_pacing_before_present(&chain, 1)); // TEST
        assert(!sm_pacing_before_present(&chain, 8 | 2)); // DO_NOT_WAIT
        assert(!waits && sm_pacer.current == 100);
        ticks += period / 4;
        interrupt_wait = true;
        wake_late = 300;
        present();
        assert(waits == 2 && deadline == 100 + period && sm_pacer.current == deadline + wake_late);
        uint64_t previous = ticks;
        present();
        assert(waits == 3 && deadline == previous + period);
        ticks += 5 * period;
        present();
        assert(waits == 3);
        previous = ticks;
        present();
        assert(waits == 4 && deadline == previous + period);
        assert(sm_pacing_before_present(&replacement, 0) && waits == 4);
    }

    configure(NULL, "1");
    present();
    ticks += 1000;
    present();
    assert(sm_pacer.count == 1);
    focus = 0;
    present();
    assert(!sm_pacer.count && !sm_pacer.previous);
    focus = 1;
    ticks += 9999999;
    present();
    assert(!sm_pacer.count);
    ticks += 1000;
    assert(sm_pacing_before_present(&chain, 0));
    sm_pacing_submitted(0); // unsuccessful or occluded
    assert(!sm_pacer.count && !sm_pacer.previous);
    present();
    uint64_t next = ticks;
    for (int i = 0; i < 480; ++i) {
        // 450 x 6 ms, 20 x 8 ms, 10 x 10 ms in descending order.
        double ms = i < 10 ? 10 : i < 30 ? 8 : 6;
        next += (uint64_t)llround(ms / sm_pacer.ms_per_tick);
        ticks = next;
        assert(!report);
        assert(sm_pacing_before_present(&chain, 0));
        ticks += (uint64_t)(i + 1);
        sm_pacing_submitted(1);
        assert(sm_pacer.previous == next); // timestamp precedes the DXMT call
    }
    assert(!waits && !sm_pacer.count && report);
    SMSubmitStats stats = sm_submit_stats(report);
    assert(fabs(stats.fps - 480000.0 / 2960) < 0.01);
    assert(fabs(stats.median - 6) < 0.001 && fabs(stats.p95 - 8) < 0.001 && fabs(stats.p99 - 10) < 0.001);
    sm_submit_report(report); // also releases the snapshot
    report = NULL;
    ticks += 10000;
    present();
    assert(sm_pacer.count == 1);

    configure("144", "0");
    real_clock = true;
    present();
    uint64_t first = sm_pacer.current;
    present();
    assert(sm_pacer.current >= first + sm_pacer.period);
    puts("Present pacing and submit timing passed");
    return 0;
}
