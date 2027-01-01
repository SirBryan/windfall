/*
 * SPDX-License-Identifier: MIT
 * Command buffers of different queues that use the same IOSurface run in the order they were committed.
 * Each queue has its own thread, and a texture over an IOSurface is a private copy that is filled before a run and
 * written back after it. Without this, a window's frame could be read before the queue that draws it has written it.
 *
 * Only command buffers that use an IOSurface are listed, or memory of the app's own, which may be a surface's
 * (newBufferWithBytesNoCopy: over its base address), so other work takes no lock. A command buffer waits only for
 * ones that were committed before it, so two cannot wait for each other. What an earlier one can wait for besides that
 * is an event, maybe one that a later command buffer signals: a queue that waits for an event holds nobody up. Those
 * that went past it meanwhile come before it from then on, and it waits for them. Every wait ends after a while in any case.
 *
 * The includer defines MA_ORDER_LOCK(), MA_ORDER_UNLOCK(), MA_ORDER_SLEEP(address, value, ns), MA_ORDER_WAKE(address)
 * and MA_ORDER_NOW() in ns. Used by MalumAppMetal.m and renderer/test/test_app_order.c.
 */
#pragma once
#include <stddef.h>
#include <stdint.h>

struct ma_order_use { uint32_t surface; int wrote; uintptr_t at; size_t len; }; /* surface 0: memory of the app's own */
struct ma_order {
    struct ma_order *next;
    uint32_t *stalled; /* its queue's count, which also tells queues apart */
    const struct ma_order_use *use;
    unsigned n; /* 0: not listed */
    unsigned surfaces; /* so many of use, the first ones, are surfaces */
    int went; /* its ma_order_wait is over, and its queue has not waited for an event since */
};
static struct {
    struct ma_order *first;
    uint32_t change, sleepers;
} gOrder;

#define MA_ORDER_WRITER 1000000000ull /* how long to wait for an earlier writer, in ns */
#define MA_ORDER_READER 100000000ull  /* and for an earlier reader, before writing */

/* the same surface, or a surface and memory of the app's own that is part of it */
static int ma_order_same(const struct ma_order_use *a, const struct ma_order_use *b) {
    if (a->surface && b->surface) return a->surface == b->surface;
    return (a->surface || b->surface) && a->at < b->at + b->len && b->at < a->at + a->len;
}
/* how many of o's to compare with u: memory of the app's own only with surfaces, as an app may have a lot of it */
static unsigned ma_order_most(const struct ma_order *o, const struct ma_order_use *u) { return u->surface ? o->n : o->surfaces; }
static void ma_order_changed(void) { /* with the lock */
    __atomic_add_fetch(&gOrder.change, 1, __ATOMIC_RELEASE); /* the sleepers look at it without the lock */
    if (gOrder.sleepers) MA_ORDER_WAKE(&gOrder.change);
}
/* at commit, in commit order; o and use, with the surfaces first, stay until ma_order_done */
static void ma_order_add(struct ma_order *o, uint32_t *stalled, const struct ma_order_use *use, unsigned n) {
    *o = (struct ma_order){NULL, stalled, use, n, 0, 0};
    if (!n) return;
    while (o->surfaces < n && use[o->surfaces].surface) o->surfaces++;
    MA_ORDER_LOCK();
    struct ma_order **at = &gOrder.first;
    while (*at) at = &(*at)->next;
    *at = o;
    MA_ORDER_UNLOCK();
}
/* 2: an earlier command buffer of another queue still has to write what o uses; 1: only to read what o writes */
static int ma_order_blocked(const struct ma_order *o) { /* with the lock */
    int most = 0;
    for (const struct ma_order *e = gOrder.first; e && e != o; e = e->next) {
        if (e->stalled == o->stalled || *e->stalled) continue;
        for (unsigned i = 0; i < e->n; i++)
            for (unsigned k = 0; k < ma_order_most(o, &e->use[i]); k++) {
                if (!ma_order_same(&e->use[i], &o->use[k])) continue;
                int now = e->use[i].wrote ? 2 : o->use[k].wrote ? 1 : 0;
                if (now > most) most = now;
            }
    }
    return most;
}
/* whether an earlier command buffer of its own queue is not done with a surface that o uses: only ones that wait for their
 * results (-[MalumAppCommands finish:]) can be there while o is about to run */
static int ma_order_behind(const struct ma_order *o) {
    int found = 0;
    if (!o->n) return 0;
    MA_ORDER_LOCK();
    for (const struct ma_order *e = gOrder.first; e && e != o && !found; e = e->next)
        for (unsigned i = 0; e->stalled == o->stalled && i < e->n; i++)
            for (unsigned k = 0; k < ma_order_most(o, &e->use[i]); k++) found |= ma_order_same(&e->use[i], &o->use[k]);
    MA_ORDER_UNLOCK();
    return found;
}
/* whether a command buffer of another queue, committed before or after o, is not done with a surface that o uses */
static int ma_order_shared(const struct ma_order *o) {
    int found = 0;
    if (!o->n) return 0;
    MA_ORDER_LOCK();
    for (const struct ma_order *e = gOrder.first; e && !found; e = e->next)
        for (unsigned i = 0; e->stalled != o->stalled && i < e->n; i++)
            for (unsigned k = 0; k < ma_order_most(o, &e->use[i]); k++) found |= ma_order_same(&e->use[i], &o->use[k]);
    MA_ORDER_UNLOCK();
    return found;
}
/* before o runs, and again after its queue waited for an event; 0 when it gave up waiting for an earlier writer */
static int ma_order_wait(struct ma_order *o) {
    if (!o->n) return 1;
    uint64_t start = 0;
    int why;
    MA_ORDER_LOCK();
    while ((why = ma_order_blocked(o))) {
        uint64_t now = MA_ORDER_NOW(), most = why == 2 ? MA_ORDER_WRITER : MA_ORDER_READER;
        if (!start) start = now;
        if (now - start >= most) break;
        uint32_t seen = gOrder.change;
        gOrder.sleepers++;
        MA_ORDER_UNLOCK();
        MA_ORDER_SLEEP(&gOrder.change, seen, most - (now - start));
        MA_ORDER_LOCK();
        gOrder.sleepers--;
    }
    o->went = 1;
    MA_ORDER_UNLOCK();
    return why != 2;
}
/* o's surfaces have their pixels */
static void ma_order_done(struct ma_order *o) {
    if (!o->n) return;
    MA_ORDER_LOCK();
    for (struct ma_order **at = &gOrder.first; *at; at = &(*at)->next)
        if (*at == o) {
            *at = o->next;
            break;
        }
    o->n = 0;
    ma_order_changed();
    MA_ORDER_UNLOCK();
}
/* a queue starts (1) or stops (-1) waiting for an event. What went past it meanwhile may still run: that comes before its command
 * buffers from then on, or two would use a surface at once. One that has not started yet keeps its place behind them */
static void ma_order_stall(uint32_t *stalled, int by) {
    MA_ORDER_LOCK();
    *stalled += (uint32_t)by;
    struct ma_order **to = &gOrder.first;
    while (*to && (*to)->stalled != stalled) to = &(*to)->next; /* the queue's first one */
    for (struct ma_order **at = to; *at;) {
        struct ma_order *e = *at;
        if (e->stalled == stalled) e->went = 0;
        if (by > 0 || !e->went) {
            at = &e->next;
            continue;
        }
        *at = e->next;
        e->next = *to;
        *to = e;
        to = &e->next;
    }
    ma_order_changed();
    MA_ORDER_UNLOCK();
}
