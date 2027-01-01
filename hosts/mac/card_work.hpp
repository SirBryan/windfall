// SPDX-License-Identifier: MIT
#pragma once
// Whether the card runs, for windfall-keeper and the menu bar icon (app/menu.mm)
#include <IOKit/IOKitLib.h>
#include <optional>

#include "keeper.hpp"
#include "windfall_abi.h"
#include "windfall_connect.h"
#include "windfall_service.h"

namespace windfall::mac {

// Submissions so far, or nothing: the card doesn't run
inline std::optional<uint64_t> card_work() {
    const io_service_t service = wf_find_accelerator();
    if (!service) return {};
    io_connect_t connection = 0;
    const kern_return_t opened = IOServiceOpen(service, mach_task_self(), 0, &connection);
    IOObjectRelease(service);
    if (opened != KERN_SUCCESS) return {};
    uint64_t info[10] = {};
    uint32_t n = 10;
    const bool ok = IOConnectCallScalarMethod(connection, WF_SEL_INFO, nullptr, 0, info, &n) == KERN_SUCCESS && n >= 9 &&
                    (info[0] || info[8] & WF_CAP_NVIDIA);
    IOServiceClose(connection);
    if (!ok) return {};
#ifndef WINDFALL_KERNEL // launchd's job runs the card there, without this lock
    // The driver doesn't notice a server that was killed: nobody answers the card's firmware then
    if (info[8] & WF_CAP_NVIDIA && !lock_held("/tmp/windfall-nvidia.lock")) return {};
#endif
    return n == 10 ? info[9] : 0; // a driver from before RESET doesn't count
}

} // namespace windfall::mac
