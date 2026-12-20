/*---------------------------------------------------------*\
| DeviceLockHooks.h                                         |
|                                                           |
|   Lets the program that hosts OpenRGB lock a device       |
|   against its other users: a guard calls the hooks with   |
|   the path of the device before a command and after its   |
|   answer                                                  |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#pragma once

typedef void (*DeviceLockHook)(const char* path);

/*---------------------------------------------------------*\
| Set once, before any device is opened.  Both NULL: no     |
| hooks, which is the default.  The hooks may block.        |
\*---------------------------------------------------------*/
void SetDeviceLockHooks(DeviceLockHook acquire, DeviceLockHook release);

/*---------------------------------------------------------*\
| Take and give back the lock of the device at path.  A     |
| thread that holds it takes it again without waiting; only |
| the outermost release gives it back.  Returns false and   |
| does nothing if no hooks are set.                         |
\*---------------------------------------------------------*/
bool DeviceLockAcquire(const char* path);
void DeviceLockRelease(const char* path);
