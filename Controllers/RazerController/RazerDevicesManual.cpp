/*---------------------------------------------------------*\
| RazerDevicesManual.cpp                                    |
|                                                           |
|   Hand-written Razer device entries                       |
|                                                           |
|   cargo xtask razer-devices never touches this file.      |
|                                                           |
|   Rank for one USB ID: an entry here, then the entry in   |
|   RazerDevices.cpp, then the generated one in             |
|   RazerDevicesOpenRazer.cpp.  The generator skips IDs     |
|   that are here and reports those OpenRGB has by now.     |
|                                                           |
|   Whole entry: define a razer_zone and a razer_device as  |
|   in RazerDevices.cpp (write the ID as a number or as a  |
|   RAZER_*_PID name), then list it as                      |
|       { 0x1234, "Razer Name", &my_device },               |
|   in razer_manual_entries.  Detection needs nothing else. |
|                                                           |
|   Single values of an existing entry (key names, layout,  |
|   zones, LED ID ...): define a razer_device with the same |
|   ID that holds the new values and list it as             |
|       { &my_values, RAZER_OVERRIDE_ZONES | ... },         |
|   in razer_manual_overrides.  See RazerDevicesExtra.h.    |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include "RazerDevicesExtra.h"

const razer_extra_entry razer_manual_entries[] =
{
    { 0, NULL, NULL }
};

const razer_extra_override razer_manual_overrides[] =
{
    { NULL, 0 }
};
