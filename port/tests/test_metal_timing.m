// Exercise the real Metal callback join with a synthetic command and drawable.
// Neither callback may depend on the other arriving first.
#import "../../timing/Timing.h"
#include <assert.h>

@interface DiagnosticFrame : NSObject
@property(nonatomic, copy) void (^shown)(id<MTLDrawable>);
@property(nonatomic, copy) void (^finished)(id<MTLCommandBuffer>);
@property(nonatomic) double presentedTime;
@end
@implementation DiagnosticFrame
- (void)addPresentedHandler:(void (^)(id<MTLDrawable>))block { self.shown = block; }
- (void)addCompletedHandler:(void (^)(id<MTLCommandBuffer>))block { self.finished = block; }
- (double)GPUStartTime { return self.presentedTime - 0.008; }
- (double)GPUEndTime { return self.presentedTime - 0.005; }
- (NSUInteger)drawableID { return 77; }
- (CAMetalLayer *)layer { return nil; }
@end

int main(void) {
    @autoreleasepool {
        assert(sm_diag_enabled && sm_timing_enabled);
        sm_timing_active(true);
        unsigned epoch = atomic_load(&sm_timing_epoch);
        assert(sm_timing_sample(epoch,0,10.0)==0);
        DiagnosticFrame *frame = [DiagnosticFrame new];
        for (unsigned i = 1; i <= 2; ++i) {
            frame.presentedTime = 10.0 + i * 0.026551;
            sm_diag_observe((id)frame, (id)frame, epoch);
            if (i == 1) {
                frame.shown((id)frame);
                frame.finished((id)frame);
            } else {
                frame.finished((id)frame);
                frame.shown((id)frame);
            }
        }
        sm_timing_active(false);
        assert(sm_timing_sample(epoch,0,10.5)==0);
        sm_timing_active(true);
        assert(sm_timing_sample(atomic_load(&sm_timing_epoch),0,11.0)==0);
        dispatch_sync(sm_diag_log, ^{});
    }
    return 0;
}
