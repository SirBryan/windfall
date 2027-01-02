// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>

struct SoundCard {
    volatile uint8_t *regs; // BAR0 of the card's HD Audio function
    volatile uint8_t *ram;  // windfall::Hda::kRamBytes of it; the card doesn't see the CPU's caches
    uint64_t bus;           // where the card sees `ram`
    // Whether the link that shows the picture has a monitor, and if that is DisplayPort (an Nvidia card's codec says that itself)
    bool (*connected)(void *cookie, bool &dp);
    void *cookie;
    bool dock; // the card can go away: no look at the registers while `connected` says no
};
// Plays what the Core Audio plug-in writes, until launchd stops it. Runs as root.
[[noreturn]] void run_sound(const SoundCard &card);
