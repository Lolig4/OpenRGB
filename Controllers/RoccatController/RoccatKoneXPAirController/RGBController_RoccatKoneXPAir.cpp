/*---------------------------------------------------------*\
| RGBController_RoccatKoneXPAir.cpp                         |
|                                                           |
|   RGBController for Roccat Kone XP Air mouse and its      |
|   charging dock                                           |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include "RGBController_RoccatKoneXPAir.h"

/**------------------------------------------------------------------*\
    @name Roccat Kone XP Air Mouse
    @category Mouse
    @type USB
    @save :x:
    @direct :white_check_mark:
    @effects :x:
    @detectors DetectRoccatKoneXPAirMouseControllers
    @comment Wireless mouse through its dongle (1E7D:2CB6), lighting only.
        The wired mode (1E7D:2CB2) is not supported.
\*-------------------------------------------------------------------*/

/**------------------------------------------------------------------*\
    @name Roccat Kone XP Air Dock
    @category Accessory
    @type USB
    @save :x:
    @direct :white_check_mark:
    @effects :x:
    @detectors DetectRoccatKoneXPAirDockControllers
    @comment Charging dock (1E7D:2CB8), lighting only.
\*-------------------------------------------------------------------*/

RGBController_RoccatKoneXPAir::RGBController_RoccatKoneXPAir(RoccatKoneXPAirController* controller_ptr)
{
    controller                  = controller_ptr;

    name                        = controller->GetNameString();
    vendor                      = "Roccat";
    serial                      = controller->GetSerialString();
    location                    = controller->GetDeviceLocation();

    if(controller->GetModel() == ROCCAT_KONE_XP_AIR_DOCK)
    {
        type                    = DEVICE_TYPE_ACCESSORY;
        description             = "Roccat Kone XP Air Dock Device";
    }
    else
    {
        type                    = DEVICE_TYPE_MOUSE;
        description             = "Roccat Kone XP Air Mouse Device";
    }

    mode Direct;
    Direct.name                 = "Direct";
    Direct.value                = 0;
    Direct.flags                = MODE_FLAG_HAS_PER_LED_COLOR;
    Direct.color_mode           = MODE_COLORS_PER_LED;
    modes.push_back(Direct);

    SetupZones();
}

RGBController_RoccatKoneXPAir::~RGBController_RoccatKoneXPAir()
{
    Shutdown();

    delete controller;
}

void RGBController_RoccatKoneXPAir::SetupZones()
{
    if(controller->GetModel() == ROCCAT_KONE_XP_AIR_DOCK)
    {
        zone dock_zone;
        dock_zone.name          = "Dock";
        dock_zone.type          = ZONE_TYPE_LINEAR;
        dock_zone.leds_min      = ROCCAT_KONE_XP_AIR_DOCK_LED_COUNT;
        dock_zone.leds_max      = ROCCAT_KONE_XP_AIR_DOCK_LED_COUNT;
        dock_zone.leds_count    = ROCCAT_KONE_XP_AIR_DOCK_LED_COUNT;
        zones.push_back(dock_zone);

        const char* dock_led_names[ROCCAT_KONE_XP_AIR_DOCK_LED_COUNT] =
        {
            "Front Left",
            "Back Left",
            "Back Right",
            "Front Right"
        };

        for(unsigned int i = 0; i < ROCCAT_KONE_XP_AIR_DOCK_LED_COUNT; i++)
        {
            led new_led;
            new_led.name        = dock_led_names[i];
            leds.push_back(new_led);
        }
    }
    else
    {
        zone wheel_zone;
        wheel_zone.name         = "Scroll Wheel";
        wheel_zone.type         = ZONE_TYPE_SINGLE;
        wheel_zone.leds_min     = 1;
        wheel_zone.leds_max     = 1;
        wheel_zone.leds_count   = 1;
        zones.push_back(wheel_zone);

        zone side_zone;
        side_zone.name          = "Sides";
        side_zone.type          = ZONE_TYPE_LINEAR;
        side_zone.leds_min      = ROCCAT_KONE_XP_AIR_MOUSE_LED_COUNT - 1;
        side_zone.leds_max      = ROCCAT_KONE_XP_AIR_MOUSE_LED_COUNT - 1;
        side_zone.leds_count    = ROCCAT_KONE_XP_AIR_MOUSE_LED_COUNT - 1;
        zones.push_back(side_zone);

        const char* mouse_led_names[ROCCAT_KONE_XP_AIR_MOUSE_LED_COUNT] =
        {
            "Scroll Wheel",
            "Left Front",
            "Right Front",
            "Left Back",
            "Right Back"
        };

        for(unsigned int i = 0; i < ROCCAT_KONE_XP_AIR_MOUSE_LED_COUNT; i++)
        {
            led new_led;
            new_led.name        = mouse_led_names[i];
            leds.push_back(new_led);
        }
    }

    SetupColors();
}

void RGBController_RoccatKoneXPAir::DeviceUpdateLEDs()
{
    controller->SetColors(colors);
}

void RGBController_RoccatKoneXPAir::DeviceUpdateZoneLEDs(int /*zone_idx*/)
{
    DeviceUpdateLEDs();
}

void RGBController_RoccatKoneXPAir::DeviceUpdateSingleLED(int /*led_idx*/)
{
    DeviceUpdateLEDs();
}

void RGBController_RoccatKoneXPAir::DeviceUpdateMode()
{
    DeviceUpdateLEDs();
}
