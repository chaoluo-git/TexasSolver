// macOS implementation of ActivityGuard (see include/runtime/activityguard.h).
// Works with and without ARC: the activity token is retained through CFBridgingRetain.
#import <Foundation/Foundation.h>
#include "include/runtime/activityguard.h"

ActivityGuard::ActivityGuard(const char *reason) {
    @autoreleasepool {
        NSString *text = [NSString stringWithUTF8String:(reason != nullptr ? reason : "TexasSolver")];
        // NSActivityUserInitiated includes NSActivityIdleSystemSleepDisabled and opts out of App Nap.
        id<NSObject> token = [[NSProcessInfo processInfo] beginActivityWithOptions:NSActivityUserInitiated
                                                                            reason:text];
        if (token != nil) {
            activity = CFBridgingRetain(token);
        }
    }
}

ActivityGuard::~ActivityGuard() {
    if (activity == nullptr) {
        return;
    }
    @autoreleasepool {
        [[NSProcessInfo processInfo] endActivity:(__bridge id<NSObject>)activity];
        CFRelease(activity);
    }
}
