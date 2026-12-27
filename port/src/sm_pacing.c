// Optional pacing on the game's Present thread. All timestamps are Mach
// absolute ticks so a deadline and the measured interval share one clock.
#include <dispatch/dispatch.h>
#include <mach/mach_time.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sm_phase.h"

uint64_t win_focus(void); // runtime/window.c, no synchronous AppKit call
extern _Thread_local uint64_t sm_wait_ticks;

enum { SM_SUBMIT_SAMPLES = 480 };
typedef struct {
    double ms[SM_SUBMIT_SAMPLES];
    double slow_wait, slow_present, slow_total;
    unsigned slow;
} SMSubmitWindow;
typedef struct {
    double fps, median, p95, p99;
} SMSubmitStats;
typedef struct {
    bool initialized, timing;
    void *swapchain;
    uint64_t period, current, previous, last_present;
    double ms_per_tick;
    unsigned count;
    SMSubmitWindow window;
} SMPacer;
static _Thread_local SMPacer sm_pacer;

static unsigned sm_frame_limit(const char *value) {
    if (!value) return 0;
    if (!strcmp(value, "60")) return 60;
    if (!strcmp(value, "90")) return 90;
    if (!strcmp(value, "120")) return 120;
    if (!strcmp(value, "144")) return 144;
    return 0;
}

static void sm_pacing_init(SMPacer *p) {
    p->initialized = true;
    unsigned limit = sm_frame_limit(getenv("SM_FRAME_LIMIT"));
    const char *timing = getenv("SM_TIMING");
    p->timing = sm_diag || (timing && !strcmp(timing, "1"));
    if (!limit && !p->timing)
        return;
    mach_timebase_info_data_t timebase;
    mach_timebase_info(&timebase);
    p->ms_per_tick = (double)timebase.numer / timebase.denom / 1e6;
    if (limit) {
        uint64_t divisor = (uint64_t)timebase.numer * limit;
        p->period = (1000000000ull * timebase.denom + divisor - 1) / divisor;
    }
}

static int sm_compare_ms(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static SMSubmitStats sm_submit_stats(SMSubmitWindow *window) {
    double *ms = window->ms, total = 0;
    for (unsigned i = 0; i < SM_SUBMIT_SAMPLES; ++i)
        total += ms[i];
    qsort(ms, SM_SUBMIT_SAMPLES, sizeof *ms, sm_compare_ms);
    return (SMSubmitStats){
        .fps = SM_SUBMIT_SAMPLES * 1000.0 / total,
        .median = (ms[SM_SUBMIT_SAMPLES / 2 - 1] + ms[SM_SUBMIT_SAMPLES / 2]) * 0.5,
        .p95 = ms[(95 * SM_SUBMIT_SAMPLES + 99) / 100 - 1],
        .p99 = ms[(99 * SM_SUBMIT_SAMPLES + 99) / 100 - 1]
    };
}

static void sm_submit_report(void *copy) {
    SMSubmitWindow *sample = copy;
    SMSubmitStats stats = sm_submit_stats(copy);
    if (sample->slow)
        fprintf(stderr, "[cost] %u intervals over 18 ms | mean %.2f ms | thread waits %.2f ms | Present %.2f ms\n",
                sample->slow, sample->slow_total / sample->slow, sample->slow_wait / sample->slow,
                sample->slow_present / sample->slow);
    free(copy);
    fprintf(stderr, "[submit] %.1f FPS | median %.2f ms | p95 %.2f ms | p99 %.2f ms\n",
            stats.fps, stats.median, stats.p95, stats.p99);
}

int sm_pacing_before_present(void *swapchain, unsigned flags) {
    // DXGI_PRESENT_TEST and DXGI_PRESENT_DO_NOT_WAIT must never block.
    if (flags & (0x01u | 0x08u))
        return 0;
    SMPacer *p = &sm_pacer;
    if (!p->initialized)
        sm_pacing_init(p);
    if (!p->period && !p->timing)
        return 1;
    if (p->swapchain != swapchain) {
        p->swapchain = swapchain;
        p->current = p->previous = p->count = 0;
    }

    uint64_t now = mach_absolute_time();
    if (p->period && p->current) {
        uint64_t deadline = p->current + p->period;
        while (now < deadline) {
            kern_return_t status = mach_wait_until(deadline);
            now = mach_absolute_time();
            if (status != KERN_ABORTED)
                break;
        }
    }
    // Rebase on the actual wake time. A slow frame never earns catch-up frames.
    p->current = now;
    if (sm_diag) sm_phase_present(now, p->previous, sm_wait_ticks);
    if (p->timing) {
        if (!p->previous || !p->count) {
            p->window.slow_wait = p->window.slow_present = p->window.slow_total = 0;
            p->window.slow = 0;
        }
        double elapsed = (now - p->previous) * p->ms_per_tick;
        if (p->previous && elapsed > 18) {
            p->window.slow++;
            p->window.slow_total += elapsed;
            p->window.slow_wait += sm_wait_ticks * p->ms_per_tick;
            p->window.slow_present += p->last_present * p->ms_per_tick;
        }
        sm_wait_ticks = 0;
    }
    return 1;
}

void sm_pacing_submitted(int success) {
    SMPacer *p = &sm_pacer;
    if (sm_diag) sm_phase_resume();
    if (!p->timing)
        return;
    p->last_present = mach_absolute_time() - p->current;
    sm_wait_ticks = 0;
    // Measure entry timestamps for accepted presents. Failed, occluded or
    // unfocused presents break the sample window. Keep real foreground stalls.
    if (!success || !win_focus()) {
        p->previous = p->count = 0;
        return;
    }
    if (p->previous && p->current > p->previous) {
        p->window.ms[p->count++] = (p->current - p->previous) * p->ms_per_tick;
        if (p->count == SM_SUBMIT_SAMPLES) {
            SMSubmitWindow *copy = malloc(sizeof *copy);
            if (copy) {
                *copy = p->window;
                dispatch_async_f(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), copy, sm_submit_report);
            }
            p->count = 0;
        }
    }
    p->previous = p->current;
}
