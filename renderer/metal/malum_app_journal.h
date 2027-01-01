/* SPDX-License-Identifier: MIT */
/* What an app's renderer was told to make, and hasn't been told to free: when the renderer crashes, the next one is told the
 * same and the app goes on (windfall #66). The app's buffers are in shared memory and keep what is in them. What only the
 * renderer had is lost: a texture's texels, and a buffer's that the app never looked at. The includer locks. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "malum_app_proto.h"

/* One command. Those that say more of an object hang on the one that makes it, and go with it */
struct ma_kept_cmd {
    struct ma_kept_cmd *prev, *next; /* in the order they came */
    struct ma_kept_cmd *chain;       /* the same bucket */
    struct ma_kept_cmd *more;        /* of the same object */
    uint64_t at;                     /* MA_ENCODE: where in the argument buffer */
    uint32_t id, type, member;       /* type: 0 for the one that makes the object */
    uint32_t len;
    uint64_t bytes[];
};
struct ma_journal {
    struct ma_kept_cmd *first, *last, **bucket;
    size_t count, buckets, bytes;
};
struct ma_journal_at { struct ma_kept_cmd *next; int encodes, started; };

/* Where a command has the ID of the object that it makes or changes, or 0 */
static size_t ma_journal_place(uint32_t type) {
    switch (type) {
    case MA_MESH_PIPE: return offsetof(struct ma_mesh_pipe, r.id);
    case MA_ARENA: case MA_BUFFER: case MA_TEXTURE: case MA_VIEW: case MA_SAMPLER: case MA_DEPTH: case MA_RAYS: case MA_COMPUTE_PIPE:
    case MA_RENDER_PIPE: case MA_TILE_PIPE: case MA_SWIZZLE: case MA_MAPPED: case MA_ENCODE: case MA_FREE:
        return sizeof(struct ma_cmd); /* right after the header in all of these */
    }
    return 0;
}
static uint32_t ma_journal_id(const struct ma_cmd *c) {
    const size_t at = ma_journal_place(c->type);
    return at ? *(const uint32_t *)((const uint8_t *)c + at) : 0;
}
static size_t ma_journal_hash(uint32_t id, uint32_t type, uint32_t member, uint64_t at) {
    uint64_t h = (id ^ (uint64_t)type << 32 ^ (uint64_t)member << 40) * 0x9e3779b97f4a7c15ull;
    h = (h ^ h >> 29 ^ at) * 0xbf58476d1ce4e5b9ull;
    return (size_t)(h ^ h >> 32);
}
static struct ma_kept_cmd **ma_journal_find(struct ma_journal *j, uint32_t id, uint32_t type, uint32_t member, uint64_t at) {
    if (!j->buckets) return NULL;
    struct ma_kept_cmd **p = &j->bucket[ma_journal_hash(id, type, member, at) & (j->buckets - 1)];
    while (*p && ((*p)->id != id || (*p)->type != type || (*p)->member != member || (*p)->at != at)) p = &(*p)->chain;
    return p;
}
static void ma_journal_out(struct ma_journal *j, struct ma_kept_cmd *k) {
    *ma_journal_find(j, k->id, k->type, k->member, k->at) = k->chain;
    *(k->prev ? &k->prev->next : &j->first) = k->next;
    *(k->next ? &k->next->prev : &j->last) = k->prev;
    j->count--;
    j->bytes -= sizeof *k + k->len;
    free(k);
}
static void ma_journal_drop(struct ma_journal *j, uint32_t id) {
    struct ma_kept_cmd **p = ma_journal_find(j, id, 0, 0, 0);
    for (struct ma_kept_cmd *k = p ? *p : NULL, *more; k; k = more) more = k->more, ma_journal_out(j, k);
}
static int ma_journal_grow(struct ma_journal *j) {
    const size_t n = j->buckets ? j->buckets * 2 : 256;
    struct ma_kept_cmd **b = (struct ma_kept_cmd **)calloc(n, sizeof *b);
    if (!b) return j->buckets ? 0 : -1;
    free(j->bucket);
    j->bucket = b, j->buckets = n;
    for (struct ma_kept_cmd *k = j->first; k; k = k->next) {
        struct ma_kept_cmd **p = &b[ma_journal_hash(k->id, k->type, k->member, k->at) & (n - 1)];
        k->chain = *p, *p = k;
    }
    return 0;
}
/* One command that the renderer has done. Without memory it is left out: its object is then missing after a crash */
static void ma_journal_see(struct ma_journal *j, const struct ma_cmd *c) {
    const uint32_t id = ma_journal_id(c);
    struct ma_kept_cmd *maker = NULL, *k, **p;
    if (!id) return;
    if (c->type == MA_FREE) {
        ma_journal_drop(j, id);
        return;
    }
    const int more = c->type == MA_SWIZZLE || c->type == MA_MAPPED || c->type == MA_ENCODE;
    const struct ma_encode *e = c->type == MA_ENCODE ? (const struct ma_encode *)c : NULL;
    const uint32_t type = more ? c->type : 0, member = e ? e->member : 0;
    const uint64_t at = e ? e->at : 0;
    if (!more) ma_journal_drop(j, id);
    else if (!(p = ma_journal_find(j, id, 0, 0, 0)) || !(maker = *p)) return;
    else if ((p = ma_journal_find(j, id, type, member, at)) && *p && (*p)->len == c->len) {
        memcpy((*p)->bytes, c, c->len); /* said before, and different now */
        return;
    }
    if (j->count >= j->buckets && ma_journal_grow(j)) return;
    if (!(k = (struct ma_kept_cmd *)malloc(sizeof *k + ((c->len + 7ul) & ~7ul)))) return;
    k->id = id, k->type = type, k->member = member, k->at = at, k->len = c->len;
    memcpy(k->bytes, c, c->len);
    p = &j->bucket[ma_journal_hash(id, type, member, at) & (j->buckets - 1)];
    k->chain = *p, *p = k;
    k->more = NULL;
    if (maker) k->more = maker->more, maker->more = k;
    k->prev = j->last, k->next = NULL;
    *(j->last ? &j->last->next : &j->first) = k;
    j->last = k;
    j->count++;
    j->bytes += sizeof *k + k->len;
}
/* A whole request that the renderer has done. Command buffers make nothing and are long, so only the short ones, which an app
 * that maps a buffer sends, are looked at */
static void ma_journal_request(struct ma_journal *j, const uint8_t *b, size_t len) {
    if (len < sizeof(struct ma_cmd) || (((const struct ma_cmd *)b)->type == MA_BEGIN &&
                                       len > sizeof(struct ma_begin) + sizeof(struct ma_mapped) + sizeof(struct ma_cmd))) return;
    for (size_t at = 0; at + sizeof(struct ma_cmd) <= len;) {
        const struct ma_cmd *c = (const struct ma_cmd *)(b + at);
        if (c->len < sizeof *c || c->len > len - at) return;
        ma_journal_see(j, c);
        at += (c->len + 7ul) & ~7ul;
    }
}
/* All of it again, as requests of at most `room` bytes: fills `to` and returns the bytes, 0 at the end. What is encoded into
 * argument buffers comes last, as it may name what was made later */
static size_t ma_journal_again(struct ma_journal *j, struct ma_journal_at *at, uint8_t *to, size_t room) {
    size_t n = 0;
    if (!at->started) at->started = 1, at->next = j->first;
    for (;;) {
        struct ma_kept_cmd *k = at->next;
        if (!k) {
            if (at->encodes) return n;
            at->encodes = 1, at->next = j->first;
            continue;
        }
        const size_t len = (k->len + 7ul) & ~7ul;
        if ((k->type == MA_ENCODE) == at->encodes) {
            if (n + len > room) {
                if (n) return n;
            } else {
                memcpy(to + n, k->bytes, k->len);
                n += len;
            }
        }
        at->next = k->next;
    }
}
/* Whether a request that a crash interrupted can go to the next renderer: it makes or tells something. A command buffer may be
 * what crashed it, and isn't drawn twice; texels that were to be read are gone */
static int ma_journal_repeats(uint32_t type) {
    return ma_journal_place(type) || type == MA_STITCH || type == MA_ARGS || type == MA_REFLECT || type == MA_TEX_WRITE;
}
