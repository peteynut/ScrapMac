// Optional timing across the game's Present calls. The Metal bridge logs
// its asynchronous events against the same monotonic clock, in microseconds.
#include <mach/mach_time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "sm_phase.h"
#include "rt.h"

int sm_diag;
_Thread_local uint64_t sm_cursor_ticks;
_Thread_local unsigned sm_cursor_sets;
_Thread_local unsigned sm_gate_retries;
_Thread_local double sm_gate_fps;
static mach_timebase_info_data_t scale;
static _Thread_local struct {
    uint64_t start, total[SM_PHASE_COUNT], cpu;
    enum SMPhase active, resume;
    unsigned frame;
} sample;

__attribute__((constructor)) static void sm_diag_init(void) {
    const char *flag = getenv("SM_DIAG");
    sm_diag = flag && !strcmp(flag,"1") && mach_timebase_info(&scale) == KERN_SUCCESS;
}

static unsigned long long us(uint64_t ticks) {
    return (unsigned long long)((__uint128_t)ticks * scale.numer / (scale.denom * 1000ull));
}

static inline void transition(enum SMPhase next, uint64_t now) {
    if (sample.start && now >= sample.start)
        sample.total[sample.active] += now - sample.start;
    sample.active = next;
    sample.start = now;
}

void sm_phase_change(enum SMPhase next) {
    transition(next, mach_absolute_time());
}

void sm_phase_present(uint64_t now, uint64_t previous, uint64_t wait_ticks) {
    sample.resume = sample.active;
    transition(SM_PRESENT, now);
    uint64_t cpu = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID);
    ++sample.frame;
    if (previous && now > previous && sample.cpu) {
        uint64_t *p = sample.total;
        fprintf(stderr, "[cpu] n=%u start_us=%llu end_us=%llu duration_us=%llu thread_us=%llu "
                "wait_us=%llu input_us=%llu update_us=%llu render_us=%llu join_us=%llu "
                "post_us=%llu present_us=%llu other_us=%llu draw_us=%llu finish_us=%llu gate_count=%u gate_fps=%.1f cursor_us=%llu cursor_sets=%u\n",
                sample.frame, us(previous), us(now), us(now - previous),
                (unsigned long long)((cpu - sample.cpu) / 1000), us(wait_ticks),
                us(p[SM_INPUT]), us(p[SM_UPDATE]), us(p[SM_RENDER]), us(p[SM_JOIN]),
                us(p[SM_POST]), us(p[SM_PRESENT]), us(p[SM_OTHER]), us(p[SM_DRAW]),
                us(p[SM_FINISH]), sm_gate_retries, sm_gate_fps,
                us(sm_cursor_ticks), sm_cursor_sets);
    }
    memset(sample.total, 0, sizeof(sample.total));
    sm_gate_retries = sm_cursor_sets = 0;
    sm_cursor_ticks = 0;
    sample.cpu = cpu;
}

void sm_phase_resume(void) {
    transition(sample.resume, mach_absolute_time());
}

// Direct3D source compilation is distinct from DXMT library and pipeline work.
extern void sm_original_compile(CPU *);
void I_d3dcompiler_47_dll_D3DCompile(CPU *c) {
    if (!sm_diag) { sm_original_compile(c); return; }
    uint64_t begin = mach_absolute_time();
    sm_original_compile(c);
    uint64_t end = mach_absolute_time();
    fprintf(stderr,"[shader] kind=hlsl start_us=%llu end_us=%llu duration_us=%llu ok=%d\n",
            us(begin), us(end), us(end-begin), (int32_t)c->rax >= 0);
}
