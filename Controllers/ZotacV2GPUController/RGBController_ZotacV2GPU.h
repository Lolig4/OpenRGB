/*---------------------------------------------------------*\
| RGBController_ZotacV2GPU.h                                |
|                                                           |
|   RGBController for Zotac V2 GPU                          |
|                                                           |
|   Krzysztof Haładyn (krzys_h)                 16 Mar 2023 |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#pragma once

#include <map>
#include <string>
#include "RGBController.h"
#include "ZotacV2GPUController.h"

class RGBController_ZotacV2GPU : public RGBController
{
public:
    RGBController_ZotacV2GPU(ZotacV2GPUController* controller_ptr);
    ~RGBController_ZotacV2GPU();

    void SetupInitialValues();
    void SetupZones();

    void DeviceUpdateLEDs();
    void DeviceUpdateZoneLEDs(int zone);
    void DeviceUpdateSingleLED(int led);

    void DeviceUpdateMode();
    void DeviceUpdateZoneMode(int zone);

    /*-----------------------------------------------------*\
    | Sound activated modes: whether one runs, and how loud |
    | it is (0 to 100), to be told about five times a second|
    \*-----------------------------------------------------*/
    bool UsesSound();
    void SetSoundLevel(unsigned int percent);

    ZotacV2GPUConfig config;

private:
    ZotacV2GPUController* controller;

    bool on = false;
    std::map<int, std::string> written;     // What each entry got last, the card stores every write

    int FindSynchronizedZoneNum(int syncMode);
    bool ZonesApart();
    ZotacV2GPUZone ZoneConfig(const mode& m);
    void WriteMode(int zoneNum, int syncMode, const mode& m);
};
