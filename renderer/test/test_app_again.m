// SPDX-License-Identifier: MIT
// The renderer crashes while the app runs (windfall #66): the app gets another one with its pipelines, buffers, textures, views and
// samplers, and only the command buffer that was running fails. Needs the app plug-in's device, so name the program like one of
// `windfall apps`, for example Godot.
// clang -O2 -fobjc-arc -framework Metal -framework Foundation -framework CoreGraphics test_app_again.m -o Godot
#import <Metal/Metal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static NSString *const source =
    @"#include <metal_stdlib>\nusing namespace metal;\n"
     "struct V { float4 at [[position]]; float2 uv; };"
     "vertex V corner(uint i [[vertex_id]]) { float2 p = float2(i & 1 ? 3 : -1, i & 2 ? 3 : -1); return {float4(p, 0, 1), p * 0.5 + 0.5}; }"
     "fragment float4 sampled(V v [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]], constant float &k [[buffer(0)]]) {"
     " return t.sample(s, v.uv) * k; }"
     "fragment float4 another(V v [[stage_in]]) { return float4(0.25, 0.5, 0.75, 1); }"
     "kernel void add(device uint *b [[buffer(0)]], uint i [[thread_position_in_grid]]) { b[i] += i; }";
static id<MTLDevice> d;
static id<MTLCommandQueue> q;
static id<MTLLibrary> l;
static int failed;
static void say(int ok, const char *what) { failed += !ok; printf("%s %s\n", ok ? "PASS" : "FAIL", what); }
static void crash_next(void) { setenv("WINDFALL_APP_CRASH", "next", 1); }
static int crashed(void) { return !strcmp(getenv("WINDFALL_APP_CRASH"), "done"); }

static id<MTLRenderPipelineState> pipeline(NSString *fragment) {
    NSError *e = nil;
    MTLRenderPipelineDescriptor *p = [MTLRenderPipelineDescriptor new];
    p.vertexFunction = [l newFunctionWithName:@"corner"];
    p.fragmentFunction = [l newFunctionWithName:fragment];
    p.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
    id<MTLRenderPipelineState> s = [d newRenderPipelineStateWithDescriptor:p error:&e];
    if (!s) printf("no pipeline: %s\n", e.description.UTF8String);
    return s;
}
static id<MTLTexture> texture(MTLTextureUsage usage) {
    MTLTextureDescriptor *t = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:16 height:16 mipmapped:NO];
    t.usage = usage;
    t.storageMode = MTLStorageModeShared;
    return [d newTextureWithDescriptor:t];
}
static id<MTLRenderPipelineState> draws;
static id<MTLComputePipelineState> adds;
static id<MTLTexture> to, from, swapped;
static id<MTLSamplerState> sampler;
static id<MTLBuffer> factor, sums;
static uint32_t rounds; /* of `adds` that were done */

static void fill(void) {
    uint8_t p[16 * 16 * 4];
    for (int i = 0; i < 256; i++) p[4 * i] = 200, p[4 * i + 1] = 100, p[4 * i + 2] = 50, p[4 * i + 3] = 255;
    [from replaceRegion:MTLRegionMake2D(0, 0, 16, 16) mipmapLevel:0 withBytes:p bytesPerRow:64];
}
/* One frame: 1 if it is right, 0 if it is wrong, -1 if the command buffer failed */
static int frame(id<MTLRenderPipelineState> p, uint32_t want) {
    MTLRenderPassDescriptor *r = [MTLRenderPassDescriptor renderPassDescriptor];
    r.colorAttachments[0].texture = to;
    r.colorAttachments[0].loadAction = MTLLoadActionClear;
    id<MTLCommandBuffer> c = [q commandBuffer];
    id<MTLRenderCommandEncoder> e = [c renderCommandEncoderWithDescriptor:r];
    [e setRenderPipelineState:p];
    [e setFragmentTexture:swapped atIndex:0];
    [e setFragmentSamplerState:sampler atIndex:0];
    [e setFragmentBuffer:factor offset:0 atIndex:0];
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [e endEncoding];
    id<MTLComputeCommandEncoder> k = [c computeCommandEncoder];
    [k setComputePipelineState:adds];
    [k setBuffer:sums offset:0 atIndex:0];
    [k dispatchThreads:MTLSizeMake(1000, 1, 1) threadsPerThreadgroup:MTLSizeMake(32, 1, 1)];
    [k endEncoding];
    [c commit];
    [c waitUntilCompleted];
    if (c.status != MTLCommandBufferStatusCompleted) return -1;
    rounds++;
    uint32_t texel = 0;
    [to getBytes:&texel bytesPerRow:64 fromRegion:MTLRegionMake2D(9, 9, 1, 1) mipmapLevel:0];
    const uint32_t *b = sums.contents;
    const int right = texel == want && b[1] == rounds && b[999] == 999 * rounds;
    if (!right) printf("  texel %08x, not %08x; sums %u %u after %u rounds\n", texel, want, b[1], b[999], rounds);
    return right;
}
#define SAMPLED 0xff643219u /* (200, 100, 50) halved, with red and blue swapped */
#define ANOTHER 0xffbf8040u

int main(void) {
    setenv("WINDFALL_APP_CRASH", "", 1);
    for (id<MTLDevice> x in MTLCopyAllDevices()) if (!d || ![x.name hasPrefix:@"Apple"]) d = x;
    printf("%s\n", d.name.UTF8String);
    NSError *e = nil;
    q = [d newCommandQueue];
    l = [d newLibraryWithSource:source options:nil error:&e];
    if (!l) return printf("no library: %s\n", e.description.UTF8String), 1;
    draws = pipeline(@"sampled");
    adds = [d newComputePipelineStateWithFunction:[l newFunctionWithName:@"add"] error:&e];
    to = texture(MTLTextureUsageRenderTarget);
    from = texture(MTLTextureUsageShaderRead | MTLTextureUsagePixelFormatView);
    swapped = [from newTextureViewWithPixelFormat:MTLPixelFormatRGBA8Unorm textureType:MTLTextureType2D levels:NSMakeRange(0, 1)
                                           slices:NSMakeRange(0, 1) swizzle:MTLTextureSwizzleChannelsMake(MTLTextureSwizzleBlue,
                                           MTLTextureSwizzleGreen, MTLTextureSwizzleRed, MTLTextureSwizzleAlpha)];
    sampler = [d newSamplerStateWithDescriptor:[MTLSamplerDescriptor new]];
    const float half = 0.5f;
    factor = [d newBufferWithBytes:&half length:256 options:MTLResourceStorageModeShared];
    sums = [d newBufferWithLength:4000 options:MTLResourceStorageModeShared];
    /* alpha is halved, too */
    const uint32_t want = (SAMPLED & 0xffffff) | 0x80000000u;
    fill();
    say(draws && adds && frame(draws, want) == 1, "before");

    crash_next();
    const int during = frame(draws, want);
    if (!crashed()) return printf("SKIP: not the app plug-in's device, or one from before this test\n"), 0;
    say(during == -1, "a command buffer during which the renderer crashed: failed");
    fill(); /* its texels were only in the renderer */
    int right = 0;
    for (int i = 0; i < 20; i++) right += frame(draws, want) == 1;
    say(right == 20, "... and the next ones are right, with the objects from before");

    crash_next();
    id<MTLRenderPipelineState> second = pipeline(@"another");
    say(second != nil && crashed(), "a pipeline during which the renderer crashed: made by the next one");
    say(second && frame(second, ANOTHER) == 1, "... and draws");

    crash_next();
    fill();
    say(crashed() && frame(draws, want) == 1, "texels during which the renderer crashed: written by the next one");

    crash_next();
    const int last = frame(draws, want);
    const double began = CFAbsoluteTimeGetCurrent();
    int gone = 0;
    for (int i = 0; i < 5; i++) gone += frame(draws, want) == -1;
    say(last == -1 && gone == 5 && CFAbsoluteTimeGetCurrent() - began < 2, "the fourth crash in a minute: command buffers fail from then on, at once");
    printf("%s\n", failed ? "FAILED" : "all pass");
    return failed != 0;
}
