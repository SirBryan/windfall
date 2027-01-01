// SPDX-License-Identifier: MIT
// windfall-keeper: started by `windfall-mac start`, stays in the background as long as the card runs. It stops the card before
// the Mac sleeps, starts it again afterwards, and stops it for good on SIGTERM, which also comes when the Mac restarts or shuts
// down. It keeps the Mac from going to sleep by itself meanwhile; with WINDFALL_SLEEP=yes only while programs use the card.
// Usage: windfall-keeper WINDFALL-MAC [ARGUMENTS of start]
#include "card_work.hpp"
#include "keeper.hpp"

#include <IOKit/IOKitLib.h>
#include <IOKit/IOMessage.h>
#include <IOKit/pwr_mgt/IOPMLib.h>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dispatch/dispatch.h>
#include <spawn.h>
#include <string>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

extern char **environ;

namespace {

void say(const char *text) {
    char when[32];
    const time_t now = time(nullptr);
    tm t;
    strftime(when, sizeof when, "%F %T", localtime_r(&now, &t));
    printf("%s keeper: %s\n", when, text);
    fflush(stdout);
}

// seconds: no longer than that. The program goes on then, as a reset must not be cut off
bool run(std::vector<std::string> words, int seconds) {
    std::vector<char *> argv;
    for (std::string &w : words) argv.push_back(w.data());
    argv.push_back(nullptr);
    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
    sigset_t none, usual;
    sigemptyset(&none);
    sigemptyset(&usual);
    for (const int s : {SIGTERM, SIGINT, SIGHUP}) sigaddset(&usual, s);
    posix_spawnattr_setsigmask(&attributes, &none);
    posix_spawnattr_setsigdefault(&attributes, &usual);
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);
    pid_t child = 0;
    const int error = posix_spawn(&child, argv[0], nullptr, &attributes, argv.data(), environ);
    posix_spawnattr_destroy(&attributes);
    if (error) return say(strerror(error)), false;
    for (int i = 0; i < seconds * 20; i++) {
        int status = 0;
        const pid_t done = waitpid(child, &status, WNOHANG);
        if (done == child) return WIFEXITED(status) && !WEXITSTATUS(status);
        if (done < 0 && errno != EINTR) return false;
        usleep(50000);
    }
    say("that takes too long");
    return false;
}

struct Power {
    windfall::mac::Keeper *keeper = nullptr;
    io_connect_t root = 0;
};
void power_changes(void *context, io_service_t, natural_t message, void *argument) {
    const Power &p = *static_cast<Power *>(context);
    const long id = long(argument);
    if (message == kIOMessageCanSystemSleep) IOAllowPowerChange(p.root, id);
    if (message == kIOMessageSystemWillSleep) p.keeper->will_sleep([root = p.root, id] { IOAllowPowerChange(root, id); }); // within 30 s
    if (message == kIOMessageSystemHasPoweredOn) p.keeper->woke();
}

} // namespace

int main(int argc, char **argv) {
    if (argc < 2) return fprintf(stderr, "usage: windfall-keeper WINDFALL-MAC [ARGUMENTS of start]\n"), 2;
    sigset_t ends;
    sigemptyset(&ends);
    sigaddset(&ends, SIGTERM);
    sigaddset(&ends, SIGINT);
    pthread_sigmask(SIG_BLOCK, &ends, nullptr); // before any thread
    signal(SIGHUP, SIG_IGN);
    setsid(); // closing the Terminal window ends its process group

    const std::string script = argv[1];
    std::vector<std::string> start{script, "card-start"};
    for (int i = 2; i < argc; i++) start.push_back(argv[i]);
    const char *const sleep = getenv("WINDFALL_SLEEP");
    windfall::mac::KeeperTimes times;
    if (!sleep || strcmp(sleep, "yes")) times.idle = windfall::mac::KeeperTimes::kAlways; // a card may not come back from it
    IOPMAssertionID assertion = kIOPMNullAssertionID;
    windfall::mac::Keeper keeper({
        [&] { return run(start, 120); },
        [&] { return run({script, "card-stop"}, 27); },
        [] {
            const io_service_t service = wf_find_accelerator();
            if (service) IOObjectRelease(service);
            return service != 0;
        },
        windfall::mac::card_work,
        [&](bool on) {
            if (on) IOPMAssertionCreateWithName(kIOPMAssertPreventUserIdleSystemSleep, kIOPMAssertionLevelOn, CFSTR("Windfall: the graphics card in the dock is running"), &assertion);
            else IOPMAssertionRelease(assertion);
        },
        say,
    }, times);

    Power power{&keeper, 0};
    IONotificationPortRef port = nullptr;
    io_object_t notifier = 0;
    power.root = IORegisterForSystemPower(&power, &port, power_changes, &notifier);
    if (power.root) IONotificationPortSetDispatchQueue(port, dispatch_queue_create("windfall.power", nullptr));
    else say("macOS doesn't tell about sleep: stop the card before the Mac sleeps");
    std::thread([&] {
        for (int s = 0;;) if (!sigwait(&ends, &s)) keeper.quit();
    }).detach();
    const int result = keeper.run();
    _exit(result); // the other threads still hold the keeper
}
