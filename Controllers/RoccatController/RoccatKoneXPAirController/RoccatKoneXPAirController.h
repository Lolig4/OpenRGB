/*---------------------------------------------------------*\
| RoccatKoneXPAirController.h                               |
|                                                           |
|   Driver for Roccat Kone XP Air mouse (through its        |
|   wireless dongle) and its charging dock                  |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#pragma once

#include <atomic>
#include <chrono>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <hidapi.h>
#include "RGBController.h"

enum
{
    ROCCAT_KONE_XP_AIR_MOUSE        = 0,
    ROCCAT_KONE_XP_AIR_DOCK         = 1
};

#define ROCCAT_KONE_XP_AIR_MOUSE_LED_COUNT          5       /* wheel, left front, right front, left back, right back */
#define ROCCAT_KONE_XP_AIR_DOCK_LED_COUNT           4       /* front left, back left, back right, front right        */

#define ROCCAT_KONE_XP_AIR_MOUSE_REPORT_LENGTH      30
#define ROCCAT_KONE_XP_AIR_DOCK_SETUP_LENGTH        39
#define ROCCAT_KONE_XP_AIR_DOCK_MODE_LENGTH         5
#define ROCCAT_KONE_XP_AIR_DOCK_COLOR_LENGTH        17

#define ROCCAT_KONE_XP_AIR_MOUSE_MIN_INTERVAL_MS    50      /* radio link: at most about 20 updates per second */
#define ROCCAT_KONE_XP_AIR_DOCK_MIN_INTERVAL_MS     30
#define ROCCAT_KONE_XP_AIR_KEEPALIVE_MS             1000    /* resend the last colours after this long without news */
#define ROCCAT_KONE_XP_AIR_BATTERY_MS               1000    /* between two looks at the battery: shows charging soon, each look holds the light for 0.1 s */
#define ROCCAT_KONE_XP_AIR_BATTERY_RETRY_MS         1000    /* after a look that got no answer                      */
#define ROCCAT_KONE_XP_AIR_RETRY_MS                 300     /* between two looks for a mouse that is away           */
#define ROCCAT_KONE_XP_AIR_SETTLE_MS                1000    /* from its first answer until it is set up              */

class RoccatKoneXPAirController
{
public:
    RoccatKoneXPAirController(hid_device* dev_handle, const hid_device_info& info, std::string dev_name, int dev_model);
    ~RoccatKoneXPAirController();

    std::string     GetDeviceLocation();
    std::string     GetNameString();
    std::string     GetSerialString();
    int             GetModel();
    unsigned int    GetLEDCount();

    /*-----------------------------------------------------*\
    | Sends the lighting setup packets.  Blocks for up to    |
    | about 300 ms on the mouse.  Called once from the       |
    | detector; afterwards only the worker thread calls it.  |
    \*-----------------------------------------------------*/
    bool            Setup();

    /*-----------------------------------------------------*\
    | Queues colours for the worker thread; never blocks.    |
    \*-----------------------------------------------------*/
    void            SetColors(const std::vector<RGBColor>& colors);

    /*-----------------------------------------------------*\
    | Charge of the mouse in percent, -1 while unknown.      |
    | The worker thread asks for it between two frames.      |
    \*-----------------------------------------------------*/
    int             GetBattery(bool* charging);
    bool            IsAway();

    /*-----------------------------------------------------*\
    | Held while talking to the mouse: libratbag's driver    |
    | for its settings takes the same lock on the node       |
    \*-----------------------------------------------------*/
    void            LockNode(bool lock);

private:
    hid_device*                             dev;
    std::string                             location;
    std::string                             name;
    int                                     model;

    std::thread                             worker;
    std::mutex                              mtx;
    std::condition_variable                 cv;
    bool                                    stop            = false;
    bool                                    pending         = false;
    bool                                    have_colors     = false;
    std::vector<RGBColor>                   colors;

    bool                                    needs_setup     = false;
    bool                                    failed          = false;
    bool                                    resting         = false;
    bool                                    failure_logged  = false;

    std::atomic<int>                        battery         = -1;
    std::atomic<bool>                       battery_charging = false;
    std::atomic<bool>                       away            = false;

    bool            SendFeature(const unsigned char* data, size_t data_len, size_t report_len);
    bool            SendColors(const std::vector<RGBColor>& send_colors);
    bool            ReadBattery();
    void            WorkerLoop();

    int                                     lock_fd         = -1;
};
