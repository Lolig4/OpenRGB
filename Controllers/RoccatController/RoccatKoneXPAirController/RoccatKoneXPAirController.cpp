/*---------------------------------------------------------*\
| RoccatKoneXPAirController.cpp                             |
|                                                           |
|   Driver for Roccat Kone XP Air mouse (through its        |
|   wireless dongle) and its charging dock                  |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include <algorithm>
#include <cstring>
#ifdef __linux__
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif
#include "LogManager.h"
#include "RoccatKoneXPAirController.h"
#include "StringUtils.h"

/*---------------------------------------------------------*\
| Only lighting packets are ever sent.  All of them are     |
| HID feature reports, zero padded to the full report size, |
| first byte = report id.                                   |
\*---------------------------------------------------------*/

/*---------------------------------------------------------*\
| Dock, report 0x02 (39 bytes): lighting setup              |
| Dock, report 0x01 (5 bytes):  direct mode                 |
\*---------------------------------------------------------*/
static const unsigned char dock_setup[ROCCAT_KONE_XP_AIR_DOCK_SETUP_LENGTH] =
{
    0x02, 0x00, 0x09, 0x12, 0xFA, 0x00, 0xFF, 0x00, 0x00, 0xFF,
    0x09, 0x12, 0xFA, 0x00, 0xFF, 0x7D, 0x00, 0xFF, 0x09, 0x12,
    0xFA, 0x00, 0xFF, 0xFF, 0x00, 0xFF, 0x09, 0x12, 0xFA, 0x00,
    0x7D, 0xFF, 0x00, 0xFF, 0x00, 0x00, 0x01, 0xFF, 0x00
};

static const unsigned char dock_direct[3] = { 0x01, 0xFF, 0xFF };

/*---------------------------------------------------------*\
| Mouse, report 0x06 (30 bytes).  Byte 1 = 0x01 addresses   |
| the mouse behind the dongle.                              |
\*---------------------------------------------------------*/
struct mouse_packet
{
    unsigned char   data[9];
    size_t          length;
};

static const mouse_packet mouse_setup[] =
{
    { { 0x06, 0x01, 0x13, 0x07, 0x02                                     }, 5 },
    { { 0x06, 0x00, 0x00, 0x04                                           }, 4 },
    { { 0x06, 0x00, 0x00, 0x05                                           }, 4 },
    { { 0x06, 0x01, 0x35, 0x07                                           }, 4 },
    { { 0x06, 0x01, 0x00, 0x04                                           }, 4 },
    { { 0x06, 0x01, 0x00, 0x05                                           }, 4 },
    { { 0x06, 0x01, 0x4E, 0x06, 0x04, 0x01, 0x01, 0x01, 0xFF             }, 9 },    /* direct mode */
    { { 0x06, 0x01, 0x44, 0x07                                           }, 4 }     /* apply       */
};

static const unsigned char mouse_color_header[8] = { 0x06, 0x01, 0x4D, 0x06, 0x15, 0x00, 0x00, 0x00 };

RoccatKoneXPAirController::RoccatKoneXPAirController(hid_device* dev_handle, const hid_device_info& info, std::string dev_name, int dev_model)
{
    dev         = dev_handle;
    location    = info.path;
    name        = dev_name;
    model       = dev_model;

#ifdef __linux__
    lock_fd     = open(info.path, O_RDONLY | O_CLOEXEC);
#endif
}

void RoccatKoneXPAirController::LockNode(bool lock)
{
#ifdef __linux__
    if(lock_fd >= 0)
    {
        flock(lock_fd, lock ? LOCK_EX : LOCK_UN);
    }
#endif
}

RoccatKoneXPAirController::~RoccatKoneXPAirController()
{
    if(worker.joinable())
    {
        {
            std::lock_guard<std::mutex> lock(mtx);
            stop = true;
        }
        cv.notify_all();
        worker.join();
    }

    hid_close(dev);

#ifdef __linux__
    if(lock_fd >= 0)
    {
        close(lock_fd);
    }
#endif
}

std::string RoccatKoneXPAirController::GetDeviceLocation()
{
    return("HID: " + location);
}

std::string RoccatKoneXPAirController::GetNameString()
{
    return(name);
}

std::string RoccatKoneXPAirController::GetSerialString()
{
    wchar_t serial_string[128];
    int ret = hid_get_serial_number_string(dev, serial_string, 128);

    if(ret != 0)
    {
        return("");
    }

    return(StringUtils::wstring_to_string(serial_string));
}

int RoccatKoneXPAirController::GetModel()
{
    return(model);
}

unsigned int RoccatKoneXPAirController::GetLEDCount()
{
    return((model == ROCCAT_KONE_XP_AIR_DOCK) ? ROCCAT_KONE_XP_AIR_DOCK_LED_COUNT : ROCCAT_KONE_XP_AIR_MOUSE_LED_COUNT);
}

bool RoccatKoneXPAirController::SendFeature(const unsigned char* data, size_t data_len, size_t report_len)
{
    unsigned char usb_buf[ROCCAT_KONE_XP_AIR_DOCK_SETUP_LENGTH > ROCCAT_KONE_XP_AIR_MOUSE_REPORT_LENGTH ? ROCCAT_KONE_XP_AIR_DOCK_SETUP_LENGTH : ROCCAT_KONE_XP_AIR_MOUSE_REPORT_LENGTH];

    memset(usb_buf, 0x00, sizeof(usb_buf));
    memcpy(usb_buf, data, std::min(data_len, report_len));

    int ret = hid_send_feature_report(dev, usb_buf, report_len);

    if(ret < 0)
    {
        /*-------------------------------------------------*\
        | Log the first failure of a series only            |
        \*-------------------------------------------------*/
        if(!failure_logged)
        {
            failure_logged = true;
            LOG_ERROR("[%s] hid_send_feature_report (report 0x%02X) failed: %ls", name.c_str(), usb_buf[0], hid_error(dev));
        }

        return(false);
    }

    return(true);
}

bool RoccatKoneXPAirController::Setup()
{
    if(model == ROCCAT_KONE_XP_AIR_DOCK)
    {
        return(SendFeature(dock_setup, sizeof(dock_setup), ROCCAT_KONE_XP_AIR_DOCK_SETUP_LENGTH)
            && SendFeature(dock_direct, sizeof(dock_direct), ROCCAT_KONE_XP_AIR_DOCK_MODE_LENGTH));
    }

    for(size_t i = 0; i < sizeof(mouse_setup) / sizeof(mouse_setup[0]); i++)
    {
        if(!SendFeature(mouse_setup[i].data, mouse_setup[i].length, ROCCAT_KONE_XP_AIR_MOUSE_REPORT_LENGTH))
        {
            return(false);
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(30));
    }

    return(true);
}

/*---------------------------------------------------------*\
| Command 0x44, read (0x07).  Answer: 06 01 44 08 <length>  |
| <connected> <0 = charging> <percent> ...                  |
\*---------------------------------------------------------*/
bool RoccatKoneXPAirController::ReadBattery()
{
    unsigned char usb_buf[ROCCAT_KONE_XP_AIR_MOUSE_REPORT_LENGTH] = { 0x06, 0x01, 0x44, 0x07 };

    if(hid_send_feature_report(dev, usb_buf, sizeof(usb_buf)) < 0)
    {
        return(false);
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(60));

    memset(usb_buf, 0x00, sizeof(usb_buf));
    usb_buf[0] = 0x06;

    if(hid_get_feature_report(dev, usb_buf, sizeof(usb_buf)) < 8)
    {
        return(false);
    }

    /*-----------------------------------------------------*\
    | A mouse that connected to the dongle again (switched   |
    | off and on, woke up) answers 06 01 44 0C and shows its |
    | own lighting until it gets the setup again.            |
    \*-----------------------------------------------------*/
    if(usb_buf[1] == 0x01 && usb_buf[2] == 0x44 && usb_buf[3] != 0x08)
    {
        needs_setup = true;
        return(false);
    }

    if(usb_buf[1] != 0x01 || usb_buf[2] != 0x44 || usb_buf[3] != 0x08 || usb_buf[5] != 0x01 || usb_buf[7] > 100)
    {
        return(false);
    }

    battery_charging    = (usb_buf[6] == 0x00);
    battery             = usb_buf[7];

    return(true);
}

int RoccatKoneXPAirController::GetBattery(bool* charging)
{
    *charging = battery_charging;

    return(battery);
}

bool RoccatKoneXPAirController::SendColors(const std::vector<RGBColor>& send_colors)
{
    unsigned int led_count = GetLEDCount();

    if(model == ROCCAT_KONE_XP_AIR_DOCK)
    {
        unsigned char usb_buf[ROCCAT_KONE_XP_AIR_DOCK_COLOR_LENGTH];

        memset(usb_buf, 0x00, sizeof(usb_buf));
        usb_buf[0] = 0x03;

        for(unsigned int i = 0; i < led_count && i < send_colors.size(); i++)
        {
            usb_buf[1 + 4 * i] = RGBGetRValue(send_colors[i]);
            usb_buf[2 + 4 * i] = RGBGetGValue(send_colors[i]);
            usb_buf[3 + 4 * i] = RGBGetBValue(send_colors[i]);
            usb_buf[4 + 4 * i] = 0xFF;
        }

        return(SendFeature(usb_buf, sizeof(usb_buf), sizeof(usb_buf)));
    }

    unsigned char usb_buf[ROCCAT_KONE_XP_AIR_MOUSE_REPORT_LENGTH];

    memset(usb_buf, 0x00, sizeof(usb_buf));
    memcpy(usb_buf, mouse_color_header, sizeof(mouse_color_header));

    for(unsigned int i = 0; i < led_count && i < send_colors.size(); i++)
    {
        usb_buf[8 + 3 * i] = RGBGetRValue(send_colors[i]);
        usb_buf[9 + 3 * i] = RGBGetGValue(send_colors[i]);
        usb_buf[10 + 3 * i] = RGBGetBValue(send_colors[i]);
    }

    return(SendFeature(usb_buf, sizeof(usb_buf), sizeof(usb_buf)));
}

void RoccatKoneXPAirController::SetColors(const std::vector<RGBColor>& new_colors)
{
    {
        std::lock_guard<std::mutex> lock(mtx);

        colors      = new_colors;
        have_colors = true;
        pending     = true;

        if(!worker.joinable())
        {
            worker = std::thread(&RoccatKoneXPAirController::WorkerLoop, this);
        }
    }

    cv.notify_all();
}

void RoccatKoneXPAirController::WorkerLoop()
{
    typedef std::chrono::steady_clock clock;

    const clock::duration min_interval  = std::chrono::milliseconds((model == ROCCAT_KONE_XP_AIR_DOCK) ? ROCCAT_KONE_XP_AIR_DOCK_MIN_INTERVAL_MS : ROCCAT_KONE_XP_AIR_MOUSE_MIN_INTERVAL_MS);
    const clock::duration keepalive     = std::chrono::milliseconds(ROCCAT_KONE_XP_AIR_KEEPALIVE_MS);
    const clock::duration retry         = std::chrono::milliseconds(ROCCAT_KONE_XP_AIR_RETRY_MS);

    clock::time_point   last_send       = clock::now() - keepalive;
    clock::time_point   not_before      = clock::now();
    clock::time_point   battery_due     = clock::now();

    std::unique_lock<std::mutex> lock(mtx);

    while(!stop)
    {
        /*-------------------------------------------------*\
        | New colours are sent after min_interval, a        |
        | keep-alive after keepalive; never before          |
        | not_before (set after a failure)                  |
        \*-------------------------------------------------*/
        clock::time_point due = std::max(last_send + keepalive, not_before);

        if(pending)
        {
            due = std::max(last_send + min_interval, not_before);
        }

        /*-------------------------------------------------*\
        | Sleep until due, unless SetColors or the          |
        | destructor wakes us earlier                       |
        \*-------------------------------------------------*/
        bool was_pending = pending;

        cv.wait_until(lock, due, [this, was_pending]{ return(stop || (pending != was_pending)); });

        if(stop)
        {
            break;
        }

        if(pending != was_pending || clock::now() < due || !have_colors)
        {
            continue;
        }

        std::vector<RGBColor> send_colors = colors;
        pending = false;

        lock.unlock();

        LockNode(true);

        bool ok = true;

        if(needs_setup)
        {
            ok = Setup();
        }

        if(ok)
        {
            needs_setup = false;
            ok          = SendColors(send_colors);
        }

        if(ok && model == ROCCAT_KONE_XP_AIR_MOUSE && clock::now() >= battery_due)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(30));

            bool read   = ReadBattery();

            battery_due = clock::now() + std::chrono::milliseconds(read ? ROCCAT_KONE_XP_AIR_BATTERY_MS : ROCCAT_KONE_XP_AIR_BATTERY_RETRY_MS);

            /*---------------------------------------------*\
            | Asleep or switched off: no value is better    |
            | than an old one that looks current            |
            \*---------------------------------------------*/
            if(!read)
            {
                battery = -1;
            }
        }
        else if(!ok)
        {
            battery = -1;
        }

        LockNode(false);

        lock.lock();

        last_send = clock::now();

        if(ok)
        {
            if(failure_logged)
            {
                failure_logged = false;
                LOG_INFO("[%s] Device is answering again", name.c_str());
            }

            not_before = last_send;
        }
        else
        {
            /*---------------------------------------------*\
            | Asleep or out of range: the mouse needs the   |
            | setup again when it comes back.  Try again    |
            | later, without flooding the log.              |
            \*---------------------------------------------*/
            needs_setup = true;
            not_before  = last_send + retry;
        }
    }
}
