/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Order between an app's queues over a shared IOSurface (metal/malum_app_order.h): real threads, one per queue.
 * cc -O2 -Wall -Wextra -Wno-missing-field-initializers -Irenderer/metal renderer/test/test_app_order.c -lpthread */
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER, sleepLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wake = PTHREAD_COND_INITIALIZER;
static int locks;
static uint64_t now_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}
static void sleep_on(uint32_t *at, uint32_t seen, uint64_t ns) {
    uint64_t end = now_ns() + ns;
    struct timespec t = {(time_t)(end / 1000000000u), (long)(end % 1000000000u)};
    pthread_mutex_lock(&sleepLock);
    while (__atomic_load_n(at, __ATOMIC_SEQ_CST) == seen && !pthread_cond_timedwait(&wake, &sleepLock, &t)) { }
    pthread_mutex_unlock(&sleepLock);
}
static void wake_all(void) {
    pthread_mutex_lock(&sleepLock);
    pthread_cond_broadcast(&wake);
    pthread_mutex_unlock(&sleepLock);
}
#define MA_ORDER_LOCK() (pthread_mutex_lock(&lock), locks++)
#define MA_ORDER_UNLOCK() pthread_mutex_unlock(&lock)
#define MA_ORDER_SLEEP(at, seen, ns) sleep_on(at, seen, ns)
#define MA_ORDER_WAKE(at) wake_all()
#define MA_ORDER_NOW() now_ns()
#include "malum_app_order.h"

static void ms(int n) { nanosleep(&(struct timespec){n / 1000, n % 1000 * 1000000l}, NULL); }

/* a command buffer: maybe waits for an event, uses a surface for a while, maybe signals an event */
struct job { char name; uint32_t surface; int wrote, ms, wait, signal; struct ma_order order; struct ma_order_use use; int gaveUp; };
struct queue { struct job *job[2]; uint32_t stalled; pthread_t thread; };
static char seen[16];
static int events[4];
static void *worker(void *p) {
    struct queue *q = p;
    for (int i = 0; i < 2 && q->job[i]; i++) {
        struct job *j = q->job[i];
        j->gaveUp = !ma_order_wait(&j->order);
        if (j->wait) {
            ma_order_stall(&q->stalled, 1);
            for (int n = 0; n < 5000 && !__atomic_load_n(&events[j->wait], __ATOMIC_ACQUIRE); n++) ms(1);
            ma_order_stall(&q->stalled, -1);
            j->gaveUp |= !ma_order_wait(&j->order);
        }
        ms(j->ms);
        pthread_mutex_lock(&sleepLock);
        seen[strlen(seen)] = j->name;
        pthread_mutex_unlock(&sleepLock);
        if (j->signal) __atomic_store_n(&events[j->signal], 1, __ATOMIC_RELEASE);
        ma_order_done(&j->order);
    }
    return NULL;
}
static int failed;
/* q[0] and q[1] each run up to two jobs; committed as listed in jobs */
static void check(const char *name, struct job *jobs, const char *on, const char *want, int most, int gaveUp) {
    struct queue q[2] = {0};
    int n[2] = {0}, gave = 0, count = (int)strlen(on);
    memset(seen, 0, sizeof seen);
    memset(events, 0, sizeof events);
    for (int i = 0; i < count; i++) {
        struct job *j = &jobs[i];
        int k = on[i] - '0';
        q[k].job[n[k]++] = j;
        j->use = (struct ma_order_use){j->surface, j->wrote};
        ma_order_add(&j->order, &q[k].stalled, &j->use, j->surface != 0);
    }
    uint64_t start = now_ns();
    for (int k = 1; k >= 0; k--) pthread_create(&q[k].thread, NULL, worker, &q[k]); /* the later one first */
    for (int k = 0; k < 2; k++) pthread_join(q[k].thread, NULL);
    int took = (int)((now_ns() - start) / 1000000u);
    for (int i = 0; i < count; i++) gave += jobs[i].gaveUp;
    int ok = !strcmp(seen, want) && took <= most && gave == gaveUp && !gOrder.first && !gOrder.sleepers;
    printf("%s %s: %s, %d ms\n", ok ? "ok  " : "FAIL", name, seen, took);
    failed |= !ok;
}
static void say(const char *name, int ok) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", name);
    failed |= !ok;
}
/* memory of the app's own (newBufferWithBytesNoCopy:) beside a surface of 100 bytes at 1000 */
static void memory(const char *name, uintptr_t at, size_t len, int shares) {
    uint32_t queue[2] = {0};
    struct ma_order o[3];
    const struct ma_order_use surface = {5, 1, 1000, 100}, own = {0, 1, at, len};
    ma_order_add(&o[0], &queue[0], &surface, 1), ma_order_add(&o[1], &queue[1], &own, 1), ma_order_add(&o[2], &queue[0], &own, 1);
    say(name, ma_order_shared(&o[1]) == shares && ma_order_blocked(&o[1]) == 2 * shares && ma_order_behind(&o[2]) == shares);
    ma_order_done(&o[0]);
    say("  and no order among the app's own", !ma_order_shared(&o[1]) && !ma_order_blocked(&o[2]));
    ma_order_done(&o[1]), ma_order_done(&o[2]);
    const struct ma_order_use both[] = {{6, 0}, own};
    ma_order_add(&o[0], &queue[0], both, 2), ma_order_add(&o[1], &queue[1], &surface, 1), ma_order_add(&o[2], &queue[0], both, 2);
    say("  the same beside another surface", ma_order_blocked(&o[1]) == 2 * shares && ma_order_blocked(&o[2]) == 2 * shares);
    ma_order_done(&o[0]), ma_order_done(&o[1]), ma_order_done(&o[2]);
}
/* B waits for an event, with C behind it in its queue. A, committed later, may go past them; D, later still, did not get to run */
static void overtaken(void) {
    uint32_t queue[3] = {0};
    struct ma_order a, b, c, d;
    const struct ma_order_use use = {5, 1};
    for (int past = 1; past >= 0; past--) {
        ma_order_add(&b, &queue[0], &use, 1), ma_order_add(&c, &queue[0], &use, 1), ma_order_add(&a, &queue[1], &use, 1);
        ma_order_add(&d, &queue[2], &use, 1);
        ma_order_stall(&queue[0], 1);
        const int free = !ma_order_blocked(&a);
        if (past) ma_order_wait(&a);
        ma_order_stall(&queue[0], -1);
        const int order = past ? gOrder.first == &a && a.next == &b && b.next == &c && c.next == &d :
                                 gOrder.first == &b && b.next == &c && c.next == &a && a.next == &d;
        say(past ? "one that went past a waiting queue is waited for" : "one that could have, but did not, waits itself",
            free && order && ma_order_blocked(&b) == 2 * past && ma_order_blocked(&a) == 2 * !past && ma_order_blocked(&d) == 2);
        ma_order_done(&a);
        say("  and only until it is done", !ma_order_blocked(&b) && ma_order_behind(&c) && !gOrder.sleepers);
        ma_order_done(&b), ma_order_done(&c), ma_order_done(&d);
    }
    /* D is committed between them, and its queue still busy: A, with another surface, must not take B behind D */
    const struct ma_order_use other = {6, 1};
    ma_order_add(&b, &queue[0], &use, 1), ma_order_add(&d, &queue[2], &use, 1), ma_order_add(&a, &queue[1], &other, 1);
    ma_order_stall(&queue[0], 1);
    ma_order_wait(&a);
    ma_order_stall(&queue[0], -1);
    say("one in between that has not started still waits", !ma_order_blocked(&b) && ma_order_blocked(&d) == 2);
    ma_order_done(&a), ma_order_done(&b), ma_order_done(&d);
    /* A's queue sends two past B: they stay in the order they were committed in */
    ma_order_add(&b, &queue[0], &use, 1), ma_order_add(&a, &queue[1], &use, 1), ma_order_add(&c, &queue[1], &use, 1);
    ma_order_stall(&queue[0], 1);
    ma_order_wait(&a), ma_order_wait(&c);
    ma_order_stall(&queue[0], -1);
    say("two that went past keep their order", gOrder.first == &a && a.next == &c && c.next == &b && !b.next);
    ma_order_done(&a), ma_order_done(&b), ma_order_done(&c);
    /* A and then B get to their events, so neither has gone past the other when A's comes */
    ma_order_add(&a, &queue[1], &use, 1), ma_order_add(&b, &queue[0], &use, 1);
    ma_order_wait(&a), ma_order_stall(&queue[1], 1);
    ma_order_wait(&b), ma_order_stall(&queue[0], 1);
    ma_order_stall(&queue[1], -1);
    const int kept = gOrder.first == &a && !ma_order_blocked(&a);
    ma_order_wait(&a), ma_order_stall(&queue[0], -1);
    say("two that both wait for events keep theirs", kept && gOrder.first == &a && ma_order_blocked(&b) == 2);
    ma_order_done(&a), ma_order_done(&b);
}
int main(void) {
    enum { S = 5, T = 6 };
#define JOBS(...) (struct job[]){__VA_ARGS__}
    check("a reader waits for the writer", JOBS({'A', S, 1, 60}, {'B', S, 0, 0}), "01", "AB", 500, 0);
    check("a writer waits for the writer", JOBS({'A', S, 1, 60}, {'B', S, 1, 0}), "01", "AB", 500, 0);
    check("a writer waits for a reader", JOBS({'A', S, 0, 40}, {'B', S, 1, 0}), "01", "AB", 95, 0);
    check("but not for long", JOBS({'A', S, 0, 400}, {'B', S, 1, 0}), "01", "BA", 700, 0);
    check("two readers run at once", JOBS({'A', S, 0, 80}, {'B', S, 0, 0}), "01", "BA", 500, 0);
    check("other surfaces run at once", JOBS({'A', S, 1, 80}, {'B', T, 1, 0}), "01", "BA", 500, 0);
    check("frames alternate", JOBS({'A', S, 1, 30}, {'B', S, 0, 30}, {'C', S, 1, 5}, {'D', S, 0, 5}), "0101", "ABCD", 700, 0);
    check("an event that a later one signals", JOBS({'A', S, 1, 0, 1, 0}, {'B', S, 1, 0, 0, 1}), "01", "BA", 500, 0);
    check("the same, with work behind the event", JOBS({'A', 0, 0, 0, 1, 0}, {'C', S, 1, 0}, {'B', S, 0, 0, 0, 1}), "001", "BAC", 500, 0);
    check("a writer that hangs is given up", JOBS({'A', S, 1, 1500}, {'B', S, 0, 0}), "01", "BA", 2500, 1);
    memory("a surface's memory", 1000, 100, 1);
    memory("a part of it", 1099, 1, 1);
    memory("memory in front of it", 900, 100, 0);
    memory("memory behind it", 1100, 100, 0);
    overtaken();
    locks = 0;
    check("no surface: nobody waits", JOBS({'A', 0, 0, 60}, {'B', 0, 0, 0}), "01", "BA", 500, 0);
    if (locks) failed = 1, puts("FAIL no surface: took the lock");
    return failed;
}
