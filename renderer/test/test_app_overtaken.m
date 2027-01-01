// SPDX-License-Identifier: MIT
// A command buffer waits for an event of the app's, and one that another queue commits later draws a picture into the same IOSurface
// meanwhile. The event comes while that one runs. Then both are at work, and the picture must still be there when they are done.
// clang -O2 -fobjc-arc -framework Metal -framework Foundation -framework IOSurface test_app_overtaken.m -o overtaken
// ./overtaken [TRIES [WIDTH HEIGHT]]
#import <Foundation/Foundation.h>
#import <IOSurface/IOSurface.h>
#import <Metal/Metal.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

static unsigned W = 1920, H = 1080;
static id<MTLDevice> d;

static double ms(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1e6; }
static id<MTLTexture> texture(IOSurfaceRef s) {
    MTLTextureDescriptor *t = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:W height:H mipmapped:NO];
    t.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    t.storageMode = MTLStorageModeShared;
    return [d newTextureWithDescriptor:t iosurface:s plane:0];
}
static void clear(id<MTLCommandBuffer> c, id<MTLTexture> t, uint32_t bgra) {
    MTLRenderPassDescriptor *r = [MTLRenderPassDescriptor renderPassDescriptor];
    r.colorAttachments[0].texture = t;
    r.colorAttachments[0].loadAction = MTLLoadActionClear;
    r.colorAttachments[0].storeAction = MTLStoreActionStore;
    r.colorAttachments[0].clearColor = MTLClearColorMake((bgra >> 16 & 255) / 255.0, (bgra >> 8 & 255) / 255.0, (bgra & 255) / 255.0, 1);
    [[c renderCommandEncoderWithDescriptor:r] endEncoding];
}
/* one texel between the surface's first one and a buffer */
static void copy(id<MTLCommandBuffer> c, id<MTLTexture> t, id<MTLBuffer> b, int in) {
    const MTLSize one = MTLSizeMake(1, 1, 1);
    id<MTLBlitCommandEncoder> e = [c blitCommandEncoder];
    if (in) [e copyFromBuffer:b sourceOffset:0 sourceBytesPerRow:256 sourceBytesPerImage:256 sourceSize:one toTexture:t destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
    else [e copyFromTexture:t sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:one toBuffer:b destinationOffset:0 destinationBytesPerRow:256 destinationBytesPerImage:256];
    [e endEncoding];
}
static uint32_t last(IOSurfaceRef s) {
    IOSurfaceLock(s, kIOSurfaceLockReadOnly, NULL);
    const uint32_t v = *(const uint32_t *)((const uint8_t *)IOSurfaceGetBaseAddress(s) + (H - 1) * IOSurfaceGetBytesPerRow(s) + (W - 1) * 4);
    IOSurfaceUnlock(s, kIOSurfaceLockReadOnly, NULL);
    return v;
}

int main(int argc, char **argv) { @autoreleasepool {
    setvbuf(stdout, NULL, _IOLBF, 0);
    const int tries = argc > 1 ? atoi(argv[1]) : 100;
    if (argc > 3) W = (unsigned)atoi(argv[2]), H = (unsigned)atoi(argv[3]);
    d = MTLCreateSystemDefaultDevice();
    printf("%s, %ux%u\n", d.name.UTF8String, W, H);
    id<MTLCommandQueue> q1 = [d newCommandQueue], q2 = [d newCommandQueue];
    id<MTLBuffer> texel = [d newBufferWithLength:256 options:MTLResourceStorageModeShared];
    IOSurfaceRef s = IOSurfaceCreate((__bridge CFDictionaryRef) @{(id)kIOSurfaceWidth: @(W), (id)kIOSurfaceHeight: @(H),
        (id)kIOSurfaceBytesPerElement: @4, (id)kIOSurfacePixelFormat: @((uint32_t)'BGRA')});
    id<MTLTexture> t = texture(s), again = texture(s);
    uint32_t color = 0xff100000u;
    double each = 0; /* how long the picture takes, in ms */
    for (int i = 0; i < 12; i++) {
        id<MTLCommandBuffer> a = [q1 commandBuffer];
        clear(a, t, ++color);
        const double from = ms();
        [a commit], [a waitUntilCompleted];
        if (i >= 2) each += (ms() - from) / 10;
    }
    static const char *const names[] = {"reads the same texture", "reads another texture over the surface", "changes one texel of the same texture", "changes one texel of another texture over the surface"};
    int failed = 0;
    for (int kind = 0; kind < 4; kind++) {
        id<MTLSharedEvent> e = [d newSharedEvent];
        int lost = 0;
        for (int i = 1; i <= tries; i++) @autoreleasepool {
            const uint32_t want = ++color;
            id<MTLCommandBuffer> a = [q1 commandBuffer], b = [q2 commandBuffer];
            [b encodeWaitForEvent:e value:(uint64_t)i];
            copy(b, kind & 1 ? again : t, texel, kind >= 2);
            clear(a, t, want);
            [b commit];
            usleep(25000); /* its queue waits by now */
            const double from = ms(), at = from + each * 1.2 * (i % 25) / 25; /* another moment each time */
            [a commit];
            while (ms() < at) { }
            e.signaledValue = (uint64_t)i;
            [a waitUntilCompleted], [b waitUntilCompleted];
            lost += last(s) != want;
        }
        printf("%s the one that waited %s: %d of %d pictures lost\n", lost ? "FAIL" : "PASS", names[kind], lost, tries);
        failed |= lost;
    }
    CFRelease(s);
    return failed != 0;
} }
