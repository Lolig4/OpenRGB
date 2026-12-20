/*---------------------------------------------------------*\
| CorsairCommanderCoreController.h                          |
|                                                           |
|   Driver for Corsair Commander Core                       |
|                                                           |
|   Jeff P.                                                 |
|   Nikola Jurkovic (jurkovic.nikola)           14 Aug 2025 |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#pragma once

#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <hidapi.h>
#include "RGBController.h"
#include "CorsairHubLock.h"

/*-----------------------------------------------------*\
| Packet size per device                                |
\*-----------------------------------------------------*/
#define CORSAIR_COMMANDER_CORE_PACKET_SIZE_V1       1025
#define CORSAIR_COMMANDER_CORE_PACKET_SIZE_V2       97
#define CORSAIR_COMMANDER_CORE_PACKET_SIZE_V3       65
#define CORSAIR_COMMANDER_CORE_XT_PACKET_SIZE       385

#define CORSAIR_COMMANDER_CORE_RGB_DATA_LENGTH      699
#define CORSAIR_COMMANDER_CORE_XT_RGB_DATA_LENGTH   1224

#define CORSAIR_QL_FAN_ZONE_OFFSET                  102
#define CORSAIR_COMMANDER_CORE_NUM_CHANNELS         6

#define CORSAIR_COMMANDER_CORE_PID                  0x0C1C
#define CORSAIR_COMMANDER_CORE2_PID                 0x0C32
#define CORSAIR_COMMANDER_CORE3_PID                 0x0C1D
#define CORSAIR_COMMANDER_CORE4_PID                 0x0C3C
#define CORSAIR_COMMANDER_CORE5_PID                 0x0C3D
#define CORSAIR_COMMANDER_CORE6_PID                 0x0C3E
#define CORSAIR_COMMANDER_CORE_XT_PID               0x0C2A

enum
{
    CORSAIR_COMMANDER_CORE_MODE_DIRECT          = 0x00,
};

/*-----------------------------------------------------*\
| Endpoint channels.  Colours use channel 0 (as the      |
| other programs do), everything else channel 1, so that |
| a colour endpoint is never closed by a read.           |
\*-----------------------------------------------------*/
#define CORSAIR_COMMANDER_CORE_COLOR_CHANNEL        0
#define CORSAIR_COMMANDER_CORE_DATA_CHANNEL         1

class CorsairCommanderCoreController
{
public:
    CorsairCommanderCoreController(hid_device* dev_handle, const char* path, int pid, std::string dev_name);
    ~CorsairCommanderCoreController();

    std::string GetFirmwareString();
    std::vector<unsigned short int> GetLedCounts();
    std::string GetLocationString();
    std::string GetNameString();
    int GetPidInt();

    /*-------------------------------------------------*\
    | false if the hub never answered or was unplugged  |
    \*-------------------------------------------------*/
    bool        IsAlive();

    void        SetDirectColor
                (
                    std::vector<RGBColor>,
                    std::vector<zone>
                );

    void        KeepaliveThread();
    void        SetFanMode(bool external_rgb_port);
    void        SetLedAmount(int led_amount);

private:
    hid_device*                                         dev;
    std::thread*                                        keepalive_thread;
    std::atomic<bool>                                   keepalive_thread_run;
    std::atomic<bool>                                   controller_ready;
    std::atomic<bool>                                   gone;
    std::atomic<bool>                                   software_mode;
    std::string                                         location;
    std::vector<RGBColor>                               lastcolors;
    std::vector<zone>                                   lastzones;
    std::vector<unsigned short int>                     led_counts;
    bool                                                led_counts_valid;
    std::atomic<bool>                                   pending_frame;
    std::string                                         name;
    unsigned short int                                  version[3] = {0, 0, 0};
    bool                                                version_valid;
    int                                                 packet_size;
    int                                                 command_res_size;
    int                                                 pid;
    std::chrono::time_point<std::chrono::steady_clock>  last_commit_time;
    std::chrono::time_point<std::chrono::steady_clock>  last_io_time;
    CorsairHubLock*                                     hub_lock;
    std::mutex                                          state_mutex;

    /*-------------------------------------------------*\
    | Speeds while the hub is in software mode          |
    \*-------------------------------------------------*/
    std::atomic<bool>                                   released;
    std::chrono::time_point<std::chrono::steady_clock>  speeds_due;
    std::chrono::time_point<std::chrono::steady_clock>  speeds_sent;
    unsigned int                                        speeds_round;
    unsigned int                                        speeds_failed;
    std::vector<unsigned char>                          speed_ports;
    std::vector<unsigned char>                          speed_modes;
    std::vector<unsigned char>                          speed_fixed;
    std::vector<unsigned char>                          speed_curves;
    std::vector<unsigned char>                          speed_last;

    bool        SendCommand(unsigned char command[2], unsigned char data[], unsigned short int data_len, unsigned char res[], bool dev_read = true, int retries = 3);
    bool        WriteData(unsigned char endpoint[2], unsigned char data_type[2], unsigned char data[], unsigned short int data_len, unsigned char channel = CORSAIR_COMMANDER_CORE_DATA_CHANNEL, int retries = 3);
    bool        ReadData(unsigned char endpoint[2], unsigned char data_type[2], std::vector<unsigned char>& data, int parts = 1);
    bool        SetSoftwareMode();
    void        SetHardwareMode();
    void        ProbePorts();
    bool        SendFrame(bool wake);
    bool        ReadStoredSpeeds();
    bool        FollowStoredSpeeds();
    void        KeepSpeeds();

    void        SendCommit();
    void        InitController();
};
