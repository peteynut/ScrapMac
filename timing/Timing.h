// Included only by the local copy of DXMT's Objective-C Metal bridge.
#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#include <mach/mach_time.h>
#include <os/lock.h>
#include <stdatomic.h>

static bool sm_diag_enabled, sm_timing_enabled;
static mach_timebase_info_data_t sm_timebase;
static dispatch_queue_t sm_diag_log;

__attribute__((constructor)) static void sm_timing_options(void) {
    const char *flag = getenv("SM_DIAG");
    sm_diag_enabled = flag && !strcmp(flag, "1");
    flag = getenv("SM_TIMING");
    sm_timing_enabled = flag && !strcmp(flag, "1");
    if (sm_diag_enabled) {
        mach_timebase_info(&sm_timebase);
        sm_diag_log = dispatch_queue_create("local.scrapmac.metal-diagnostics", DISPATCH_QUEUE_SERIAL);
    }
}

// Metal's GPU and presentation timestamps use the same uptime clock in seconds.
static inline uint64_t sm_diag_now(void) {
    return (__uint128_t)mach_absolute_time() * sm_timebase.numer / (1000ull * sm_timebase.denom);
}

static void sm_diag_shader(const char *kind, uint64_t start, bool ok) {
    uint64_t end = sm_diag_now();
    dispatch_async(sm_diag_log, ^{
        fprintf(stderr, "[shader] kind=%s start_us=%llu end_us=%llu duration_us=%llu ok=%d\n",
                kind, start, end, end - start, ok);
    });
}

enum { SMTimingSamples = 480 };
typedef struct {
    double previous, milliseconds[SMTimingSamples];
    unsigned count, dropped;
} SMTimingWindow;

static int sm_timing_compare(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

// Called only once per complete window. Sorting and stderr I/O run off
// the render and presentation threads. Percentiles use nearest ranks.
static void sm_timing_report(SMTimingWindow window) {
    double *ms = window.milliseconds, total = 0;
    for (unsigned i = 0; i < SMTimingSamples; ++i)
        total += ms[i];
    qsort(ms, SMTimingSamples, sizeof *ms, sm_timing_compare);
    fprintf(stderr, "[timing] %.1f FPS | median %.2f ms | p95 %.2f ms | p99 %.2f ms | dropped %u\n",
            1000 * SMTimingSamples / total,
            (ms[SMTimingSamples / 2 - 1] + ms[SMTimingSamples / 2]) / 2,
            ms[(95 * SMTimingSamples + 99) / 100 - 1], ms[(99 * SMTimingSamples + 99) / 100 - 1],
            window.dropped);
}

__attribute__((noinline)) static void sm_timing_enqueue(SMTimingWindow snapshot) {
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        sm_timing_report(snapshot);
    });
}

// Even epochs are inactive. A transition invalidates in-flight callbacks
// and the interval across the pause, without trimming real gameplay stalls.
static atomic_uint sm_timing_epoch;
static void sm_timing_active(bool active) {
    unsigned epoch = atomic_load(&sm_timing_epoch);
    if ((epoch & 1u) != (unsigned)active)
        atomic_store(&sm_timing_epoch, epoch + 1);
}

static void sm_timing_visibility(void) {
    sm_timing_active(NSApp.isActive && (NSApp.occlusionState & NSApplicationOcclusionStateVisible));
}

static void sm_timing_start(void) {
    // The game loads the bridge for the lifetime of its process. Subscribe
    // once on the main queue so no Metal thread has to query AppKit.
    NSNotificationCenter *app = NSNotificationCenter.defaultCenter;
    for (NSString *name in @[ NSApplicationDidBecomeActiveNotification,
                              NSApplicationDidResignActiveNotification,
                              NSApplicationDidChangeOcclusionStateNotification ]) {
        [app addObserverForName:name object:NSApp queue:NSOperationQueue.mainQueue
                     usingBlock:^(NSNotification *note) { sm_timing_visibility(); }];
    }
    NSNotificationCenter *workspace = NSWorkspace.sharedWorkspace.notificationCenter;
    [workspace addObserverForName:NSWorkspaceWillSleepNotification object:nil queue:NSOperationQueue.mainQueue
                       usingBlock:^(NSNotification *note) { sm_timing_active(false); }];
    [workspace addObserverForName:NSWorkspaceDidWakeNotification object:nil queue:NSOperationQueue.mainQueue
                       usingBlock:^(NSNotification *note) { sm_timing_visibility(); }];
    sm_timing_visibility();
}

static double sm_timing_sample(unsigned epoch, uintptr_t layer, double time) {
    static os_unfair_lock lock = OS_UNFAIR_LOCK_INIT;
    static unsigned session;
    static uintptr_t source;
    static SMTimingWindow window;
    double previous = 0;
    os_unfair_lock_lock(&lock);
    if ((epoch & 1u) && epoch == atomic_load(&sm_timing_epoch)) {
        if (session != epoch || source != layer) {
            session = epoch;
            source = layer;
            window.previous = 0;
            window.count = window.dropped = 0;
        }
        if (time == 0) {
            // A skipped drawable has no presentation timestamp.
            if (window.previous)
                ++window.dropped;
        } else if (time > window.previous) {
            previous = window.previous;
            if (window.previous && sm_timing_enabled) {
                window.milliseconds[window.count++] = (time - window.previous) * 1000;
                if (window.count == SMTimingSamples) {
                    sm_timing_enqueue(window);
                    window.count = window.dropped = 0;
                }
            }
            window.previous = time;
        }
    }
    os_unfair_lock_unlock(&lock);
    return previous;
}

// Completion and presentation may arrive in either order. Each handler
// owns its fields. The last one sees both via the atomic exchange and sends
// a compact record to the diagnostics queue, without retaining the drawable.
typedef struct {
    uint64_t id_number, submit, start, end, previous, displayed;
    atomic_bool ready;
} SMDiagPresent;

static void sm_diag_complete(SMDiagPresent *p) {
    if (!atomic_exchange(&p->ready, true))
        return;
    uint64_t start = p->start, end = p->end, submit = p->submit, number = p->id_number;
    uint64_t prior = p->previous, shown = p->displayed;
    if (prior && shown > prior) {
        dispatch_async(sm_diag_log, ^{
            fprintf(stderr, "[frame] start_us=%llu end_us=%llu duration_us=%llu drawable=%llu "
                    "submit_us=%llu gpu_start_us=%llu gpu_end_us=%llu\n",
                    prior, shown, shown - prior, number, submit, start, end);
        });
    }
}

static void sm_diag_observe(id<CAMetalDrawable> drawable, id<MTLCommandBuffer> command, unsigned epoch) {
    __block SMDiagPresent record = { .id_number = drawable.drawableID, .submit = sm_diag_now() };
    [command addCompletedHandler:^(id<MTLCommandBuffer> buffer) {
        record.start = (uint64_t)(buffer.GPUStartTime * 1e6);
        record.end = (uint64_t)(buffer.GPUEndTime * 1e6);
        sm_diag_complete(&record);
    }];
    [drawable addPresentedHandler:^(id<MTLDrawable> frame) {
        double time = frame.presentedTime;
        double prior = sm_timing_sample(epoch, (uintptr_t)((id<CAMetalDrawable>)frame).layer, time);
        record.previous = (uint64_t)(prior * 1e6);
        record.displayed = (uint64_t)(time * 1e6);
        sm_diag_complete(&record);
    }];
}

static inline void sm_timing_observe(id<CAMetalDrawable> drawable, id<MTLCommandBuffer> command) {
    if (!sm_timing_enabled && !sm_diag_enabled)
        return;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        dispatch_async(dispatch_get_main_queue(), ^{ sm_timing_start(); });
    });
    unsigned epoch = atomic_load(&sm_timing_epoch);
    if (epoch & 1u) {
        if (sm_diag_enabled) {
            sm_diag_observe(drawable, command, epoch);
            return;
        }
        [drawable addPresentedHandler:^(id<MTLDrawable> frame) {
            sm_timing_sample(epoch, (uintptr_t)((id<CAMetalDrawable>)frame).layer, frame.presentedTime);
        }];
    }
}
