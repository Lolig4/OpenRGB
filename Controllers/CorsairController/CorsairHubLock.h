/*---------------------------------------------------------*\
| CorsairHubLock.h                                          |
|                                                           |
|   Cooperative lock around transactions with a Corsair    |
|   hub, shared with other programs on the same machine    |
|                                                           |
|   Commander CORE: two programs (this one and, for        |
|   example, the liquidctl helper of CoolerControl) talk   |
|   to one hub.  A transaction (open endpoint, read/write, |
|   close) is only valid if nobody else changes the        |
|   endpoint in between, and a colour write that lands on  |
|   a speed endpoint is worse than a lost one.  Everybody  |
|   therefore takes flock(LOCK_EX) on the hidraw node for  |
|   the duration of one transaction.  flock is advisory,   |
|   needs no extra file (user and root can both open the   |
|   node), and is dropped by the kernel when the process   |
|   dies.                                                  |
|                                                           |
|   Presence: while this program keeps the hub in software |
|   mode it holds an open file description lock (F_OFD) of |
|   type read on byte 1 of the node.  A peer that is about |
|   to send "hardware mode" (CoolerControl does that after |
|   every poll) can see the lock with F_OFD_GETLK and      |
|   leaves the mode alone, otherwise the lighting would    |
|   fall back to the hub's own effect after every poll.    |
|                                                           |
|   Where no hidraw node is available (other platforms or  |
|   hidapi backends) the lock is a process-local mutex     |
|   only.                                                  |
|                                                           |
|   This file is part of the OpenRGB project               |
|   SPDX-License-Identifier: GPL-2.0-or-later              |
\*---------------------------------------------------------*/

#pragma once

#include <chrono>
#include <cstring>
#include <mutex>
#include <thread>

#ifdef __linux__
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

class CorsairHubLock
{
public:
    explicit CorsairHubLock(const char* hid_path)
    {
#ifdef __linux__
        if(hid_path != nullptr && strncmp(hid_path, "/dev/", 5) == 0)
        {
            fd = open(hid_path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        }
#else
        (void)hid_path;
#endif
    }

    ~CorsairHubLock()
    {
#ifdef __linux__
        if(fd >= 0)
        {
            close(fd);
        }
#endif
    }

    /*-----------------------------------------------------*\
    | Take the lock.  Returns false after timeout_ms; the   |
    | caller must then not touch the device (a skipped      |
    | transaction is always safe, an unlocked one is not).  |
    \*-----------------------------------------------------*/
    bool Acquire(int timeout_ms = 3000)
    {
        mutex.lock();

        if(depth == 0)
        {
#ifdef __linux__
            if(fd >= 0)
            {
                auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);

                while(flock(fd, LOCK_EX | LOCK_NB) != 0)
                {
                    if(std::chrono::steady_clock::now() >= deadline)
                    {
                        mutex.unlock();
                        return false;
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(2));
                }
            }
#endif
        }

        depth++;
        return true;
    }

    void Release()
    {
        if(--depth == 0)
        {
#ifdef __linux__
            if(fd >= 0)
            {
                flock(fd, LOCK_UN);
            }
#endif
        }
        mutex.unlock();
    }

    /*-----------------------------------------------------*\
    | Announce (or withdraw) that this program holds the    |
    | hub in software mode.                                 |
    \*-----------------------------------------------------*/
    void SetPresent(bool present)
    {
#ifdef __linux__
        if(fd >= 0 && present != is_present)
        {
            struct flock fl;
            memset(&fl, 0, sizeof(fl));
            fl.l_type   = present ? F_RDLCK : F_UNLCK;
            fl.l_whence = SEEK_SET;
            fl.l_start  = 1;
            fl.l_len    = 1;
            fcntl(fd, F_OFD_SETLK, &fl);
            is_present  = present;
        }
#else
        (void)present;
#endif
    }

private:
    std::recursive_mutex    mutex;
    int                     depth       = 0;
    int                     fd          = -1;
    bool                    is_present  = false;
};

/*---------------------------------------------------------*\
| Scope guard: if(!hold.Ok()) skip the transaction          |
\*---------------------------------------------------------*/
class CorsairHubLockHold
{
public:
    explicit CorsairHubLockHold(CorsairHubLock& l, int timeout_ms = 3000) : lock(l), ok(l.Acquire(timeout_ms)) {}
    ~CorsairHubLockHold() { if(ok) lock.Release(); }
    bool Ok() const { return ok; }

private:
    CorsairHubLock& lock;
    bool            ok;
};
