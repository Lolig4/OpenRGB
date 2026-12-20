/*---------------------------------------------------------*\
| RazerDevicesExtra.h                                       |
|                                                           |
|   Razer devices that are not in RazerDevices.cpp:         |
|   generated ones (RazerDevicesOpenRazer.cpp) and          |
|   hand-written ones (RazerDevicesManual.cpp)              |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#pragma once

#include "RazerDevices.h"

/*---------------------------------------------------------*\
| One device of a list.  The id and the name are constants, |
| so they can be read while static objects are made; the    |
| device is only read at detection time.  A list ends with  |
| an entry that has a NULL name.                            |
\*---------------------------------------------------------*/
typedef struct
{
    unsigned short                      pid;
    const char*                         name;
    const razer_device*                 device;
} razer_extra_entry;

/*---------------------------------------------------------*\
| A manual entry that replaces single values of the entry   |
| with the same ID, from OpenRGB's table or the generated   |
| list.  fields names the values to take from device.       |
| A list ends with an entry that has a NULL device.         |
\*---------------------------------------------------------*/
enum
{
    RAZER_OVERRIDE_NAME     = (1 << 0),
    RAZER_OVERRIDE_TYPE     = (1 << 1),
    RAZER_OVERRIDE_MATRIX   = (1 << 2),
    RAZER_OVERRIDE_TID      = (1 << 3),
    RAZER_OVERRIDE_LED_ID   = (1 << 4),
    RAZER_OVERRIDE_SIZE     = (1 << 5),     /* rows and cols */
    RAZER_OVERRIDE_ZONES    = (1 << 6),
    RAZER_OVERRIDE_LAYOUT   = (1 << 7)
};

typedef struct
{
    const razer_device*                 device;
    unsigned int                        fields;
} razer_extra_override;

extern const razer_extra_entry          razer_openrazer_entries[];
extern const razer_extra_entry          razer_manual_entries[];
extern const razer_extra_override       razer_manual_overrides[];

/*---------------------------------------------------------*\
| Makes device_list and RAZER_NUM_DEVICES: one entry per    |
| ID, from the manual list, else OpenRGB's table, else the  |
| generated list.  Once; called before detection.           |
\*---------------------------------------------------------*/
void razer_devices_merge();

/*---------------------------------------------------------*\
| Whether OpenRGB's own table has the ID                    |
\*---------------------------------------------------------*/
bool razer_own_has_pid(unsigned short pid);
