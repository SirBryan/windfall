/*
 * SPDX-License-Identifier: MIT
 * What a crashed renderer's successor is told (metal/malum_app_journal.h): after random requests, exactly the objects that a
 * renderer which saw them all has, in an order that works.
 *   cc -O2 -Wall -Wextra -Werror -Irenderer/metal renderer/test/test_app_journal.c -o /tmp/app-journal && /tmp/app-journal
 */
#include <stdio.h>
#include "malum_app_journal.h"

static int fails;
#define CHECK(c) ((c) ? (void)0 : (void)(printf("line %d: %s\n", __LINE__, #c), fails++))

/* a renderer that only remembers, in a place for every ID */
enum { IDS = 200, SPOTS = 6 };
struct renderer {
    struct object { uint32_t type, size, of, swizzle, mapped; struct { uint32_t id; uint64_t offset; } spot[SPOTS]; } o[IDS];
    int wrong;
};
static void tell(struct renderer *r, const uint8_t *b, size_t len) {
    for (size_t at = 0; at < len; at += (((const struct ma_cmd *)(b + at))->len + 7ul) & ~7ul) {
        const struct ma_cmd *c = (const void *)(b + at);
        const uint32_t id = ma_journal_id(c);
        if (!id) continue;
        struct object *o = &r->o[id];
        switch (c->type) {
        case MA_FREE: memset(o, 0, sizeof *o); break;
        case MA_SWIZZLE: r->wrong += !o->type, o->swizzle = ((const struct ma_swizzle *)c)->swizzle; break;
        case MA_MAPPED: r->wrong += !o->type, o->mapped = 1 + ((const struct ma_mapped *)c)->mapped; break;
        case MA_ENCODE: {
            const struct ma_encode *e = (const void *)c;
            r->wrong += !o->type || (e->id && !r->o[e->id].type);
            o->spot[e->member].id = e->id, o->spot[e->member].offset = e->offset;
            break;
        }
        default:
            memset(o, 0, sizeof *o);
            o->type = c->type, o->size = c->len;
            if (c->type == MA_VIEW) o->of = ((const struct ma_view *)c)->of, r->wrong += !r->o[o->of].type;
        }
    }
}
static uint8_t request[1 << 16];
static size_t used;
static void *add(uint32_t type, size_t n) {
    struct ma_cmd *c = memset(request + used, 0, (n + 7) & ~7ul);
    *c = (struct ma_cmd){type, (uint32_t)n};
    used += (n + 7) & ~7ul;
    return c;
}
static uint32_t any(const struct renderer *r, uint32_t type) {
    for (uint32_t i = 0, id = (uint32_t)rand() % IDS; i < IDS; i++, id = (id + 1) % IDS)
        if (id && r->o[id].type && (!type || r->o[id].type == type)) return id;
    return 0;
}
/* nothing that is left may still use it: the plug-in's objects hold on to each other */
static int is_used(const struct renderer *r, uint32_t id) {
    for (int i = 1; i < IDS; i++) {
        if (r->o[i].of == id) return 1;
        for (int s = 0; s < SPOTS; s++) if (i != (int)id && r->o[i].spot[s].id == id) return 1;
    }
    return 0;
}
static size_t replay(struct ma_journal *j, struct renderer *r, size_t room, int *parts) {
    static uint8_t b[1 << 20];
    struct ma_journal_at at = {0};
    size_t n, all = 0;
    for (*parts = 0; (n = ma_journal_again(j, &at, b, room)); ++*parts) {
        CHECK(n <= room);
        tell(r, b, n), all += n;
    }
    return all;
}

int main(void) {
    static struct renderer first, next;
    struct ma_journal j = {0};
    int parts;
    CHECK(!replay(&j, &next, sizeof request, &parts) && !parts);
    for (int round = 0; round < 20000; round++) {
        used = 0;
        for (int k = rand() % 8; k >= 0; k--) {
            const size_t from = used;
            uint32_t id = 0, other;
            for (int i = 0; i < 20 && (!id || first.o[id].type); i++) id = 1 + (uint32_t)rand() % (IDS - 1);
            const int fresh = id && !first.o[id].type;
            switch (rand() % 9) {
            case 0: if (fresh) ((struct ma_buffer *)add(MA_BUFFER, sizeof(struct ma_buffer)))->id = id; break;
            case 1: if (fresh) ((struct ma_texture *)add(MA_TEXTURE, sizeof(struct ma_texture)))->id = id; break;
            case 2:
                if (!fresh || !(other = any(&first, MA_TEXTURE))) break;
                struct ma_view *v = add(MA_VIEW, sizeof *v);
                v->id = id, v->of = other;
                break;
            case 3: /* lengths that aren't a multiple of 8 */
                if (fresh) ((struct ma_compute_pipe *)add(MA_COMPUTE_PIPE, sizeof(struct ma_compute_pipe) + (size_t)rand() % 99))->id = id;
                break;
            case 4: if (fresh) ((struct ma_mesh_pipe *)add(MA_MESH_PIPE, sizeof(struct ma_mesh_pipe) + 5))->r.id = id; break;
            case 5:
                if (!(other = any(&first, MA_TEXTURE))) break;
                struct ma_swizzle *s = add(MA_SWIZZLE, sizeof *s);
                s->id = other, s->swizzle = (uint32_t)rand();
                break;
            case 6:
                if (!(other = any(&first, MA_BUFFER))) break;
                struct ma_mapped *m = add(MA_MAPPED, sizeof *m);
                m->id = other, m->mapped = rand() & 1;
                break;
            case 7:
                if (!(other = any(&first, MA_BUFFER))) break;
                struct ma_encode *e = add(MA_ENCODE, sizeof *e);
                e->into = other, e->member = (uint32_t)rand() % SPOTS, e->at = e->member * 8, e->id = any(&first, 0), e->offset = (uint64_t)rand();
                break;
            case 8:
                if (!(other = any(&first, 0)) || is_used(&first, other)) break;
                ((struct ma_free *)add(MA_FREE, sizeof(struct ma_free)))->id = other;
                break;
            }
            tell(&first, request + from, used - from);
        }
        ma_journal_request(&j, request, used);
        if (round % 50) continue;
        memset(&next, 0, sizeof next);
        const size_t all = replay(&j, &next, round % 100 ? sizeof request : 2048, &parts);
        CHECK(!next.wrong && !memcmp(&first.o, &next.o, sizeof first.o));
        CHECK(all <= j.bytes + 8 * j.count && (round % 100 || all < 4096 || parts > 1));
        if (fails) break;
    }
    CHECK(!first.wrong);
    /* a command buffer isn't searched, but what maps a buffer is */
    used = 0;
    add(MA_BEGIN, sizeof(struct ma_begin));
    struct ma_buffer *b = add(MA_BUFFER, sizeof *b);
    b->id = IDS + 1;
    size_t count = j.count;
    ma_journal_request(&j, request, used);
    CHECK(j.count == count);
    ma_journal_request(&j, (uint8_t *)b, sizeof *b);
    used = 0;
    add(MA_BEGIN, sizeof(struct ma_cmd));
    ((struct ma_mapped *)add(MA_MAPPED, sizeof(struct ma_mapped)))->id = IDS + 1;
    add(MA_END, sizeof(struct ma_cmd));
    ma_journal_request(&j, request, used);
    CHECK(j.count == count + 2);
    CHECK(ma_journal_repeats(MA_TILE_PIPE) && ma_journal_repeats(MA_TEX_WRITE) && !ma_journal_repeats(MA_BEGIN) && !ma_journal_repeats(MA_TEX_READ));
    /* many changes to one argument buffer stay quick, and go with it */
    for (uint32_t i = 0; i < 200000; i++) {
        struct ma_encode e = {{MA_ENCODE, sizeof e}, IDS + 1, i % 7, 0, 0, i % 50000 * 8, i};
        ma_journal_see(&j, &e.h);
    }
    CHECK(j.count > count + 50000);
    ma_journal_drop(&j, IDS + 1);
    CHECK(j.count == count);
    for (uint32_t i = 1; i < IDS; i++) ma_journal_drop(&j, i);
    CHECK(!j.count && !j.bytes && !j.first && !j.last);
    free(j.bucket);
    printf("%s\n", fails ? "FAILED" : "all pass");
    return fails != 0;
}
