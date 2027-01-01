/*
 * SPDX-License-Identifier: MIT
 * An app that asks its renderer for what lies outside: regions past a texture, rows past a buffer's end, slices, levels and
 * sizes that nothing has. Metal calls that the app's fault and says no more. Here the renderer refuses the command, goes on, and
 * leaves the memory beside the app's buffers alone. Each fault gets a renderer of its own, on llvmpipe, which then has to do
 * ordinary work. Built and run by test_app_copies.sh, where the renderer has the address sanitizer.
 * DON'T run it on a graphics card with a renderer without these checks: what is outside there may be anything's.
 *   test_app_bounds GPUD DIR [NAME]      DIR has add.air, corner.air, plain.air and tile.air; NAME: only faults that begin so
 */
#define ARENA_BYTES (1u << 20)
#include "app_side.h"

enum { ARENA = 1, IN = 10, OUT, SMALL, LAST, UNMADE, ADD = 50, DRAWS, TILES };
enum { PLAIN = 20, SECOND, LEVELS, SLICES, BLOCKS, SAMPLES, DEPTH, DEPTHS, STENCIL, COLOR, CODES, TEXELS, OVER, VIEW };
/* Metal's numbers of pixel formats, and of usages */
enum { RGBA8 = 70, R32 = 55, RGBA32 = 125, BC1 = 130, BC7 = 152, ASTC = 204, D32 = 252, S8 = 253, D32S8 = 260, BGRA10_XR = 552 };
enum { ANY = 0, READ = 1, TARGET = 5, VIEWS = 16 };
#define SIDE 16u
#define BYTES 65536u
/* buffers in the app's memory with some of it on each side; the last one ends where the memory does */
static const uint64_t at[] = {65536, 196608, 327680, ARENA_BYTES - 4096}, size[] = {BYTES, BYTES, 256, 4096};
static uint8_t air[4][65536];
static uint32_t bytes[4], surface;
static uint8_t want[16]; /* what a right request leaves at the beginning of OUT */
static uint8_t beside(uint64_t i) { return (uint8_t)(i * 7 + (i >> 8)); } /* what all memory has before */

static void memory(void) {
    struct ma_arena *a = add(MA_ARENA, sizeof *a);
    a->id = ARENA, a->surface = surface, a->size = ARENA_BYTES;
    for (uint32_t i = 0; i < 4; i++) {
        struct ma_buffer *b = add(MA_BUFFER, sizeof *b);
        b->id = IN + i, b->arena = ARENA, b->offset = at[i], b->size = size[i];
    }
}
static struct ma_texture *texture(uint32_t id, uint32_t format, uint32_t type, uint32_t w, uint32_t h, uint32_t usage) {
    struct ma_texture *t = add(MA_TEXTURE, sizeof *t);
    *t = (struct ma_texture){t->h, id, format, type, w, h, 1, 1, 1, type == 4 ? 4 : 1, usage, 0, 0, 0, 0, 0, 0, 0, 0};
    return t;
}
static struct ma_texture *over(uint32_t id, uint32_t format, uint32_t w, uint32_t h, uint32_t buffer, uint32_t stride,
                               uint64_t offset) {
    struct ma_texture *t = texture(id, format, 2, w, h, TARGET);
    t->mem = buffer, t->stride = stride, t->offset = offset;
    return t;
}
static void view(uint32_t of, uint32_t format, uint32_t type, uint32_t level, uint32_t slice) {
    struct ma_view *v = add(MA_VIEW, sizeof *v);
    *v = (struct ma_view){v->h, VIEW, of, format, level, 1, slice, 1, type};
}
static struct ma_copy *move(uint32_t type, uint32_t src, uint32_t dst, uint32_t w, uint32_t h) {
    struct ma_copy *c = add(type, sizeof *c);
    c->src = src, c->dst = dst, c->size[0] = w, c->size[1] = h, c->size[2] = 1, c->row = 256, c->image = 256ull * h;
    return c;
}
static struct ma_tex_io *texels(uint32_t type, uint32_t id, uint32_t w, uint32_t h, uint32_t stride, uint32_t n) {
    struct ma_tex_io *m = add(type, sizeof *m + n);
    m->tex = id, m->stride = stride, m->size[0] = w, m->size[1] = h, m->size[2] = 1;
    return m;
}
static struct ma_pass *clears(uint32_t id, uint32_t level, uint32_t slice) {
    struct ma_pass *p = add(MA_PASS, sizeof *p);
    p->colors = 1, p->color[0] = (struct ma_target){id, level, slice, 1, {1, 0, 0, 1}};
    return p;
}
static struct ma_dispatch *adds(uint32_t to, uint64_t to_at, uint32_t from, uint64_t from_at) {
    struct ma_dispatch *d = add(MA_DISPATCH, sizeof *d);
    d->pipe = ADD, d->size[0] = d->size[1] = d->size[2] = d->groups[1] = d->groups[2] = 1, d->groups[0] = 4;
    d->s.buf[0] = (struct ma_bind){to, 0, to_at}, d->s.buf[1] = (struct ma_bind){from, 0, from_at};
    return d;
}
static struct ma_draw *draws(uint32_t uniforms) {
    struct ma_draw *d = add(MA_DRAW, sizeof *d);
    d->pipe = DRAWS, d->prim = 3, d->count = 3, d->instances = 1, d->index_type = ~0u, d->line_width = 1;
    d->viewport[2] = d->viewport[3] = SIDE, d->viewport[5] = 1;
    for (int i = 0; i < 4; i++) d->v.buf[i] = d->f.buf[i] = (struct ma_bind){uniforms, 0, 0};
    return d;
}

static void wants(void) { for (uint32_t i = 0; i < 16; i++) want[i] = beside(at[0] + i); } /* IN's first bytes */
/* ---- the faults: what an app says, each after a request that made the textures it needs ---- */
/* copies and writes past a texture's edges */
static void far_origin(void) { move(MA_COPY_BT, IN, PLAIN, 16, 1)->dst_origin[0] = 0xfffffff8u; }
static void far_row(void) { move(MA_COPY_BT, IN, PLAIN, 4, 4)->dst_origin[1] = 1u << 20; }
static void far_out(void) { move(MA_COPY_TB, PLAIN, OUT, 4, 4)->src_origin[1] = 1u << 20; }
static void far_slice(void) { move(MA_COPY_BT, IN, SLICES, 4, 4)->dst_slice = 30000; }
static void far_write(void) { texels(MA_TEX_WRITE, PLAIN, 16, 1, 64, 64)->origin[0] = 0xfffffff8u; }
static void wide_copy(void) { move(MA_COPY_TT, PLAIN, SECOND, SIDE, SIDE)->dst_origin[1] = 1u << 20; }
static void slice_copy(void) { move(MA_COPY_TT, PLAIN, SLICES, SIDE, SIDE)->dst_slice = 4; }
static void stencil_slice(void) {
    struct ma_copy *c = move(MA_COPY_BT, IN, STENCIL, SIDE, SIDE);
    c->dst_slice = 30000, c->value = 2;
}
static void samples_far(void) { move(MA_COPY_TB, SAMPLES, OUT, 8, 1)->src_origin[0] = 0xfffffffcu; }
static void samples_slice(void) { move(MA_COPY_TB, SAMPLES, OUT, 8, 1)->src_slice = 30000; }
static void samples_wide(void) { texels(MA_TEX_WRITE, SAMPLES, 4096, 2, 128, 256); }
/* a copy that Metal doesn't have */
static void samples_color(void) { move(MA_COPY_TT, DEPTHS, COLOR, SIDE, SIDE); }
static void samples_depth(void) { move(MA_COPY_TT, SAMPLES, DEPTH, SIDE, SIDE); }
static void samples_both(void) { move(MA_COPY_TT, SAMPLES, DEPTHS, SIDE, SIDE); }
/* rows past a buffer's end */
static void last_row(void) {
    struct ma_copy *c = move(MA_COPY_BT, LAST, PLAIN, SIDE, 2);
    c->src_offset = 4096 - 8, c->row = 64;
}
static void last_row_out(void) {
    struct ma_copy *c = move(MA_COPY_TB, PLAIN, LAST, SIDE, 2);
    c->dst_offset = 4096 - 8, c->row = 64;
}
static void huge_row(void) {
    struct ma_copy *c = move(MA_COPY_BT, IN, PLAIN, SIDE, SIDE);
    c->src_offset = 16, c->row = 0x1111111111111111;
}
static void huge_image(void) {
    struct ma_copy *c = move(MA_COPY_BT, IN, SLICES, SIDE, SIDE);
    c->size[2] = 4, c->src_offset = 16, c->image = 0x5555555555555555;
}
/* the last row may end where the buffer does */
static void right_last_row(void) {
    move(MA_COPY_BT, IN, PLAIN, SIDE, SIDE), wants();
    move(MA_COPY_TB, PLAIN, LAST, SIDE, SIDE)->dst_offset = 4096 - 15 * 256 - 64;
    struct ma_copy *c = move(MA_COPY_BB, LAST, OUT, 0, 0);
    c->src_offset = 4096 - 15 * 256 - 64, c->bytes = 16;
}
/* clears of what is not there, or can't be cleared */
static void clear_level(void) { clears(PLAIN, 9, 0); }
static void clear_slice(void) { clears(PLAIN, 0, 30000); }
static void clear_layers(void) { clears(SLICES, 0, 1)->layers = 0xffffffffu; }
static void clear_blocks(void) { clears(BLOCKS, 0, 0); }
static void clear_row(void) { texture(VIEW, RGBA8, 9, SIDE, 1, ANY), clears(VIEW, 0, 0); }
static void clear_no_color(void) { view(COLOR, D32, 2, 0, 0), clears(VIEW, 0, 0); }
static void clear_depth_level(void) {
    struct ma_pass *p = clears(PLAIN, 0, 0);
    p->depth = DEPTH, p->clear_depth = 1, p->depth_level = 9;
}
static void clear_color_depth(void) {
    struct ma_pass *p = clears(PLAIN, 0, 0);
    p->depth = COLOR, p->clear_depth = 1;
}
static void beside_depth(void) {
    struct ma_pass *p = clears(PLAIN, 0, 0);
    p->depth = DEPTH, p->depth_slice = 30000;
}
/* only Metal's validation asks for MTLTextureUsageRenderTarget */
static void right_read_only(void) {
    clears(TEXELS, 0, 0), move(MA_COPY_TB, TEXELS, OUT, SIDE, SIDE);
    for (int i = 0; i < 16; i++) want[i] = i % 4 % 3 ? 0 : 255;
}
/* a pass that keeps what is there, over a view of the last slice */
static void right_slice(void) {
    texture(OVER, BGRA10_XR + 2, 3, SIDE, SIDE, TARGET | VIEWS)->layers = 4, view(OVER, BGRA10_XR + 2, 2, 0, 3);
    move(MA_COPY_BT, IN, PLAIN, SIDE, SIDE), clears(VIEW, 0, 0)->color[0].clear = 0;
    move(MA_COPY_TB, PLAIN, OUT, SIDE, SIDE), wants();
}
/* a pass that keeps what is there, and a draw */
static void draw_level(void) {
    view(LEVELS, RGBA8, 2, 4, 0);
    clears(VIEW, 4, 0)->color[0].clear = 0, draws(IN);
}
static void draw_codes(void) { clears(CODES, 0, 30000)->color[0].clear = 0; }
static void tiles(void) {
    struct ma_tile *t = add(MA_TILE, sizeof *t);
    t->pipe = TILES, t->tile[0] = t->tile[1] = t->threads[0] = t->threads[1] = SIDE;
}
static void tile_level(void) { clears(PLAIN, 9, 0)->color[0].clear = 0, tiles(); }
static void tile_slice(void) { clears(PLAIN, 0, 30000)->color[0].clear = 0, tiles(); }
static void draw_stencil(void) {
    texture(OVER, S8, 2, SIDE, SIDE, TARGET);
    struct ma_pass *p = clears(PLAIN, 0, 0);
    p->depth = DEPTH, p->stencil_tex = OVER, p->clear_stencil = 1, p->stencil_slice = 30000;
}
static void draw_depth(void) {
    texture(OVER, S8, 2, SIDE, SIDE, TARGET);
    struct ma_pass *p = clears(PLAIN, 0, 0);
    p->depth = DEPTH, p->stencil_tex = OVER, p->clear_stencil = 1, p->depth_level = 9;
}
/* resolves of what is not there */
static struct ma_resolve *resolves(uint32_t from) {
    struct ma_resolve *r = add(MA_RESOLVE, sizeof *r);
    r->from = from, r->depth = DEPTH;
    return r;
}
static void resolve_slice(void) { resolves(STENCIL)->slice = 30000; }
static void resolve_samples(void) { resolves(DEPTHS)->slice = 30000; }
static void resolve_to_slice(void) { resolves(DEPTHS)->depth_slice = 30000; }
static void resolve_to_level(void) { resolves(DEPTHS)->depth_level = 9; }
/* textures larger than Metal has */
static void slices_16_bits(void) { texture(VIEW, RGBA8, 3, 4, 4, ANY)->layers = 65537, clears(VIEW, 0, 60000); }
/* textures over a buffer: rows shorter than the texels in them, or no buffer any more */
static void no_stride(void) { over(OVER, RGBA8, SIDE, SIDE, LAST, 0, 4096), clears(OVER, 0, 0); }
static void short_stride(void) { over(OVER, RGBA8, 1024, 4, LAST, 16, 4032), clears(OVER, 0, 0); }
static void short_codes(void) { over(OVER, BGRA10_XR + 2, 1024, 4, LAST, 16, 4032), clears(OVER, 0, 0); }
static void short_buffer(void) {
    over(OVER, RGBA8, 4096, 1, LAST, 16, 4032)->type = 9;
    texels(MA_TEX_READ, OVER, 4096, 1, 16384, 0);
}
static void short_blocks(void) {
    over(OVER, ASTC, 1024, 4, LAST, 16, 4032)->usage = READ;
    move(MA_COPY_BT, IN, OVER, 1024, 4)->row = 4096;
}
static void frees(uint32_t id) { struct ma_free *f = add(MA_FREE, sizeof *f); f->id = id; }
static void buffer_gone(void) {
    over(OVER, RGBA8, SIDE, SIDE, IN, 64, 0), frees(IN), frees(OUT), frees(SMALL), frees(LAST), frees(ARENA);
    texels(MA_TEX_READ, OVER, SIDE, SIDE, 64, 0), memory();
}
/* the bytes that come with a write are fewer than it says */
static void write_no_stride(void) {
    texture(VIEW, RGBA8, 2, 4352, 4096, READ);
    texels(MA_TEX_WRITE, VIEW, 4352, 4096, 0, 0);
}
static void write_images(void) {
    texture(VIEW, RGBA8, 7, 256, 256, READ)->depth = 300;
    texels(MA_TEX_WRITE, VIEW, 256, 256, 1024, 1024 * 256)->size[2] = 300;
}
/* buffers that are not there */
static void bind_end(void) { adds(OUT, BYTES, IN, 0); }
static void bind_ends(void) { adds(OUT, 0, IN, BYTES); }
static void nothing(void) { struct ma_buffer *b = add(MA_BUFFER, sizeof *b); b->id = UNMADE, b->arena = ARENA; }
static void nothing_counts(void) {
    nothing(), clears(PLAIN, 0, 0);
    struct ma_visible *v = add(MA_VISIBLE, sizeof *v);
    v->buffer = UNMADE, draws(IN), adds(OUT, 0, UNMADE, 0);
}
static void counts_gone(void) {
    clears(PLAIN, 0, 0);
    struct ma_visible *v = add(MA_VISIBLE, sizeof *v);
    v->buffer = SMALL, draws(IN), frees(SMALL);
    struct ma_buffer *b = add(MA_BUFFER, sizeof *b);
    b->id = SMALL, b->arena = ARENA;
}
/* blocks cut in pieces, or taken for texels */
static void block_cut(void) { move(MA_COPY_BT, IN, BLOCKS, 2, 2); }
static void block_inside(void) {
    struct ma_copy *c = move(MA_COPY_BT, IN, BLOCKS, 4, 2);
    c->dst_origin[1] = 14;
}
static void block_write(void) { texels(MA_TEX_WRITE, BLOCKS, 4, 2, 16, 16)->origin[1] = 14; }
static void block_texel(void) { move(MA_COPY_TT, PLAIN, BLOCKS, SIDE, SIDE); }
static void block_other(void) {
    texture(VIEW, BC1, 2, SIDE, SIDE, READ);
    move(MA_COPY_TT, BLOCKS, VIEW, SIDE, SIDE);
}
static void block_view(void) { view(BLOCKS, RGBA32, 2, 0, 0); }
static void block_line(void) { texture(VIEW, BC1, 0, SIDE, 1, READ), move(MA_COPY_BT, IN, VIEW, SIDE, 1); }
/* one of a large texture is all of a small level */
static void right_blocks(void) {
    texture(OVER, BC7, 2, SIDE, SIDE, READ)->levels = 5, texture(VIEW, RGBA32, 2, 4, 4, READ);
    move(MA_COPY_BT, IN, BLOCKS, 4, 4)->dst_origin[0] = 4, wants();
    struct ma_copy *c = move(MA_COPY_TT, BLOCKS, OVER, 4, 4);
    c->src_origin[0] = 4, c->dst_level = 3;
    move(MA_COPY_TT, OVER, VIEW, 2, 2)->src_level = 3, move(MA_COPY_TB, VIEW, OUT, 1, 1);
}
/* formats of codes: sizes multiplied before anyone looked */
static void codes_far(void) {
    struct ma_tex_io *m = texels(MA_TEX_READ, CODES, SIDE, 1, 64, 0);
    m->origin[0] = 0xfffffff0u;
}
static void codes_no_image(void) {
    struct ma_copy *c = move(MA_COPY_TB, CODES, LAST, SIDE, SIDE);
    c->size[2] = 0, c->row = 0, c->dst_offset = 4090;
}
static void codes_no_row(void) {
    struct ma_copy *c = move(MA_COPY_TB, CODES, LAST, SIDE, SIDE);
    c->row = 0, c->dst_offset = 4090;
}
/* one row needs no stride, and gives the words that came */
static void right_row(void) {
    move(MA_COPY_BT, IN, CODES, SIDE, SIDE), move(MA_COPY_TB, CODES, OUT, SIDE, 1)->row = 0, wants();
}
/* a view of a texture that is gone, whose number another one has now */
static void number_again(void) {
    over(OVER, ASTC, SIDE, SIDE, IN, 64, 0)->usage = READ;
    view(OVER, ASTC, 2, 0, 0), frees(OVER), over(OVER, RGBA8, SIDE, SIDE, OUT, 64, 0);
    move(MA_COPY_BT, IN, VIEW, SIDE, 4)->row = 1ull << 40;
}
/* a function that is no code */
static void no_code(void) {
    struct ma_stitch *s = add(MA_STITCH, sizeof *s + 64);
    s->code_len = 64, snprintf(s->name, sizeof s->name, "none"), memset(s + 1, 0x5a, 64);
}
static void cut_code(void) {
    struct ma_stitch *s = add(MA_STITCH, sizeof *s + 1024);
    s->code_len = 1024, snprintf(s->name, sizeof s->name, "add"), memcpy(s + 1, air[0], 1024);
}

static const struct fault { const char *name, *what; void (*say)(void); int may, right; } faults[] = {
#define F(name, what) {#name, what, name, 0, 0}
#define RIGHT(name, what) {#name, what, name, 0, 1} /* one that only looks like a fault: done, and `want` is there */
#define MAY(name, what) {#name, what, name, 1, 0} /* nothing is left of it to do, or only what is there: done or refused */
    F(far_origin, "a copy to an origin 8 texels before 2^32"),
    F(far_row, "a copy to row 2^20 of 16"),
    F(far_out, "a copy from row 2^20 of 16"),
    F(far_slice, "a copy to slice 30000 of 4"),
    F(far_write, "a write at an origin 8 texels before 2^32"),
    F(wide_copy, "a copy between textures to row 2^20"),
    F(slice_copy, "a copy between textures to slice 4 of 4"),
    F(stencil_slice, "a copy to slice 30000 of a stencil"),
    F(samples_far, "a copy of samples from an origin 4 texels before 2^32"),
    F(samples_slice, "a copy of samples from slice 30000"),
    F(samples_wide, "a write of 4096 texels a row into 16 of 4 samples"),
    F(samples_color, "a copy of 4 samples of depth to a color"),
    F(samples_depth, "a copy of 4 samples of color to a depth"),
    F(samples_both, "the same to 4 samples of depth"),
    F(last_row, "a copy whose rows begin 8 bytes before the buffer's end"),
    F(last_row_out, "a copy into the last 8 bytes of a buffer"),
    F(huge_row, "a copy whose 16 rows end past 2^64, near the first"),
    F(huge_image, "the same with 4 images"),
    RIGHT(right_last_row, "a copy whose last row ends where the buffer does"),
    F(clear_level, "a clear of level 9 of 1"),
    F(clear_slice, "a clear of slice 30000"),
    MAY(clear_layers, "a clear of 2^32 - 1 layers from the second"),
    F(clear_blocks, "a clear of BC7 blocks"),
    F(clear_row, "a clear of a texture buffer"),
    F(clear_no_color, "a clear of a color that is a depth format"),
    F(clear_depth_level, "a clear of level 9 of a depth"),
    F(clear_color_depth, "a clear of a depth that is a color"),
    F(beside_depth, "a clear of a color beside slice 30000 of a depth"),
    F(draw_level, "a draw into level 4 of a view that begins with the last"),
    F(draw_codes, "a pass into slice 30000 of an extended-range texture, which is rounded first"),
    F(tile_level, "a tile function in a pass into level 9 of 1"),
    F(tile_slice, "the same into slice 30000"),
    F(draw_stencil, "a depth in a pass with slice 30000 of a stencil"),
    F(draw_depth, "a stencil in a pass with level 9 of a depth"),
    F(resolve_slice, "a resolve from slice 30000 of a depth"),
    F(resolve_samples, "the same of 4 samples"),
    F(resolve_to_slice, "a resolve into slice 30000"),
    F(resolve_to_level, "a resolve into level 9 of 1"),
    RIGHT(right_read_only, "a clear of a texture made to be read"),
    RIGHT(right_slice, "a pass over a view of the last of 4 slices in an extended-range format"),
    F(slices_16_bits, "a texture of 65537 slices, and a clear of the 60001st"),
    F(no_stride, "a texture over a buffer's end with rows of 0 bytes"),
    F(short_stride, "a texture over a buffer with rows of 16 bytes for 4096"),
    F(short_codes, "the same in an extended-range format"),
    F(short_buffer, "the same for a texture buffer"),
    F(short_blocks, "the same in ASTC"),
    MAY(buffer_gone, "a texture over a buffer whose memory is gone"),
    F(write_no_stride, "a write of 71 MB with 0 bytes a row and none behind it"),
    F(write_images, "a write of 300 planes with the bytes of one"),
    MAY(bind_end, "a kernel writing at a buffer's very end"),
    MAY(bind_ends, "a kernel reading at a buffer's very end"),
    F(nothing_counts, "samples counted into a buffer of 0 bytes"),
    F(counts_gone, "samples counted into a buffer that is gone, and one of 0 bytes with its number"),
    F(block_cut, "a copy of a quarter of a BC7 block"),
    F(block_inside, "a copy of one to where none begins"),
    F(block_write, "a write of one there"),
    F(block_texel, "a copy of RGBA8 texels to BC7 blocks"),
    F(block_other, "a copy of BC7 blocks to BC1, half as large"),
    F(block_view, "a view of BC7 blocks as texels as large"),
    F(block_line, "blocks in a 1D texture"),
    RIGHT(right_blocks, "a copy of a BC7 block to a level of 2x2"),
    F(codes_far, "a read of them from an origin 16 texels before 2^32"),
    MAY(codes_no_image, "a copy of none of their images, near a buffer's end"),
    F(codes_no_row, "a copy of them with rows of 0 bytes, near a buffer's end"),
    RIGHT(right_row, "a copy of one row of them with a stride of 0"),
    MAY(number_again, "a view of a texture whose number is another's now"),
    F(no_code, "a function to stitch that is no code"),
    F(cut_code, "a function to stitch whose code is cut off"),
};

static void begin(void) { len = 0, add(MA_BEGIN, sizeof(struct ma_cmd)); }
static void setup(void) {
    len = 0, memory();
    texture(PLAIN, RGBA8, 2, SIDE, SIDE, TARGET), texture(SECOND, RGBA8, 2, SIDE, SIDE, TARGET);
    texture(LEVELS, RGBA8, 2, SIDE, SIDE, TARGET)->levels = 5;
    texture(SLICES, RGBA8, 3, SIDE, SIDE, TARGET)->layers = 4;
    texture(BLOCKS, BC7, 2, SIDE, SIDE, READ);
    texture(SAMPLES, RGBA8, 4, SIDE, SIDE, TARGET), texture(DEPTH, D32, 2, SIDE, SIDE, TARGET);
    texture(DEPTHS, D32, 4, SIDE, SIDE, TARGET), texture(STENCIL, D32S8, 2, SIDE, SIDE, TARGET);
    texture(COLOR, R32, 2, SIDE, SIDE, TARGET | VIEWS), texture(CODES, BGRA10_XR + 2, 2, SIDE, SIDE, TARGET);
    texture(TEXELS, RGBA8, 2, SIDE, SIDE, READ);
    struct ma_compute_pipe *k = add(MA_COMPUTE_PIPE, sizeof *k + bytes[0]);
    k->id = ADD;
    code(&k->code, "add", bytes[0], NULL, 0);
    memcpy(k + 1, air[0], bytes[0]);
    struct ma_render_pipe *r = add(MA_RENDER_PIPE, sizeof *r + bytes[1] + bytes[2]);
    r->id = DRAWS, r->colors = 1, r->samples = 1, r->color[0] = (struct ma_blend){.format = RGBA8, .mask = 15};
    code(&r->code, "corner", bytes[1], "plain", bytes[2]);
    struct ma_tile_pipe *t;
    memcpy(r + 1, air[1], bytes[1]), memcpy((uint8_t *)(r + 1) + bytes[1], air[2], bytes[2]);
    t = add(MA_TILE_PIPE, sizeof *t + bytes[3]);
    t->id = TILES, t->format[0] = RGBA8;
    code(&t->code, "tile", bytes[3], NULL, 0);
    memcpy(t + 1, air[3], bytes[3]);
}
/* what no buffer has, as it was */
static int alone(const uint8_t *mem) {
    for (uint64_t i = 0, k = 0; i < ARENA_BYTES; i++) {
        if (k < 4 && i == at[k]) { i += size[k++] - 1; continue; }
        if (mem[i] != beside(i)) return printf("  byte %llu, beside the app's buffers, has changed\n", (unsigned long long)i), 0;
    }
    return 1;
}
/* texels into a texture, to another, a kernel, and back */
static int ordinary(struct side *s) {
    uint8_t *in = s->mem + at[0], *out = s->mem + at[1];
    for (uint32_t i = 0; i < 256 * SIDE; i++) in[i] = (uint8_t)(i * 31 + 5), out[i] = 0;
    begin();
    move(MA_COPY_BT, IN, PLAIN, SIDE, SIDE), move(MA_COPY_TT, PLAIN, SECOND, SIDE, SIDE), move(MA_COPY_TB, SECOND, OUT, SIDE, SIDE);
    add(MA_END, sizeof(struct ma_cmd));
    if (post(s)) return 0;
    for (uint32_t y = 0; y < SIDE; y++)
        if (memcmp(in + 256 * y, out + 256 * y, 4 * SIDE)) return printf("  ordinary copies are wrong after it\n"), 0;
    return 1;
}

int main(int argc, char **argv) {
    static const char *names[4] = {"add", "corner", "plain", "tile"};
    int failed = 0, ran = 0, right = 0, ended = 0, took = 0, id = (getpid() % 100000) * 4 + 1;
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc < 3) return fprintf(stderr, "usage: %s GPUD DIR [NAME]\n", argv[0]), 2;
    for (int i = 0; i < 4; i++) {
        char path[600];
        snprintf(path, sizeof path, "%s/%s.air", argv[2], names[i]);
        FILE *f = fopen(path, "rb");
        bytes[i] = f ? (uint32_t)fread(air[i], 1, sizeof air[i], f) : 0;
        if (!bytes[i]) return perror(path), 1;
        fclose(f);
    }
    for (int copies = 0; copies < 2; copies++)
        for (size_t i = 0; i < sizeof faults / sizeof *faults; i++) {
            const struct fault *f = &faults[i];
            if (argc > 3 && strncmp(f->name, argv[3], strlen(argv[3]))) continue;
            struct side s;
            start(&s, argv[1], id, copies);
            for (uint64_t k = 0; k < ARENA_BYTES; k++) s.mem[k] = beside(k);
            surface = (uint32_t)id + 1, setup();
            int rc = post(&s), ok = 0;
            if (rc) printf("a broken test: nothing to start with\n");
            else {
                printf("%s, %s: %s\n", copies ? "copies" : "in place", f->name, f->what);
                begin(), f->say(), add(MA_END, sizeof(struct ma_cmd));
                rc = post(&s);
                ok = f->right ? !rc && !memcmp(s.mem + at[1], want, sizeof want) : rc != 2 && (rc || f->may);
                ok = ok && ordinary(&s) && alone(s.mem);
                printf("  %s: %s\n", rc == 2 ? "it ended the renderer" : rc ? "refused" : "done", ok ? "PASS" : "FAIL");
                ended += rc == 2, took += !rc && !f->may && !f->right;
            }
            failed += !ok, ran += !f->right, right += f->right;
            kill(s.pid, 9), waitpid(s.pid, NULL, 0), unshare(id), unshare(id + 1);
            munmap(s.ctl, MA_DATA + (size_t)MA_DATA_SIZE), munmap(s.mem, ARENA_BYTES);
        }
    printf("%d wrong and %d right requests, each to a renderer of its own: %d ended it, %d wrong ones were done, %d failed in all: %s\n",
           ran, right, ended, took, failed, failed || !(ran + right) ? "FAIL" : "PASS");
    return failed || !(ran + right);
}
