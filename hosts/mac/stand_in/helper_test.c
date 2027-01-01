// SPDX-License-Identifier: MIT
// What a program does with the card's driver, through Windfall.app's helper (helper.sh), with the stand-in for a card.
//   helper-test refused   without the helper macOS says no
//   helper-test all
#include <IOKit/IOKitLib.h>
#include <libproc.h>
#include <mach/mach_time.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>
#include "windfall_connect.h"
#include "windfall_service.h"

extern char **environ;
static const char *program;
#define EXPECT(what, is, want) do { const unsigned long long i_ = (unsigned long long)(is), w_ = (unsigned long long)(want); \
    if (i_ != w_) { printf("FAILED: %s is 0x%llx, not 0x%llx (line %d)\n", what, i_, w_, __LINE__); exit(1); } } while (0)

static io_connect_t open_card(kern_return_t want) {
    io_connect_t c = 0;
    const io_service_t s = wf_find_accelerator();
    if (!s) { printf("FAILED: no card has the driver\n"); exit(1); }
    EXPECT("open", (unsigned)IOServiceOpen(s, mach_task_self(), 0, &c), (unsigned)want);
    IOObjectRelease(s);
    return c;
}
static kern_return_t call(io_connect_t c, uint32_t sel, const uint64_t *in, uint32_t nin, uint64_t *out, uint32_t nout) {
    return IOConnectCallScalarMethod(c, sel, in, nin, out, nout ? &nout : NULL);
}
static uint64_t alloc(io_connect_t c, uint64_t bytes) {
    const uint64_t in[2] = {bytes, 0};
    uint64_t at = 0;
    return call(c, WF_SEL_ALLOC, in, 2, &at, 1) ? 0 : at;
}
static pid_t again(const char *what, uint64_t value) {
    char text[32];
    pid_t pid = 0;
    snprintf(text, sizeof text, "%llu", value);
    char *args[] = {(char *)program, (char *)what, text, NULL};
    EXPECT("spawn", posix_spawn(&pid, program, NULL, NULL, args, environ), 0);
    return pid;
}
static int ends(pid_t pid) {
    int status = 0;
    waitpid(pid, &status, 0);
    return status;
}
static volatile uint32_t *vram(io_connect_t c, uint64_t *bytes) {
    mach_vm_address_t at = 0;
    mach_vm_size_t size = 0;
    EXPECT("map", IOConnectMapMemory64(c, WF_MAP_VRAM, mach_task_self(), &at, &size, kIOMapAnywhere), 0);
    *bytes = size;
    return (volatile uint32_t *)at;
}

int main(int argc, char **argv) {
    program = argv[0];
    const uint64_t value = argc > 2 ? strtoull(argv[2], NULL, 0) : 0;
    uint64_t size = 0;
    setvbuf(stdout, NULL, _IONBF, 0);
    alarm(120); // an answer that never comes
    if (argc < 2) return 2;
    if (!strcmp(argv[1], "refused")) return open_card(kIOReturnNotPermitted), printf("without the helper macOS refuses\n"), 0;
    if (!strcmp(argv[1], "reads")) { // another program sees the same memory
        const io_connect_t c = open_card(0);
        return vram(c, &size)[value / 4] == 0x57494e44 ? 0 : 1;
    }
    if (!strcmp(argv[1], "keeps")) { // ends without closing anything
        const io_connect_t c = open_card(0);
        if (!alloc(c, 200u << 20)) return 1;
        vram(c, &size)[0] = 1;
        kill(getpid(), SIGKILL);
    }

    const io_connect_t c = open_card(0);
    const uint64_t start[14] = {0, 1024, 0, 0x2000, 0, 0x8000000000ull, 1u << 20, 255u << 20, 12, 0x100, 0x104, 0x200, 0, 256};
    EXPECT("start", call(c, WF_SEL_HANDOFF, start, 14, NULL, 0), 0);
    uint64_t info[10] = {0};
    uint32_t n = 10;
    EXPECT("INFO", IOConnectCallScalarMethod(c, WF_SEL_INFO, NULL, 0, info, &n), 0);
    EXPECT("INFO's values", n, 10);
    EXPECT("ready", info[0], 1);
    EXPECT("the client area", info[5], 255u << 20);
    n = 3;
    uint64_t few[4] = {0, 0, 0, 7};
    IOConnectCallScalarMethod(c, WF_SEL_INFO, NULL, 0, few, &n);
    EXPECT("what lies behind the answer", few[3], 7);

    const uint64_t block = alloc(c, 1u << 20);
    if (!block) return printf("FAILED: ALLOC\n"), 1;
    volatile uint32_t *const all = vram(c, &size);
    EXPECT("VRAM", size, 256u << 20);
    all[block / 4] = 0x57494e44;
    EXPECT("what another program reads", ends(again("reads", block)), 0);
    mach_vm_address_t second = 0;
    EXPECT("a second mapping", IOConnectMapMemory64(c, WF_MAP_VRAM, mach_task_self(), &second, &size, kIOMapAnywhere), 0);
    EXPECT("what the second mapping reads", ((volatile uint32_t *)second)[block / 4], 0x57494e44);
    EXPECT("unmap", IOConnectUnmapMemory64(c, WF_MAP_VRAM, mach_task_self(), second), 0);
    EXPECT("what is still there", all[block / 4], 0x57494e44);
    mach_vm_address_t none = 0;
    if (!IOConnectMapMemory64(c, WF_MAP_SOUND, mach_task_self(), &none, &size, kIOMapAnywhere)) return printf("FAILED: memory that isn't there\n"), 1;

    const uint64_t work[3] = {start[5] + block, 16, 0}, wait[2] = {1, 1000000};
    uint64_t fence = 0, last = 0;
    EXPECT("SUBMIT", call(c, WF_SEL_SUBMIT, work, 3, &fence, 1), 0);
    EXPECT("WAIT", call(c, WF_SEL_WAIT, (const uint64_t[2]){fence, wait[1]}, 2, &last, 1), 0);
    if (last < fence) return printf("FAILED: WAIT gave %llu for %llu\n", last, fence), 1;
    if (!call(c, 999, NULL, 0, NULL, 0)) return printf("FAILED: a call that doesn't exist\n"), 1;
    static uint8_t large[WF_HELPER_DATA + 1];
    if (!IOConnectCallMethod(c, WF_SEL_PUSH, work, 1, large, sizeof large, NULL, NULL, NULL, NULL)) return printf("FAILED: a call that is too large\n"), 1;

    // Of the 255 MiB each takes 200: the driver has to hear of each one's end
    for (int i = 0; i < 5; i++) {
        const int status = ends(again("keeps", 0));
        EXPECT("a program that is killed", WTERMSIG(status), SIGKILL);
        usleep(200000);
    }
    io_connect_t many[10];
    for (int k = 0; k < 20; k++) {
        for (int i = 0; i < 10; i++) many[i] = open_card(0), vram(many[i], &size);
        for (int i = 0; i < 10; i++) EXPECT("close", IOServiceClose(many[i]), 0);
    }
    uint64_t t = mach_absolute_time();
    for (int i = 0; i < 5000; i++) call(c, WF_SEL_INFO, NULL, 0, info, 10);
    mach_timebase_info_data_t base;
    mach_timebase_info(&base);
    printf("a call takes %.1f us\n", (double)(mach_absolute_time() - t) * base.numer / base.denom / 5e6);

    // The helper ends: an error, and no waiting
    pid_t pids[4096];
    const int count = proc_listallpids(pids, sizeof pids);
    for (int i = 0; i < count; i++) {
        char path[PROC_PIDPATHINFO_MAXSIZE];
        if (proc_pidpath(pids[i], path, sizeof path) > 0 && !strcmp(path, "/Applications/Windfall.app/Contents/MacOS/Windfall")) kill(pids[i], SIGKILL);
    }
    usleep(300000);
    EXPECT("a call without a helper", (unsigned)call(c, WF_SEL_INFO, NULL, 0, info, 10), (unsigned)kIOReturnNotAttached);
    IOServiceClose(c);
    const io_connect_t next = open_card(0); // launchd starts another
    EXPECT("INFO from the next helper", call(next, WF_SEL_INFO, NULL, 0, info, 10), 0);
    IOServiceClose(next);
    printf("all passed\n");
    return 0;
}
