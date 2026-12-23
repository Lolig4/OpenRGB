/*---------------------------------------------------------*\
| RGBController_RoccatKoneXPAir.h                           |
|                                                           |
|   RGBController for Roccat Kone XP Air mouse and its      |
|   charging dock                                           |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#pragma once

#include "RGBController.h"
#include "RoccatKoneXPAirController.h"

class RGBController_RoccatKoneXPAir : public RGBController
{
public:
    RGBController_RoccatKoneXPAir(RoccatKoneXPAirController* controller_ptr);
    ~RGBController_RoccatKoneXPAir();

    void        SetupZones();

    void        DeviceUpdateLEDs();
    void        DeviceUpdateZoneLEDs(int zone);
    void        DeviceUpdateSingleLED(int led);

    void        DeviceUpdateMode();

    int         GetBattery(bool* charging) { return(controller->GetBattery(charging)); }
    bool        IsAway() { return(controller->IsAway()); }

private:
    RoccatKoneXPAirController* controller;
};
