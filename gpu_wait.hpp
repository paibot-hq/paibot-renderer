#pragma once
#import <Metal/Metal.h>
#include <chrono>
#include <cstdio>
#include <unistd.h>

static double clockNow() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// The longest wait for one command buffer. A 4K --smooth band takes well under
// a second, so reaching this means the GPU has stopped responding.
constexpr double gpuTimeout=30;

struct Pending {
    id<MTLCommandBuffer> cmd;
    dispatch_semaphore_t done;
};
static Pending submit(id<MTLCommandBuffer> cmd) {
    auto done=dispatch_semaphore_create(0);
    [cmd addCompletedHandler:^(id<MTLCommandBuffer>){dispatch_semaphore_signal(done);}];
    [cmd commit];
    return {cmd,done};
}

// Wait for a job. Reports a timeout or a GPU error and returns false.
static bool settled(const Pending& job, NSString* what) {
    double start=clockNow();
    bool late=dispatch_semaphore_wait(job.done,dispatch_time(DISPATCH_TIME_NOW,int64_t(gpuTimeout*NSEC_PER_SEC)));
    if (!late && job.cmd.status==MTLCommandBufferStatusCompleted) return true;
    NSError *err=job.cmd.error;
    auto detail=err ? [NSString stringWithFormat:@"%@ (%@ %ld)",err.localizedDescription,err.domain,long(err.code)] : @"none reported";
    fprintf(stderr,"GPU %s: %s, waited %.2f s, status %lu, Metal error: %s\n",late?"timeout":"error",
        what.UTF8String,clockNow()-start,(unsigned long)job.cmd.status,detail.UTF8String);
    return false;
}

// _exit skips the atexit handlers and destructors, which could block on a stalled GPU.
static void finish(const Pending& job, NSString* what, int code = 1) {
    if (!settled(job,what)) _exit(code);
}
