/*---------------------------------------------------------*\
| RazerDeviceGuard.h                                      |
|                                                           |
|   DeviceGuard for Razer devices                           |
|                                                           |
|   Aytac Kayadelen                             18 May 2024 |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#pragma once

#include <string>
#include "DeviceGuard.h"

#ifdef _WIN32
#include <Windows.h>
#endif

class RazerDeviceGuard : public DeviceGuard
{
public:
    RazerDeviceGuard(const char* device_path = nullptr);

    void Acquire() override;
    void Release() override;

private:
    std::string path;

#ifdef _WIN32
    HANDLE mutex_handle;

    HANDLE CreateWindowsMutex();
#endif
};
