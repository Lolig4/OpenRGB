/*---------------------------------------------------------*\
| RazerDeviceGuard.cpp                                      |
|                                                           |
|   DeviceGuard for Razer devices                           |
|                                                           |
|   Aytac Kayadelen                             18 May 2024 |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include "RazerDeviceGuard.h"
#include "DeviceLockHooks.h"

RazerDeviceGuard::RazerDeviceGuard(const char* device_path) : DeviceGuard()
{
    path = device_path ? device_path : "";

#ifdef _WIN32
    mutex_handle = CreateWindowsMutex();
#endif
}

void RazerDeviceGuard::Acquire()
{
    /*-----------------------------------------------------*\
    | Hooks of the host program, if it set any: it takes    |
    | the same lock for the other users of the device       |
    \*-----------------------------------------------------*/
    if(!path.empty())
    {
        DeviceLockAcquire(path.c_str());
    }

#ifdef _WIN32
    while(true)
    {
        DWORD result = WaitForSingleObject(mutex_handle, INFINITE);

        if(result == WAIT_OBJECT_0)
        {
            break;
        }

        if(result == WAIT_ABANDONED)
        {
            ReleaseMutex(mutex_handle);
        }
    }
#endif
}

void RazerDeviceGuard::Release()
{
#ifdef _WIN32
    ReleaseMutex(mutex_handle);
#endif

    if(!path.empty())
    {
        DeviceLockRelease(path.c_str());
    }
}

#ifdef _WIN32

HANDLE RazerDeviceGuard::CreateWindowsMutex()
{
    SECURITY_DESCRIPTOR sd;
    InitializeSecurityDescriptor(&sd, SECURITY_DESCRIPTOR_REVISION);
    SetSecurityDescriptorDacl(&sd, TRUE, NULL, FALSE);

    SECURITY_ATTRIBUTES sa;
    sa.nLength = sizeof(SECURITY_ATTRIBUTES);
    sa.lpSecurityDescriptor = &sd;
    sa.bInheritHandle = FALSE;

    return CreateMutex(&sa, FALSE, "Global\\RazerLinkReadWriteGuardMutex");
}

#endif
