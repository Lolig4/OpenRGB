/*---------------------------------------------------------*\
| RazerDevicesExtra.cpp                                     |
|                                                           |
|   Puts the device lists of the Razer controllers together |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include <mutex>
#include <vector>
#include "RazerDevicesExtra.h"

/*---------------------------------------------------------*\
| Set by razer_devices_merge(), before the first detection  |
\*---------------------------------------------------------*/
unsigned int        RAZER_NUM_DEVICES   = 0;
const razer_device** device_list        = NULL;

bool razer_own_has_pid(unsigned short pid)
{
    for(unsigned int i = 0; i < RAZER_NUM_OWN_DEVICES; i++)
    {
        if(razer_own_device_list[i]->pid == pid)
        {
            return true;
        }
    }

    return false;
}

static int FindDevice(const std::vector<const razer_device*>& list, unsigned short pid)
{
    for(std::size_t i = 0; i < list.size(); i++)
    {
        if(list[i]->pid == pid)
        {
            return (int)i;
        }
    }

    return -1;
}

static void Override(razer_device* device, const razer_extra_override& change)
{
    const razer_device* from = change.device;

    if(change.fields & RAZER_OVERRIDE_NAME)    device->name            = from->name;
    if(change.fields & RAZER_OVERRIDE_TYPE)    device->type            = from->type;
    if(change.fields & RAZER_OVERRIDE_MATRIX)  device->matrix_type     = from->matrix_type;
    if(change.fields & RAZER_OVERRIDE_TID)     device->transaction_id  = from->transaction_id;
    if(change.fields & RAZER_OVERRIDE_LED_ID)  device->led_id          = from->led_id;
    if(change.fields & RAZER_OVERRIDE_LAYOUT)  device->layout          = from->layout;

    if(change.fields & RAZER_OVERRIDE_SIZE)
    {
        device->rows            = from->rows;
        device->cols            = from->cols;
    }

    if(change.fields & RAZER_OVERRIDE_ZONES)
    {
        for(unsigned int zone = 0; zone < RAZER_MAX_ZONES; zone++)
        {
            device->zones[zone] = from->zones[zone];
        }
    }
}

void razer_devices_merge()
{
    static std::once_flag               merged_once;
    static std::vector<const razer_device*> merged;

    std::call_once(merged_once, []()
    {
        /*-------------------------------------------------*\
        | OpenRGB's table first                             |
        \*-------------------------------------------------*/
        for(unsigned int i = 0; i < RAZER_NUM_OWN_DEVICES; i++)
        {
            merged.push_back(razer_own_device_list[i]);
        }

        /*-------------------------------------------------*\
        | Generated entries only for IDs OpenRGB lacks      |
        \*-------------------------------------------------*/
        for(const razer_extra_entry* entry = razer_openrazer_entries; entry->name != NULL; entry++)
        {
            if(entry->device != NULL && FindDevice(merged, entry->device->pid) < 0)
            {
                merged.push_back(entry->device);
            }
        }

        /*-------------------------------------------------*\
        | Manual entries win over both                      |
        \*-------------------------------------------------*/
        for(const razer_extra_entry* entry = razer_manual_entries; entry->name != NULL; entry++)
        {
            int index = (entry->device != NULL) ? FindDevice(merged, entry->device->pid) : -1;

            if(entry->device == NULL)
            {
                continue;
            }

            if(index >= 0)
            {
                merged[index] = entry->device;
            }
            else
            {
                merged.push_back(entry->device);
            }
        }

        /*-------------------------------------------------*\
        | Single values of manual overrides                 |
        \*-------------------------------------------------*/
        for(const razer_extra_override* change = razer_manual_overrides; change->device != NULL; change++)
        {
            int index = FindDevice(merged, change->device->pid);

            if(index >= 0)
            {
                razer_device* copy = new razer_device(*merged[index]);
                Override(copy, *change);
                merged[index] = copy;
            }
        }

        device_list         = merged.data();
        RAZER_NUM_DEVICES   = (unsigned int)merged.size();
    });
}
