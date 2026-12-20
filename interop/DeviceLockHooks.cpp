/*---------------------------------------------------------*\
| DeviceLockHooks.cpp                                       |
|                                                           |
|   Lets the program that hosts OpenRGB lock a device       |
|   against its other users                                 |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include <atomic>
#include <map>
#include <string>
#include "DeviceLockHooks.h"

static std::atomic<DeviceLockHook> acquire_hook(nullptr);
static std::atomic<DeviceLockHook> release_hook(nullptr);

/*---------------------------------------------------------*\
| What this thread holds: path -> how often it took it, and |
| the release hook that goes with the acquire that it made  |
\*---------------------------------------------------------*/
struct HeldLock
{
    unsigned int    depth;
    DeviceLockHook  release;
};

static thread_local std::map<std::string, HeldLock> held_locks;

void SetDeviceLockHooks(DeviceLockHook acquire, DeviceLockHook release)
{
    acquire_hook = acquire;
    release_hook = release;
}

bool DeviceLockAcquire(const char* path)
{
    DeviceLockHook acquire = acquire_hook;
    DeviceLockHook release = release_hook;

    if(path == nullptr || acquire == nullptr || release == nullptr)
    {
        return false;
    }

    std::map<std::string, HeldLock>::iterator it = held_locks.find(path);

    if(it != held_locks.end())
    {
        it->second.depth++;
        return true;
    }

    acquire(path);
    held_locks[path] = { 1, release };
    return true;
}

void DeviceLockRelease(const char* path)
{
    if(path == nullptr)
    {
        return;
    }

    std::map<std::string, HeldLock>::iterator it = held_locks.find(path);

    if(it == held_locks.end())
    {
        return;
    }

    if(--it->second.depth == 0)
    {
        DeviceLockHook release = it->second.release;
        held_locks.erase(it);
        release(path);
    }
}
