// SPDX-License-Identifier: MIT
// A command buffer waits for another queue's event: once it is done (completed, its own signal, a presented drawable, a scheduled
// handler, or a third queue's work behind its signal), or it or its queue's next one reads the surface,
// also through a buffer over its memory, the first one's picture must be in its IOSurface, and stay there. The kernel only takes time.
// clang -O2 -fobjc-arc -framework Metal -framework Foundation -framework IOSurface -framework CoreGraphics test_app_event_results.m -o event_results
// ./event_results [ITERATIONS [WIDTH HEIGHT]]
#import <Foundation/Foundation.h>
#import <IOSurface/IOSurface.h>
#import <Metal/Metal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

enum { TRIES = 20 };
static unsigned W = 1920, H = 1080;
static uint32_t iters = 1000000;
static id<MTLDevice> d;
static id<MTLComputePipelineState> slow, pick;
static id<MTLBuffer> hidden;

/* the picture's first and last texel: 0 if both are right */
static int wrong(IOSurfaceRef s, uint32_t want) {
    IOSurfaceLock(s, kIOSurfaceLockReadOnly, NULL);
    const uint8_t *p = IOSurfaceGetBaseAddress(s);
    const uint32_t first = *(const uint32_t *)p, last = *(const uint32_t *)(p + (H - 1) * IOSurfaceGetBytesPerRow(s) + (W - 1) * 4);
    IOSurfaceUnlock(s, kIOSurfaceLockReadOnly, NULL);
    return first != want || last != want;
}
static id<MTLTexture> texture(IOSurfaceRef s, unsigned w, unsigned h) {
    MTLTextureDescriptor *t = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:w height:h mipmapped:NO];
    t.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    t.storageMode = s ? MTLStorageModeShared : MTLStorageModePrivate;
    return s ? [d newTextureWithDescriptor:t iosurface:s plane:0] : [d newTextureWithDescriptor:t];
}
static void clear(id<MTLCommandBuffer> c, id<MTLTexture> t, uint32_t bgra) {
    MTLRenderPassDescriptor *r = [MTLRenderPassDescriptor renderPassDescriptor];
    r.colorAttachments[0].texture = t;
    r.colorAttachments[0].loadAction = MTLLoadActionClear;
    r.colorAttachments[0].storeAction = MTLStoreActionStore;
    r.colorAttachments[0].clearColor = MTLClearColorMake((bgra >> 16 & 255) / 255.0, (bgra >> 8 & 255) / 255.0, (bgra & 255) / 255.0, 1);
    [[c renderCommandEncoderWithDescriptor:r] endEncoding];
}
/* the same two texels as `pick`, from the surface's memory */
static void raw(id<MTLCommandBuffer> c, id<MTLComputePipelineState> p, id<MTLBuffer> b, id<MTLBuffer> memory, uint32_t last) {
    id<MTLComputeCommandEncoder> e = [c computeCommandEncoder];
    [e setComputePipelineState:p];
    [e setBuffer:b offset:0 atIndex:0];
    [e setBuffer:memory offset:0 atIndex:1];
    [e setBytes:&last length:sizeof last atIndex:2];
    [e dispatchThreadgroups:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
    [e endEncoding];
}
static void compute(id<MTLCommandBuffer> c, id<MTLComputePipelineState> p, id<MTLBuffer> b, id<MTLTexture> t, uint32_t n) {
    id<MTLComputeCommandEncoder> e = [c computeCommandEncoder];
    [e setComputePipelineState:p];
    [e setBuffer:b offset:0 atIndex:0];
    t ? [e setTexture:t atIndex:0] : [e setBytes:&n length:sizeof n atIndex:1];
    [e dispatchThreadgroups:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
    [e endEncoding];
}

@interface Shown : NSObject <MTLDrawable> { @public void (^_look)(void); } @end
@implementation Shown
- (void)present { _look(); }
- (void)presentAtTime:(CFTimeInterval)t { (void)t; [self present]; }
- (void)presentAfterMinimumDuration:(CFTimeInterval)t { (void)t; [self present]; }
- (void)addPresentedHandler:(MTLDrawablePresentedHandler)b { (void)b; }
- (void)addPresentScheduledHandler:(id)b { ((void (^)(id))b)(self); } /* Apple's -presentDrawable: asks for this one, and presents then */
- (CFTimeInterval)presentedTime { return 0; }
- (NSUInteger)drawableID { return 0; }
@end

int main(int argc, char **argv) { @autoreleasepool {
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc > 1) iters = (uint32_t)strtoul(argv[1], NULL, 0);
    if (argc > 3) W = (unsigned)atoi(argv[2]), H = (unsigned)atoi(argv[3]);
    d = MTLCreateSystemDefaultDevice();
    printf("%s, %ux%u\n", d.name.UTF8String, W, H);
    NSError *err = nil;
    id<MTLLibrary> l = [d newLibraryWithSource:@"#include <metal_stdlib>\nusing namespace metal;\n"
        "kernel void slow(device uint *b [[buffer(0)]], constant uint &n [[buffer(1)]]) { uint x = b[0]; for (uint k = 0; k < n; k++) x = x * 1664525u + 1013904223u; b[0] = x; }\n"
        "kernel void raw(device uint *b [[buffer(0)]], device const uint *s [[buffer(1)]], constant uint &last [[buffer(2)]]) { b[0] = s[0]; b[1] = s[last]; }\n"
        "kernel void pick(device uint *b [[buffer(0)]], texture2d<float, access::read> t [[texture(0)]]) {\n"
        "    b[0] = pack_float_to_unorm4x8(t.read(uint2(0, 0)).bgra); b[1] = pack_float_to_unorm4x8(t.read(uint2(t.get_width() - 1, t.get_height() - 1)).bgra); }\n" options:nil error:&err];
    if (!l) { printf("FAIL %s\n", err.description.UTF8String); return 1; }
    slow = [d newComputePipelineStateWithFunction:[l newFunctionWithName:@"slow"] error:&err];
    pick = [d newComputePipelineStateWithFunction:[l newFunctionWithName:@"pick"] error:&err];
    id<MTLComputePipelineState> words = [d newComputePipelineStateWithFunction:[l newFunctionWithName:@"raw"] error:&err];
    if (!slow || !pick || !words) { printf("FAIL %s\n", err.description.UTF8String); return 1; }
    id<MTLCommandQueue> q1 = [d newCommandQueue], q2 = [d newCommandQueue], q3 = [d newCommandQueue];
    hidden = [d newBufferWithLength:256 options:MTLResourceStorageModePrivate];
    id<MTLBuffer> seen = [d newBufferWithLength:256 options:MTLResourceStorageModeShared];
    IOSurfaceRef s = IOSurfaceCreate((__bridge CFDictionaryRef) @{(id)kIOSurfaceWidth: @(W), (id)kIOSurfaceHeight: @(H),
        (id)kIOSurfaceBytesPerElement: @4, (id)kIOSurfacePixelFormat: @((uint32_t)'BGRA')});
    id<MTLTexture> t = texture(s, W, H), again = texture(s, W, H), other = texture(NULL, 64, 64);
    id<MTLBuffer> memory = [d newBufferWithBytesNoCopy:IOSurfaceGetBaseAddress(s) length:IOSurfaceGetAllocSize(s) options:MTLResourceStorageModeShared deallocator:nil];
    if (!memory) { printf("FAIL no buffer over a surface\n"); return 1; }
    const uint32_t last = (uint32_t)((H - 1) * IOSurfaceGetBytesPerRow(s) / 4 + W - 1);
    static const char *const names[] = {"is completed", "signals its own event", "presents a drawable", "calls its scheduled handler", "lets a third queue read the surface",
                                        "lets its queue's next command buffer read the surface",
                                        "reads the surface's memory", "lets its queue's next command buffer read the surface's memory"};
    int failed = 0;
    uint32_t color = 0xff100000u;
    for (int draws = 0; draws < 2; draws++) for (int kind = 0; kind < 8; kind++) {
        id<MTLSharedEvent> e1 = [d newSharedEvent], e2 = [d newSharedEvent];
        int bad = 0, unheard = 0, lost = 0;
        for (uint32_t r = 1; r <= TRIES; r++) @autoreleasepool {
            const uint32_t want = ++color;
            __block _Atomic int found = -1; /* 0: the new picture was there, 1: it was not */
            void (^look)(void) = ^{ atomic_store(&found, wrong(s, want)); };
            id<MTLCommandBuffer> a = [q1 commandBuffer], b = [q2 commandBuffer], c = nil;
            compute(a, slow, hidden, nil, iters), clear(a, t, want), [a encodeSignalEvent:e1 value:r];
#ifndef NO_WAIT /* with it every case has to fail, on any Metal */
            [b encodeWaitForEvent:e1 value:r];
#endif
            if (kind >= 6) ((uint32_t *)seen.contents)[0] = ((uint32_t *)seen.contents)[1] = 0;
            if (kind == 6) raw(c = b, words, seen, memory, last);
            if (draws) clear(b, other, 0xff000000u | r);
            if (kind == 1 || kind == 4) [b encodeSignalEvent:e2 value:r];
            if (kind == 2) { Shown *sh = [Shown new]; sh->_look = look; [b presentDrawable:sh]; }
            if (kind == 3) [b addScheduledHandler:^(id<MTLCommandBuffer> x) { (void)x; look(); }];
            if (kind == 4) {
                ((uint32_t *)seen.contents)[0] = ((uint32_t *)seen.contents)[1] = 0;
                c = [q3 commandBuffer];
                [c encodeWaitForEvent:e2 value:r];
                compute(c, pick, seen, again, 0);
                [c commit];
            }
            [b commit];
            if (kind == 5) { /* without an event of its own, and committed before the picture's */
                ((uint32_t *)seen.contents)[0] = ((uint32_t *)seen.contents)[1] = 0;
                compute(c = [q2 commandBuffer], pick, seen, again, 0);
                [c commit];
            }
            if (kind == 7) raw(c = [q2 commandBuffer], words, seen, memory, last), [c commit];
            [a commit];
            if (kind == 1) { [e2 waitUntilSignaledValue:r timeoutMS:20000]; look(); }
            [b waitUntilCompleted];
            if (kind == 0) look();
            if (kind >= 4) { [c waitUntilCompleted]; const uint32_t *p = seen.contents; atomic_store(&found, p[0] != want || p[1] != want); }
            for (int ms = 0; ms < 5000 && atomic_load(&found) < 0; ms++) usleep(1000);
            unheard += atomic_load(&found) < 0, bad += atomic_load(&found) != 0;
            [a waitUntilCompleted];
            lost += wrong(s, want);
        }
        printf("%s %s, before the picture is there: %d of %d", bad || lost ? "FAIL" : "PASS", names[kind], bad, TRIES);
        printf("%s", draws ? " (draws elsewhere)" : kind == 6 ? " (only that)" : " (empty)");
        if (lost) printf(", %d times it never came or was lost", lost);
        unheard ? printf(", %d never\n", unheard) : printf("\n");
        failed |= bad || lost;
    }
    CFRelease(s);
    return failed != 0;
} }
