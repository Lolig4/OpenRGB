/*---------------------------------------------------------*\
| CorsairCommanderCoreController.cpp                        |
|                                                           |
|   Driver for Corsair Commander Core                       |
|                                                           |
|   Jeff P.                                                 |
|   Nikola Jurkovic (jurkovic.nikola)           14 Aug 2025 |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include <algorithm>
#include <cstring>
#include <iomanip>
#include <iostream>
#include "CorsairCommanderCoreController.h"

using namespace std::chrono_literals;

/*---------------------------------------------------------*\
| Every request is answered by a report that starts with    |
| 0x00 and echoes the command byte.  hidraw gives every     |
| program that has the node open its own copy of every      |
| report, so answers meant for another program (the         |
| CoolerControl helper, for example) turn up here and must  |
| be skipped, and answers to a request that timed out turn  |
| up late.                                                  |
\*---------------------------------------------------------*/
#define CORSAIR_COMMANDER_CORE_ANSWER_TIMEOUT_MS    500
#define CORSAIR_COMMANDER_CORE_KEEPALIVE_MS         1000
#define CORSAIR_COMMANDER_CORE_FRAME_INTERVAL_MS    33

/*---------------------------------------------------------*\
| In software mode, which colours need, the hub no longer   |
| follows the speeds stored in it, neither fixed ones nor   |
| curves: it waits for speeds from the host.  So the driver |
| reads what is stored there (CoolerControl and liquidctl   |
| only ever change that) and the temperature, and sends the |
| speeds the hub would have set itself.  If it cannot, the  |
| hub goes back to hardware mode: light matters less than a |
| pump.                                                     |
\*---------------------------------------------------------*/
#define CORSAIR_COMMANDER_CORE_SPEED_INTERVAL_MS    1000
#define CORSAIR_COMMANDER_CORE_SPEED_REPEAT_MS      5000
#define CORSAIR_COMMANDER_CORE_SPEED_RETRY_MS       10000
#define CORSAIR_COMMANDER_CORE_SPEED_FAILURES       3
#define CORSAIR_COMMANDER_CORE_SPEED_FIXED          0
#define CORSAIR_COMMANDER_CORE_SPEED_CURVE          2
#define CORSAIR_COMMANDER_CORE_SPEED_CONNECTED      7

CorsairCommanderCoreController::CorsairCommanderCoreController(hid_device* dev_handle, const char* path, int pid, std::string dev_name)
{
    dev                     = dev_handle;
    location                = path;
    name                    = dev_name;
    keepalive_thread_run    = 1;
    controller_ready        = 0;
    gone                    = false;
    software_mode           = false;
    led_counts_valid        = false;
    pending_frame           = false;
    version_valid           = false;
    packet_size             = CORSAIR_COMMANDER_CORE_PACKET_SIZE_V2;
    command_res_size        = packet_size - 4;
    this->pid               = pid;
    hub_lock                = new CorsairHubLock(path);
    last_commit_time        = std::chrono::steady_clock::now();
    last_io_time            = std::chrono::steady_clock::now();
    released                = false;
    speeds_due              = std::chrono::steady_clock::now();
    speeds_sent             = std::chrono::steady_clock::now();
    speeds_round            = 0;
    speeds_failed           = 0;

    if(pid == CORSAIR_COMMANDER_CORE2_PID)
    {
        packet_size         = CORSAIR_COMMANDER_CORE_PACKET_SIZE_V3;
        command_res_size    = packet_size - 4;
    }
    else if(pid == CORSAIR_COMMANDER_CORE_XT_PID)
    {
        /*-----------------------------------------------------*\
        | Commander Core XT                                     |
        \*-----------------------------------------------------*/
        packet_size         = CORSAIR_COMMANDER_CORE_XT_PACKET_SIZE;
        command_res_size    = packet_size - 4;
    }

    /*-----------------------------------------------------*\
    | Initialize controller                                 |
    \*-----------------------------------------------------*/
    InitController();

    /*-----------------------------------------------------*\
    | Start keepalive thread                                |
    \*-----------------------------------------------------*/
    keepalive_thread = new std::thread(&CorsairCommanderCoreController::KeepaliveThread, this);
}

CorsairCommanderCoreController::~CorsairCommanderCoreController()
{
    /*-----------------------------------------------------*\
    | Stop the keepalive thread first, nothing may talk to  |
    | the hub after the hardware mode packet                |
    \*-----------------------------------------------------*/
    keepalive_thread_run = 0;
    keepalive_thread->join();
    delete keepalive_thread;

    /*-----------------------------------------------------*\
    | Hardware mode.  This is a single mode packet and no   |
    | speed is written: the hub then runs the speed setup   |
    | stored in it, which is what CoolerControl keeps up to |
    | date, so a pump that CoolerControl drives is neither  |
    | stopped nor slowed by this.  If the lock is not       |
    | obtained or the hub is gone nothing is sent; the hub  |
    | falls back to hardware mode by itself when it hears   |
    | nothing.                                              |
    \*-----------------------------------------------------*/
    if(!gone && software_mode)
    {
        SetHardwareMode();
    }

    /*-----------------------------------------------------*\
    | Close HID device                                      |
    \*-----------------------------------------------------*/
    hid_close(dev);
    delete hub_lock;
}

bool CorsairCommanderCoreController::IsAlive()
{
    return(version_valid && !gone);
}

void CorsairCommanderCoreController::InitController()
{
    /*-----------------------------------------------------*\
    | Get version                                           |
    \*-----------------------------------------------------*/
    unsigned char command[2] = {0x02, 0x13};
    unsigned char* res = new unsigned char[command_res_size];

    if(SendCommand(command, NULL, 0, res))
    {
        version[0]      = res[0];
        version[1]      = res[1];
        version[2]      = res[2];
        version_valid   = true;
    }
    delete[] res;

    if(!version_valid)
    {
        /*-------------------------------------------------*\
        | No answer: do not configure a hub that is not     |
        | there, the detector drops the device              |
        \*-------------------------------------------------*/
        return;
    }

    if(pid == CORSAIR_COMMANDER_CORE_PID && version[0] == 1)
    {
        packet_size = CORSAIR_COMMANDER_CORE_PACKET_SIZE_V1;
        command_res_size = packet_size - 4;
    }

    /*-----------------------------------------------------*\
    | Let the hub look at its RGB ports (as iCUE does on    |
    | start) so that the LED counts that are read next are  |
    | what is really connected, then read them              |
    \*-----------------------------------------------------*/
    ProbePorts();
    GetLedCounts();

    SetFanMode(false);
}

void CorsairCommanderCoreController::ProbePorts()
{
    if(!SetSoftwareMode())
    {
        return;
    }

    for(unsigned char port = 0; port < 7; port++)
    {
        unsigned char command[2]    = {0x14, port};
        unsigned char cmd_data[1]   = {0x01};
        SendCommand(command, cmd_data, 1, NULL);
    }

    std::this_thread::sleep_for(500ms);
}

bool CorsairCommanderCoreController::SetSoftwareMode()
{
    unsigned char command[2]    = {0x01, 0x03};
    unsigned char cmd_data[2]   = {0x00, 0x02};
    CorsairHubLockHold hold(*hub_lock);

    if(hold.Ok() && SendCommand(command, cmd_data, 2, NULL))
    {
        software_mode = true;
        hub_lock->SetPresent(true);
        return(true);
    }
    return(false);
}

void CorsairCommanderCoreController::SetHardwareMode()
{
    unsigned char command[2]    = {0x01, 0x03};
    unsigned char cmd_data[2]   = {0x00, 0x01};
    CorsairHubLockHold hold(*hub_lock);

    if(hold.Ok())
    {
        SendCommand(command, cmd_data, 2, NULL);
        software_mode = false;
        hub_lock->SetPresent(false);
    }
}

std::string CorsairCommanderCoreController::GetFirmwareString()
{
    return "v"+std::to_string(version[0]) + "." + std::to_string(version[1]) + "." + std::to_string(version[2]);
}

std::string CorsairCommanderCoreController::GetLocationString()
{
    return("HID: " + location);
}

std::string CorsairCommanderCoreController::GetNameString()
{
    return(name);
}

int CorsairCommanderCoreController::GetPidInt()
{
    return(this->pid);
}

std::vector<unsigned short int> CorsairCommanderCoreController::GetLedCounts()
{
    /*-----------------------------------------------------*\
    | LED count per port, 0 where nothing is connected.     |
    | Read once and kept, the ports do not change while we  |
    | are running                                           |
    \*-----------------------------------------------------*/
    if(!led_counts_valid)
    {
        unsigned char endpoint[2]   = {0x20, 0x00};
        unsigned char data_type[2]  = {0x0F, 0x00};
        std::vector<unsigned char> d;

        if(ReadData(endpoint, data_type, d) && d.size() > 0)
        {
            led_counts.clear();

            for(unsigned int i = 0; i < d[0] && (1 + i * 4 + 3) < d.size(); i++)
            {
                unsigned int mode   = d[1 + i * 4] | (d[2 + i * 4] << 8);
                unsigned int count  = d[3 + i * 4] | (d[4 + i * 4] << 8);

                /*-----------------------------------------*\
                | Only mode 2 is a connected device         |
                \*-----------------------------------------*/
                led_counts.push_back(mode == 2 ? count : 0);
            }
            led_counts_valid = true;
        }
    }

    return led_counts;
}

void CorsairCommanderCoreController::KeepaliveThread()
{
    while(keepalive_thread_run.load())
    {
        if((controller_ready || released) && !gone)
        {
            KeepSpeeds();
        }

        if(controller_ready && !gone && !released)
        {
            auto now = std::chrono::steady_clock::now();

            if(pending_frame && (now - last_commit_time) > std::chrono::milliseconds(CORSAIR_COMMANDER_CORE_FRAME_INTERVAL_MS))
            {
                /*-----------------------------------------*\
                | A frame was held back by the rate limit   |
                \*-----------------------------------------*/
                SendFrame(false);
            }
            else if((now - last_io_time) > std::chrono::milliseconds(CORSAIR_COMMANDER_CORE_KEEPALIVE_MS))
            {
                SendCommit();
            }
        }
        std::this_thread::sleep_for(50ms);
    }
}

void CorsairCommanderCoreController::SendCommit()
{
    bool have_colors;
    {
        std::lock_guard<std::mutex> lock(state_mutex);
        have_colors = !lastcolors.empty();
    }

    if(have_colors)
    {
        /*-----------------------------------------------------*\
        | Resend the colours.  Software mode is asked for again,|
        | another program may have put the hub back into        |
        | hardware mode in between                              |
        \*-----------------------------------------------------*/
        SendFrame(true);
    }
    else
    {
        /*-----------------------------------------------------*\
        | Keepalive                                             |
        \*-----------------------------------------------------*/
        unsigned char command[2] = {0x02, 0x13};
        SendCommand(command, NULL, 0, NULL);
    }
}

bool CorsairCommanderCoreController::SendCommand(unsigned char command[2], unsigned char data[], unsigned short int data_len, unsigned char res[], bool dev_read, int retries)
{
    /*---------------------------------------------------------*\
    | Private function to send a command                        |
    | data_len must be <= 93 for V2 or <= 1021 for V1           |
    | Returns true when the hub answered this very command      |
    \*---------------------------------------------------------*/
    if(gone)
    {
        return(false);
    }

    unsigned char* buf  = new unsigned char[packet_size];
    unsigned char* rbuf = new unsigned char[packet_size];
    bool           ok   = false;

    memset(buf, 0, packet_size);
    buf[0] = 0x00;
    buf[1] = 0x08;

    memcpy(&buf[2], command, 2);
    if(data != NULL)
    {
        int room = packet_size - 4;
        memcpy(&buf[4], data, data_len < room ? data_len : room);
    }

    /*---------------------------------------------------------*\
    | HID I/O start.  The lock is cooperative and also held by  |
    | other programs; without it the request is not sent        |
    \*---------------------------------------------------------*/
    {
        CorsairHubLockHold hold(*hub_lock);

        if(hold.Ok())
        {
            for(int attempt = 0; attempt < retries && !ok && !gone; attempt++)
            {
                if(attempt > 0)
                {
                    std::this_thread::sleep_for(20ms);
                }

                /*-----------------------------------------*\
                | Throw away what is already queued: late   |
                | answers and answers for others            |
                \*-----------------------------------------*/
                for(int i = 0; dev_read && i < 32; i++)
                {
                    int n = hid_read_timeout(dev, rbuf, packet_size, 0);
                    if(n < 0)
                    {
                        gone = true;
                        break;
                    }
                    if(n == 0)
                    {
                        break;
                    }
                }

                if(gone)
                {
                    break;
                }

                if(hid_write(dev, buf, packet_size) < 0)
                {
                    if(attempt == retries - 1)
                    {
                        gone = true;
                    }
                    continue;
                }

                if(!dev_read)
                {
                    ok = true;
                    break;
                }

                auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(CORSAIR_COMMANDER_CORE_ANSWER_TIMEOUT_MS);

                while(true)
                {
                    auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
                    if(left < 1)
                    {
                        break;
                    }

                    int n = hid_read_timeout(dev, rbuf, packet_size, (int)left);
                    if(n < 0)
                    {
                        gone = true;
                        break;
                    }
                    if(n == 0)
                    {
                        break;
                    }
                    if(n >= 3 && rbuf[0] == 0x00 && rbuf[1] == command[0])
                    {
                        ok = true;
                        break;
                    }
                }
            }
        }
    }

    /*---------------------------------------------------------*\
    | HID I/O end (lock released)                               |
    \*---------------------------------------------------------*/

    if(ok)
    {
        last_io_time = std::chrono::steady_clock::now();

        if(res != NULL && dev_read)
        {
            memcpy(res, &rbuf[3], command_res_size);
        }
    }

    delete[] buf;
    delete[] rbuf;

    return(ok);
}

bool CorsairCommanderCoreController::WriteData(unsigned char endpoint[2], unsigned char data_type[2], unsigned char data[], unsigned short int data_len, unsigned char channel, int retries)
{
    /*---------------------------------------------------------*\
    | Private function to write data to an endpoint             |
    | The whole open, write, close sequence is one transaction  |
    \*---------------------------------------------------------*/
    CorsairHubLockHold hold(*hub_lock);

    if(!hold.Ok())
    {
        return(false);
    }

    bool ok = true;

    /*---------------------------------------------------------*\
    | Close first: an endpoint left open by a program that died |
    | in the middle of a transaction would take our data        |
    \*---------------------------------------------------------*/
    unsigned char close_cmd[2]  = {0x05, 0x01};
    unsigned char ch_data[1]    = {channel};
    SendCommand(close_cmd, ch_data, 1, NULL, true, retries);

    /*---------------------------------------------------------*\
    | Open endpoint                                             |
    \*---------------------------------------------------------*/
    unsigned char command[2] = {0x0D, channel};
    ok = SendCommand(command, endpoint, 2, NULL, true, retries);

    /*---------------------------------------------------------*\
    | Body: length (data and type), 0, 0, type, data            |
    \*---------------------------------------------------------*/
    std::vector<unsigned char> body(6 + data_len);
    unsigned short int real_len = data_len + 2;
    body[0] = real_len & 0xFF;
    body[1] = (real_len >> 8) & 0xFF;
    body[2] = 0x00;
    body[3] = 0x00;
    body[4] = data_type[0];
    body[5] = data_type[1];
    if(data_len > 0)
    {
        memcpy(&body[6], data, data_len);
    }

    /*---------------------------------------------------------*\
    | First packet 0x06, the rest 0x07, both carry packet_size  |
    | minus 4 bytes.  The 0x07 packets are not needed in v1.    |
    \*---------------------------------------------------------*/
    size_t room  = packet_size - 4;
    size_t start = 0;

    while(ok && start < body.size())
    {
        size_t len = body.size() - start;
        if(len > room)
        {
            len = room;
        }

        command[0] = (start == 0) ? 0x06 : 0x07;
        command[1] = channel;
        ok = SendCommand(command, &body[start], (unsigned short int)len, NULL, true, retries);
        start += len;
    }

    /*---------------------------------------------------------*\
    | Close endpoint, also after a failure                      |
    \*---------------------------------------------------------*/
    SendCommand(close_cmd, ch_data, 1, NULL, true, retries);

    return(ok);
}

bool CorsairCommanderCoreController::ReadData(unsigned char endpoint[2], unsigned char data_type[2], std::vector<unsigned char>& data, int parts)
{
    /*---------------------------------------------------------*\
    | Private function to read data from an endpoint            |
    | Longer data comes in up to three parts.                   |
    | Note: The answer is checked for the data type that was    |
    |       asked for, a mismatch means a stale endpoint and    |
    |       the read is repeated.                               |
    \*---------------------------------------------------------*/
    CorsairHubLockHold hold(*hub_lock);

    if(!hold.Ok())
    {
        return(false);
    }

    unsigned char  channel      = CORSAIR_COMMANDER_CORE_DATA_CHANNEL;
    unsigned char  close_cmd[2] = {0x05, 0x01};
    unsigned char  ch_data[1]   = {channel};
    unsigned char* res          = new unsigned char[command_res_size];
    bool           ok           = false;

    for(int attempt = 0; attempt < 4 && !ok && !gone; attempt++)
    {
        SendCommand(close_cmd, ch_data, 1, NULL);

        unsigned char command[2] = {0x0D, channel};
        bool          got        = SendCommand(command, endpoint, 2, NULL);

        if(got)
        {
            unsigned char part[1] = {0x01};
            command[0] = 0x08;
            got = SendCommand(command, part, 1, res);

            if(got && res[0] == data_type[0] && res[1] == data_type[1])
            {
                data.assign(res + 2, res + command_res_size);
                ok = true;

                for(part[0] = 2; ok && part[0] <= parts; part[0]++)
                {
                    ok = SendCommand(command, part, 1, res);
                    data.insert(data.end(), res, res + (ok ? command_res_size : 0));
                }
            }
        }

        SendCommand(close_cmd, ch_data, 1, NULL);

        if(ok)
        {
            break;
        }
        else
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(50 * (attempt + 1)));
        }
    }

    delete[] res;
    return(ok);
}

bool CorsairCommanderCoreController::ReadStoredSpeeds()
{
    /*---------------------------------------------------------*\
    | Mode, fixed speed and curve of every port                 |
    \*---------------------------------------------------------*/
    unsigned char modes[2]          = {0x60, 0x6D};
    unsigned char modes_type[2]     = {0x03, 0x00};
    unsigned char fixed[2]          = {0x61, 0x6D};
    unsigned char fixed_type[2]     = {0x04, 0x00};
    unsigned char curves[2]         = {0x62, 0x6D};
    unsigned char curves_type[2]    = {0x05, 0x00};

    return(ReadData(modes, modes_type, speed_modes)
        && ReadData(fixed, fixed_type, speed_fixed)
        && ReadData(curves, curves_type, speed_curves, packet_size < 256 ? 3 : 1));
}

bool CorsairCommanderCoreController::FollowStoredSpeeds()
{
    /*---------------------------------------------------------*\
    | The whole round is one transaction, so that nobody        |
    | changes the stored speeds between two reads               |
    \*---------------------------------------------------------*/
    CorsairHubLockHold hold(*hub_lock);

    if(!hold.Ok())
    {
        return(false);
    }

    if(speed_ports.empty())
    {
        unsigned char ports[2]      = {0x1A, 0x00};
        unsigned char ports_type[2] = {0x09, 0x00};

        if(!ReadData(ports, ports_type, speed_ports))
        {
            speed_ports.clear();
            return(false);
        }
    }

    if(speeds_round % 2 == 0 && !ReadStoredSpeeds())
    {
        return(false);
    }

    unsigned char               temps[2]        = {0x21, 0x00};
    unsigned char               temps_type[2]   = {0x10, 0x00};
    std::vector<unsigned char>  temp;

    if(!ReadData(temps, temps_type, temp))
    {
        return(false);
    }

    speeds_round++;

    unsigned int                count           = speed_modes[0];
    size_t                      at              = 1;
    std::vector<unsigned char>  speeds(1, 0);

    if(count == 0 || count > 7 || speed_fixed[0] != count || speed_curves[0] != count || speed_ports[0] != count)
    {
        return(false);
    }

    for(unsigned int port = 0; port < count; port++)
    {
        /*-----------------------------------------------------*\
        | Curve: sensor, number of points, then temperature in  |
        | tenths and percent, two bytes each                    |
        \*-----------------------------------------------------*/
        if(at + 2 > speed_curves.size())
        {
            return(false);
        }

        unsigned int            sensor          = speed_curves[at];
        unsigned int            points          = speed_curves[at + 1];
        const unsigned char*    point           = &speed_curves[at] + 2;

        at += 2 + 4 * points;

        if(at > speed_curves.size())
        {
            return(false);
        }

        if(speed_ports[1 + port] != CORSAIR_COMMANDER_CORE_SPEED_CONNECTED)
        {
            continue;
        }

        /*-----------------------------------------------------*\
        | Full speed for whatever is not understood             |
        \*-----------------------------------------------------*/
        int percent = 100;

        if(speed_modes[1 + port] == CORSAIR_COMMANDER_CORE_SPEED_FIXED)
        {
            percent = speed_fixed[1 + port * 2];
        }
        else if(speed_modes[1 + port] == CORSAIR_COMMANDER_CORE_SPEED_CURVE
             && points > 0 && sensor < temp[0] && temp[1 + sensor * 3] == 0x00)
        {
            int now     = temp[2 + sensor * 3] | (temp[3 + sensor * 3] << 8);
            int t0      = point[0] | (point[1] << 8);
            int p0      = point[2];

            percent     = p0;

            for(unsigned int i = 1; i < points && now > t0; i++)
            {
                int t1  = point[i * 4] | (point[i * 4 + 1] << 8);
                int p1  = point[i * 4 + 2];

                percent = (now >= t1 || t1 <= t0) ? p1 : p0 + (p1 - p0) * (now - t0) / (t1 - t0);
                t0      = t1;
                p0      = p1;
            }
        }

        speeds[0]++;
        speeds.push_back(port);
        speeds.push_back(0x00);
        speeds.push_back((unsigned char)std::min(percent, 100));
        speeds.push_back(0x00);
    }

    auto now = std::chrono::steady_clock::now();

    if(speeds[0] == 0 || (speeds == speed_last && (now - speeds_sent) < std::chrono::milliseconds(CORSAIR_COMMANDER_CORE_SPEED_REPEAT_MS)))
    {
        return(true);
    }

    unsigned char endpoint[2]   = {0x18, 0x00};
    unsigned char data_type[2]  = {0x07, 0x00};

    if(!WriteData(endpoint, data_type, speeds.data(), (unsigned short int)speeds.size()))
    {
        return(false);
    }

    speed_last  = speeds;
    speeds_sent = now;
    return(true);
}

void CorsairCommanderCoreController::KeepSpeeds()
{
    if(std::chrono::steady_clock::now() < speeds_due)
    {
        return;
    }

    /*---------------------------------------------------------*\
    | Reading needs software mode                               |
    \*---------------------------------------------------------*/
    bool ok = (!released || SetSoftwareMode()) && FollowStoredSpeeds();

    if(ok)
    {
        speeds_failed   = 0;
        released        = false;
    }
    else
    {
        speeds_round    = 0;
        speed_last.clear();

        if(released || ++speeds_failed >= CORSAIR_COMMANDER_CORE_SPEED_FAILURES)
        {
            released    = true;
            SetHardwareMode();
        }
    }

    speeds_due = std::chrono::steady_clock::now() + std::chrono::milliseconds(released ? CORSAIR_COMMANDER_CORE_SPEED_RETRY_MS : CORSAIR_COMMANDER_CORE_SPEED_INTERVAL_MS);
}

bool CorsairCommanderCoreController::SendFrame(bool wake)
{
    std::vector<RGBColor>   colors;
    std::vector<zone>       zones;

    {
        std::lock_guard<std::mutex> lock(state_mutex);
        colors          = lastcolors;
        zones           = lastzones;
        pending_frame   = false;
    }

    int packet_offset   = 0;
    int led_idx         = 0;
    int packet_len      = CORSAIR_COMMANDER_CORE_RGB_DATA_LENGTH;

    if(pid == CORSAIR_COMMANDER_CORE_XT_PID)
    {
        packet_len      = CORSAIR_COMMANDER_CORE_XT_RGB_DATA_LENGTH;
    }

    std::vector<unsigned char> usb_buf(packet_len, 0);

    for(unsigned int zone_idx = 0; zone_idx < zones.size(); zone_idx++)
    {
        /*-------------------------------------------------*\
        | Add led colors                                    |
        \*-------------------------------------------------*/
        for(unsigned int i = led_idx; i < led_idx + zones[zone_idx].leds_count; i++)
        {
            if(i < colors.size() && packet_offset + 3 <= packet_len)
            {
                usb_buf[packet_offset]   = RGBGetRValue(colors[i]);
                usb_buf[packet_offset+1] = RGBGetGValue(colors[i]);
                usb_buf[packet_offset+2] = RGBGetBValue(colors[i]);
            }
            packet_offset += 3;
        }

        led_idx = led_idx + zones[zone_idx].leds_count;

        if(zone_idx != 0)
        {
            packet_offset += 3 * (34 - zones[zone_idx].leds_count);
        }
    }

    if(packet_offset > packet_len)
    {
        packet_offset = packet_len;
    }

    if(packet_offset == 0)
    {
        return(false);
    }

    /*-----------------------------------------------------*\
    | Sending a direct mode color packet resets the timeout |
    \*-----------------------------------------------------*/
    last_commit_time = std::chrono::steady_clock::now();

    CorsairHubLockHold hold(*hub_lock);

    if(!hold.Ok())
    {
        pending_frame = true;
        return(false);
    }

    if(wake)
    {
        SetSoftwareMode();
    }

    unsigned char endpoint[2]  = {0x22, 0x00};
    unsigned char data_type[2] = {0x12, 0x00};

    /*-----------------------------------------------------*\
    | One try only for a frame, the next one replaces it    |
    \*-----------------------------------------------------*/
    return(WriteData(endpoint, data_type, usb_buf.data(), packet_offset, CORSAIR_COMMANDER_CORE_COLOR_CHANNEL, 1));
}

void CorsairCommanderCoreController::SetDirectColor
    (
        std::vector<RGBColor> colors,
        std::vector<zone> zones
    )
{
    if(controller_ready != 1 || gone || released)
    {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(state_mutex);
        lastcolors  = colors;
        lastzones   = zones;
    }

    if((std::chrono::steady_clock::now() - last_commit_time) > std::chrono::milliseconds(CORSAIR_COMMANDER_CORE_FRAME_INTERVAL_MS))
    {
        SendFrame(false);
    }
    else
    {
        /*-------------------------------------------------*\
        | Too soon after the last frame; the keepalive      |
        | thread sends the newest colours when it is time   |
        \*-------------------------------------------------*/
        pending_frame = true;
    }
}

void CorsairCommanderCoreController::SetFanMode(bool external_rgb_port)
{
    controller_ready    = 0;
    CorsairHubLockHold hold(*hub_lock);

    /*-----------------------------------------------------*\
    | Force controller to 6 QL fan mode to expose maximum   |
    | number of LEDs per rgb port (34 LEDs per port)        |
    \*-----------------------------------------------------*/
    unsigned int index          = 3;
    unsigned int max_index      = 15;
    unsigned char endpoint[2]   = {0x1E, 0x00};
    unsigned char data_type[2]  = {0x0D, 0x00};

    unsigned char buf[15];

    /*-----------------------------------------------------*\
    | Zero out buffer                                       |
    \*-----------------------------------------------------*/
    memset(buf, 0x00, 15);

    buf[0]              = 0x07;
    if(pid == CORSAIR_COMMANDER_CORE_XT_PID)
    {
        /*-------------------------------------------------*\
        | Commander Core XT external RGB port               |
        \*-------------------------------------------------*/
        if(external_rgb_port)
        {
            /*---------------------------------------------*\
            | Enable external port                          |
            \*---------------------------------------------*/
            buf[1]      = 0x01;
            buf[2]      = 0x01;
        }
        else
        {
            /*---------------------------------------------*\
            | Shift packet start position and maximum index |
            \*---------------------------------------------*/
            buf[1]      = 0x00;
            buf[2]      = 0x00;
            index       = 2;
            max_index   = 14;
        }
    }
    else
    {
        /*-------------------------------------------------*\
        | Commander Core, Set AIO mode                      |
        \*-------------------------------------------------*/
        buf[1]          = 0x01;
        buf[2]          = 0x08;
    }

    /*-----------------------------------------------------*\
    | SET fan modes                                         |
    \*-----------------------------------------------------*/
    for(unsigned int i = index; i < max_index; i = i + 2)
    {
        buf[i]          = 0x01;
        buf[i + 1]      = 0x06;
    }

    bool ok = WriteData(endpoint, data_type, buf, 15);

    /*-----------------------------------------------------*\
    | Wake up device, needs to be done after setting fan    |
    | mode to reinitialize device if fan mode has changed   |
    \*-----------------------------------------------------*/
    if(ok)
    {
        ok = SetSoftwareMode();
    }

    controller_ready    = ok ? 1 : 0;
}

void CorsairCommanderCoreController::SetLedAmount(int led_amount)
{
    controller_ready    = 0;
    CorsairHubLockHold hold(*hub_lock);

    unsigned char buf[15];

    /*-----------------------------------------------------*\
    | Zero out buffer                                       |
    \*-----------------------------------------------------*/
    memset(buf, 0x00, 15);

    unsigned char endpoint[2]  = {0x1D, 0x00};
    unsigned char data_type[2] = {0x0C, 0x00};

    buf[0]  = 0x07;
    buf[1]  = led_amount;

    controller_ready    = WriteData(endpoint, data_type, buf, 15) ? 1 : 0;
}
