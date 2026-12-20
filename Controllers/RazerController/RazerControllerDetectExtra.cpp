/*---------------------------------------------------------*\
| RazerControllerDetectExtra.cpp                            |
|                                                           |
|   Detector for the Razer devices of RazerDevicesExtra.h   |
|                                                           |
|   The device lists say nothing about the HID interface    |
|   that takes the control report, and it differs even     |
|   within a product family (OpenRGB's own table uses 0, 2  |
|   and 3).  So the detector looks at all interfaces of the |
|   device and takes the one whose report descriptor        |
|   declares the 90-byte feature report, the lowest if      |
|   several do.                                             |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include <cwchar>
#include <set>
#include <string>
#include <hidapi.h>
#include "DetectionManager.h"
#include "RazerControlReport.h"
#include "RazerDevicesExtra.h"

DetectedControllers DetectRazerControllers(hid_device_info* info, const std::string& name);

/*---------------------------------------------------------*\
| Whether the interface at path declares the control report |
\*---------------------------------------------------------*/
static bool HasControlReport(const char* path)
{
    hid_device* dev = hid_open_path(path);

    if(dev == NULL)
    {
        return false;
    }

    unsigned char descriptor[HID_API_MAX_REPORT_DESCRIPTOR_SIZE];
    int           size = hid_get_report_descriptor(dev, descriptor, sizeof(descriptor));

    hid_close(dev);

    return (size > 0) && RazerHasControlReport(descriptor, (std::size_t)size);
}

static bool SameSerial(const wchar_t* a, const wchar_t* b)
{
    if(a == NULL || b == NULL)
    {
        return (a == b);
    }

    return (wcscmp(a, b) == 0);
}

/*---------------------------------------------------------*\
| Whether info is the interface to use for its device.      |
| Interfaces of one device share vendor, product and        |
| serial; of those that declare the report the lowest       |
| interface number wins, so that only one controller opens  |
| the device.                                               |
\*---------------------------------------------------------*/
static bool IsControlInterface(hid_device_info* info)
{
    if(!HasControlReport(info->path))
    {
        return false;
    }

    bool             chosen = true;
    hid_device_info* all    = hid_enumerate(info->vendor_id, info->product_id);

    for(hid_device_info* other = all; other != NULL; other = other->next)
    {
        if(std::string(other->path) == info->path || !SameSerial(other->serial_number, info->serial_number))
        {
            continue;
        }

        bool lower = (other->interface_number < info->interface_number)
                  || (other->interface_number == info->interface_number && std::string(other->path) < info->path);

        if(lower && HasControlReport(other->path))
        {
            chosen = false;
            break;
        }
    }

    hid_free_enumeration(all);

    return chosen;
}

DetectedControllers DetectRazerExtraControllers(hid_device_info* info, const std::string& name)
{
    /*-----------------------------------------------------*\
    | A device OpenRGB's table has is detected by the       |
    | detector of that table; never open it twice           |
    \*-----------------------------------------------------*/
    if(razer_own_has_pid(info->product_id) || !IsControlInterface(info))
    {
        return DetectedControllers();
    }

    return DetectRazerControllers(info, name);
}

static void MergeRazerDevices()
{
    razer_devices_merge();
}

REGISTER_PRE_DETECTION_HOOK(MergeRazerDevices);

/*---------------------------------------------------------*\
| One detector per ID of the generated and manual lists     |
\*---------------------------------------------------------*/
class RazerExtraDetectors
{
public:
    RazerExtraDetectors()
    {
        std::set<unsigned short> seen;
        const razer_extra_entry* lists[] = { razer_manual_entries, razer_openrazer_entries };

        for(unsigned int l = 0; l < 2; l++)
        {
            for(const razer_extra_entry* entry = lists[l]; entry->name != NULL; entry++)
            {
                if(seen.insert(entry->pid).second)
                {
                    new HIDDeviceDetector(entry->name, DetectRazerExtraControllers, RAZER_VID, entry->pid, HID_INTERFACE_ANY, HID_USAGE_PAGE_ANY, HID_USAGE_ANY);
                }
            }
        }
    }
};

static RazerExtraDetectors razer_extra_detectors;
