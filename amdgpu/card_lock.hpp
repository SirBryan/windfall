// SPDX-License-Identifier: MIT
#pragma once
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

namespace windfall::amdgpu {

// The PSP's and the SMU's mailboxes take one message at a time, and more than one process may run on a started card:
// the display's, the video encoder's, `clocks`, `load`. Nests; for one thread at a time.
class CardLock {
public:
    CardLock() {
        if (depth_++) return;
#ifdef WINDFALL_MAC // nothing runs as root there
        fd_ = open("/tmp/windfall-card.lock", O_CREAT | O_RDONLY | O_NOFOLLOW | O_CLOEXEC, 0644);
#else
        fd_ = open("/var/run/windfall-card.lock", O_CREAT | O_RDWR | O_CLOEXEC, 0644);
#endif
        if (fd_ >= 0) flock(fd_, LOCK_EX);
    }
    CardLock(const CardLock &) = delete;
    ~CardLock() {
        if (!--depth_ && fd_ >= 0) close(fd_);
    }

private:
    static inline int depth_ = 0, fd_ = -1;
};

} // namespace windfall::amdgpu
