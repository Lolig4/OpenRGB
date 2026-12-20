/*---------------------------------------------------------*\
| CorsairLightingNodeController.cpp                         |
|                                                           |
|   Driver for Corsair Lighting Node devices                |
|                                                           |
|   Adam Honse (calcprogrammer1@gmail.com)      12 Jan 2020 |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include "CorsairLightingNodeController.h"
#include "StringUtils.h"

using namespace std::chrono_literals;

CorsairLightingNodeController::CorsairLightingNodeController(hid_device* dev_handle, const char* path, std::string dev_name, int pid)
{
    dev                 = dev_handle;
    location            = path;
    name                = dev_name;
    hub_lock            = new CorsairHubLock(path);
    gone                = false;
    software_active     = false;
    last_commit_time    = std::chrono::steady_clock::now();

    /*-----------------------------------------------------*\
    | The Lighting Node CORE and the LS100 have one channel,|
    | everything else two                                   |
    \*-----------------------------------------------------*/
    channels            = (pid == 0x0C1A || pid == 0x0C1E) ? 1 : CORSAIR_LIGHTING_NODE_NUM_CHANNELS;

    for(unsigned int ch = 0; ch < CORSAIR_LIGHTING_NODE_NUM_CHANNELS; ch++)
    {
        channel_leds[ch]        = 0;
        channel_software[ch]    = false;
    }

    SendFirmwareRequest();

    /*-----------------------------------------------------*\
    | The Corsair Lighting Node Pro requires a packet within|
    | 20 seconds of sending the lighting change in order    |
    | to not revert back into rainbow mode.  Start a thread |
    | to continuously send a keepalive packet every 5s      |
    \*-----------------------------------------------------*/
    keepalive_thread_run = 1;
    keepalive_thread = new std::thread(&CorsairLightingNodeController::KeepaliveThread, this);
}

CorsairLightingNodeController::~CorsairLightingNodeController()
{
    keepalive_thread_run = 0;
    keepalive_thread->join();
    delete keepalive_thread;

    /*-----------------------------------------------------*\
    | Channels that were driven directly go back to a       |
    | hardware effect, otherwise the hub shows its default  |
    | after 20 s.  Channels without LEDs were never touched |
    | and keep the effect stored in the hub.                |
    \*-----------------------------------------------------*/
    if(!gone)
    {
        SetHardwareEffects();
    }

    hid_close(dev);
    delete hub_lock;
}

unsigned int CorsairLightingNodeController::GetChannelCount()
{
    return(channels);
}

void CorsairLightingNodeController::SetHardwareEffects()
{
    CorsairHubLockHold hold(*hub_lock);

    if(!hold.Ok())
    {
        return;
    }

    /*-----------------------------------------------------*\
    | Rainbow wave at medium speed, white as first colour   |
    \*-----------------------------------------------------*/
    const unsigned char colors[9] = {0xFF, 0xFF, 0xFF, 0, 0, 0, 0, 0, 0};
    bool                any       = false;

    for(unsigned int ch = 0; ch < channels; ch++)
    {
        if(channel_software[ch] && channel_leds[ch] > 0)
        {
            SendChannelEffect(ch, channel_leds[ch], CORSAIR_LIGHTING_NODE_MODE_RAINBOW_WAVE, CORSAIR_LIGHTING_NODE_SPEED_MEDIUM, 0, false, colors);
            channel_software[ch] = false;
            any                  = true;
        }
    }

    if(any)
    {
        SendCommit();
    }
    software_active = false;
}

void CorsairLightingNodeController::KeepaliveThread()
{
    while(keepalive_thread_run.load())
    {
        /*-------------------------------------------------*\
        | Only needed while channels are in software mode   |
        \*-------------------------------------------------*/
        if(software_active && !gone && (std::chrono::steady_clock::now() - last_commit_time) > std::chrono::seconds(5))
        {
            CorsairHubLockHold hold(*hub_lock);

            if(hold.Ok())
            {
                SendCommit();
            }
        }
        std::this_thread::sleep_for(100ms);
    }
}

std::string CorsairLightingNodeController::GetFirmwareString()
{
    return(firmware_version);
}

std::string CorsairLightingNodeController::GetLocationString()
{
    return("HID: " + location);
}

std::string CorsairLightingNodeController::GetNameString()
{
    return(name);
}

std::string CorsairLightingNodeController::GetSerialString()
{
    wchar_t serial_string[128];
    int ret = hid_get_serial_number_string(dev, serial_string, 128);

    if(ret != 0)
    {
        return("");
    }

    return(StringUtils::wstring_to_string(serial_string));
}

void CorsairLightingNodeController::SetBrightness(unsigned char brightness)
{
    CorsairHubLockHold hold(*hub_lock);

    if(!hold.Ok())
    {
        return;
    }

    /*-----------------------------------------------------*\
    | Channels without LEDs are not ours, leave them alone  |
    \*-----------------------------------------------------*/
    for(unsigned int channel = 0; channel < channels; channel++)
    {
        if(channel_leds[channel] > 0)
        {
            SendBrightness(channel, brightness);
        }
    }
}

void CorsairLightingNodeController::SetChannelEffect(unsigned char channel,
                                                unsigned char num_leds,
                                                unsigned char mode,
                                                unsigned char speed,
                                                unsigned char direction,
                                                bool          random,
                                                unsigned char red1,
                                                unsigned char grn1,
                                                unsigned char blu1,
                                                unsigned char red2,
                                                unsigned char grn2,
                                                unsigned char blu2,
                                                unsigned char red3,
                                                unsigned char grn3,
                                                unsigned char blu3
                                               )
{
    if(channel >= channels || num_leds == 0)
    {
        /*-------------------------------------------------*\
        | No LEDs: the channel keeps the effect stored in   |
        | the hub, it is not reset                          |
        \*-------------------------------------------------*/
        return;
    }

    unsigned char colors[9] = {red1, grn1, blu1, red2, grn2, blu2, red3, grn3, blu3};

    CorsairHubLockHold hold(*hub_lock);

    if(!hold.Ok())
    {
        return;
    }

    SendChannelEffect(channel, num_leds, mode, speed, direction, random, colors);
    channel_leds[channel]       = num_leds;
    channel_software[channel]   = false;

    /*-----------------------------------------------------*\
    | Send Commit packet                                    |
    \*-----------------------------------------------------*/
    SendCommit();
}

bool CorsairLightingNodeController::SendChannelEffect(unsigned char channel, unsigned char num_leds, unsigned char mode, unsigned char speed, unsigned char direction, bool random, const unsigned char* colors)
{
    SendReset(channel);
    SendBegin(channel);
    SendPortState(channel, CORSAIR_LIGHTING_NODE_PORT_STATE_HARDWARE);

    SendEffectConfig
    (
        channel,
        0,
        num_leds,
        mode,
        speed,
        direction,
        random,
        colors[0], colors[1], colors[2],
        colors[3], colors[4], colors[5],
        colors[6], colors[7], colors[8],
        0,
        0,
        0
    );

    return(!gone);
}

void CorsairLightingNodeController::SetChannelLEDs(unsigned char channel, RGBColor * colors, unsigned int num_colors, bool commit)
{
    unsigned char   red_color_data[50];
    unsigned char   grn_color_data[50];
    unsigned char   blu_color_data[50];
    unsigned int    pkt_offset          = 0;
    unsigned int    pkt_size            = 0;
    unsigned int    colors_remaining    = num_colors;

    if(channel >= channels)
    {
        return;
    }

    if(colors_remaining > CORSAIR_LIGHTING_NODE_MAX_LEDS)
    {
        colors_remaining = CORSAIR_LIGHTING_NODE_MAX_LEDS;
    }

    CorsairHubLockHold hold(*hub_lock);

    if(!hold.Ok())
    {
        return;
    }

    if(colors_remaining == 0)
    {
        /*-------------------------------------------------*\
        | No LEDs: never touch the channel, only give it    |
        | back to the hub if we had taken it over           |
        \*-------------------------------------------------*/
        channel_leds[channel] = 0;

        if(channel_software[channel])
        {
            SendPortState(channel, CORSAIR_LIGHTING_NODE_PORT_STATE_HARDWARE);
            channel_software[channel] = false;
            SendCommit();
        }
        return;
    }

    channel_leds[channel]       = colors_remaining;
    channel_software[channel]   = true;
    software_active             = true;

    /*-----------------------------------------------------*\
    | Send Port State packet                                |
    \*-----------------------------------------------------*/
    SendPortState(channel, CORSAIR_LIGHTING_NODE_PORT_STATE_SOFTWARE);

    /*-----------------------------------------------------*\
    | Loop through colors and send 50 at a time             |
    \*-----------------------------------------------------*/
    while(colors_remaining > 0)
    {
        if(colors_remaining < 50)
        {
            pkt_size = colors_remaining;
        }
        else
        {
            pkt_size = 50;
        }

        for(int color_idx = 0; color_idx < pkt_size; color_idx++)
        {
            red_color_data[color_idx] = RGBGetRValue(colors[pkt_offset + color_idx]);
            grn_color_data[color_idx] = RGBGetGValue(colors[pkt_offset + color_idx]);
            blu_color_data[color_idx] = RGBGetBValue(colors[pkt_offset + color_idx]);
        }

        SendDirect(channel, pkt_offset, pkt_size, CORSAIR_LIGHTING_NODE_DIRECT_CHANNEL_RED,   red_color_data);
        SendDirect(channel, pkt_offset, pkt_size, CORSAIR_LIGHTING_NODE_DIRECT_CHANNEL_GREEN, grn_color_data);
        SendDirect(channel, pkt_offset, pkt_size, CORSAIR_LIGHTING_NODE_DIRECT_CHANNEL_BLUE,  blu_color_data);

        colors_remaining -= pkt_size;
        pkt_offset       += pkt_size;
    }

    /*-----------------------------------------------------*\
    | Send Commit packet                                    |
    \*-----------------------------------------------------*/
    if(commit)
    {
        SendCommit();
    }
}

void CorsairLightingNodeController::Commit()
{
    CorsairHubLockHold hold(*hub_lock);

    if(hold.Ok() && software_active)
    {
        SendCommit();
    }
}

/*-------------------------------------------------------------------------------------------------*\
| Private packet sending functions.                                                                 |
\*-------------------------------------------------------------------------------------------------*/

void CorsairLightingNodeController::SendFirmwareRequest()
{
    int             actual;
    unsigned char   usb_buf[CORSAIR_LIGHTING_NODE_WRITE_PACKET_SIZE];

    /*-----------------------------------------------------*\
    | Zero out buffer                                       |
    \*-----------------------------------------------------*/
    memset(usb_buf, 0x00, sizeof(usb_buf));

    /*-----------------------------------------------------*\
    | Set up Firmware Version Request packet                |
    \*-----------------------------------------------------*/
    usb_buf[0x00]   = 0x00;
    usb_buf[0x01]   = CORSAIR_LIGHTING_NODE_PACKET_ID_FIRMWARE;

    /*-----------------------------------------------------*\
    | Send packet, the hub may still be waking up           |
    \*-----------------------------------------------------*/
    actual = 0;
    for(int attempt = 0; attempt < 3 && actual < 4 && !gone; attempt++)
    {
        memset(usb_buf, 0x00, sizeof(usb_buf));
        usb_buf[0x01]   = CORSAIR_LIGHTING_NODE_PACKET_ID_FIRMWARE;
        actual = WriteAndRead(usb_buf);
    }

    if(actual >= 4)
    {
        firmware_version = std::to_string(usb_buf[0x01]) + "." + std::to_string(usb_buf[0x02]) + "." + std::to_string(usb_buf[0x03]);
    }
}

void CorsairLightingNodeController::SendDirect
    (
    unsigned char   channel,
    unsigned char   start,
    unsigned char   count,
    unsigned char   color_channel,
    unsigned char*  color_data
    )
{
    unsigned char   usb_buf[CORSAIR_LIGHTING_NODE_WRITE_PACKET_SIZE];

    /*-----------------------------------------------------*\
    | Zero out buffer                                       |
    \*-----------------------------------------------------*/
    memset(usb_buf, 0x00, sizeof(usb_buf));

    /*-----------------------------------------------------*\
    | Set up Direct packet                                  |
    \*-----------------------------------------------------*/
    usb_buf[0x00]   = 0x00;
    usb_buf[0x01]   = CORSAIR_LIGHTING_NODE_PACKET_ID_DIRECT;
    usb_buf[0x02]   = channel;
    usb_buf[0x03]   = start;
    usb_buf[0x04]   = count;
    usb_buf[0x05]   = color_channel;

    /*-----------------------------------------------------*\
    | Copy in color data bytes                              |
    \*-----------------------------------------------------*/
    memcpy(&usb_buf[0x06], color_data, count);

    /*-----------------------------------------------------*\
    | Send packet                                           |
    \*-----------------------------------------------------*/
    WriteAndRead(usb_buf);
}

void CorsairLightingNodeController::SendCommit()
{
    unsigned char   usb_buf[CORSAIR_LIGHTING_NODE_WRITE_PACKET_SIZE];

    /*-----------------------------------------------------*\
    | Zero out buffer                                       |
    \*-----------------------------------------------------*/
    memset(usb_buf, 0x00, sizeof(usb_buf));

    /*-----------------------------------------------------*\
    | Update last commit time                               |
    \*-----------------------------------------------------*/
    last_commit_time = std::chrono::steady_clock::now();

    /*-----------------------------------------------------*\
    | Set up Commit packet                                  |
    \*-----------------------------------------------------*/
    usb_buf[0x00]   = 0x00;
    usb_buf[0x01]   = CORSAIR_LIGHTING_NODE_PACKET_ID_COMMIT;
    usb_buf[0x02]   = 0xFF;

    /*-----------------------------------------------------*\
    | Send packet                                           |
    \*-----------------------------------------------------*/
    WriteAndRead(usb_buf);
}

void CorsairLightingNodeController::SendBegin
    (
    unsigned char   channel
    )
{
    unsigned char   usb_buf[CORSAIR_LIGHTING_NODE_WRITE_PACKET_SIZE];

    /*-----------------------------------------------------*\
    | Zero out buffer                                       |
    \*-----------------------------------------------------*/
    memset(usb_buf, 0x00, sizeof(usb_buf));

    /*-----------------------------------------------------*\
    | Set up Begin packet                                   |
    \*-----------------------------------------------------*/
    usb_buf[0x00]   = 0x00;
    usb_buf[0x01]   = CORSAIR_LIGHTING_NODE_PACKET_ID_BEGIN;
    usb_buf[0x02]   = channel;

    /*-----------------------------------------------------*\
    | Send packet                                           |
    \*-----------------------------------------------------*/
    WriteAndRead(usb_buf);
}

void CorsairLightingNodeController::SendEffectConfig
    (
    unsigned char   channel,
    unsigned char   count,
    unsigned char   led_type,
    unsigned char   mode,
    unsigned char   speed,
    unsigned char   direction,
    unsigned char   change_style,
    unsigned char   color_0_red,
    unsigned char   color_0_green,
    unsigned char   color_0_blue,
    unsigned char   color_1_red,
    unsigned char   color_1_green,
    unsigned char   color_1_blue,
    unsigned char   color_2_red,
    unsigned char   color_2_green,
    unsigned char   color_2_blue,
    unsigned short  temperature_0,
    unsigned short  temperature_1,
    unsigned short  temperature_2
    )
{
    unsigned char   usb_buf[CORSAIR_LIGHTING_NODE_WRITE_PACKET_SIZE];

    /*-----------------------------------------------------*\
    | Zero out buffer                                       |
    \*-----------------------------------------------------*/
    memset(usb_buf, 0x00, sizeof(usb_buf));

    /*-----------------------------------------------------*\
    | Set up Effect Config packet                           |
    \*-----------------------------------------------------*/
    usb_buf[0x00]   = 0x00;
    usb_buf[0x01]   = CORSAIR_LIGHTING_NODE_PACKET_ID_EFFECT_CONFIG;
    usb_buf[0x02]   = channel;
    usb_buf[0x03]   = count;
    usb_buf[0x04]   = led_type;

    /*-----------------------------------------------------*\
    | Set up mode parameters                                |
    \*-----------------------------------------------------*/
    usb_buf[0x05]   = mode;
    usb_buf[0x06]   = speed;
    usb_buf[0x07]   = direction;
    usb_buf[0x08]   = change_style;
    usb_buf[0x09]   = 0xFF;

    /*-----------------------------------------------------*\
    | Set up mode colors                                    |
    \*-----------------------------------------------------*/
    usb_buf[0x0A]   = color_0_red;
    usb_buf[0x0B]   = color_0_green;
    usb_buf[0x0C]   = color_0_blue;
    usb_buf[0x0D]   = color_1_red;
    usb_buf[0x0E]   = color_1_green;
    usb_buf[0x0F]   = color_1_blue;
    usb_buf[0x10]   = color_2_red;
    usb_buf[0x11]   = color_2_green;
    usb_buf[0x12]   = color_2_blue;

    /*-----------------------------------------------------*\
    | Set up temperatures                                   |
    \*-----------------------------------------------------*/
    usb_buf[0x13]   = (temperature_0 >> 8);
    usb_buf[0x14]   = (temperature_0 & 0xFF);
    usb_buf[0x15]   = (temperature_1 >> 8);
    usb_buf[0x16]   = (temperature_1 & 0xFF);
    usb_buf[0x17]   = (temperature_2 >> 8);
    usb_buf[0x18]   = (temperature_2 & 0xFF);

    /*-----------------------------------------------------*\
    | Send packet                                           |
    \*-----------------------------------------------------*/
    WriteAndRead(usb_buf);
}

void CorsairLightingNodeController::SendTemperature()
{

}

void CorsairLightingNodeController::SendReset
    (
    unsigned char   channel
    )
{
    unsigned char   usb_buf[CORSAIR_LIGHTING_NODE_WRITE_PACKET_SIZE];

    /*-----------------------------------------------------*\
    | Zero out buffer                                       |
    \*-----------------------------------------------------*/
    memset(usb_buf, 0x00, sizeof(usb_buf));

    /*-----------------------------------------------------*\
    | Set up Reset packet                                   |
    \*-----------------------------------------------------*/
    usb_buf[0x00]   = 0x00;
    usb_buf[0x01]   = CORSAIR_LIGHTING_NODE_PACKET_ID_RESET;
    usb_buf[0x02]   = channel;

    /*-----------------------------------------------------*\
    | Send packet                                           |
    \*-----------------------------------------------------*/
    WriteAndRead(usb_buf);
}

void CorsairLightingNodeController::SendPortState
    (
    unsigned char   channel,
    unsigned char   state
    )
{
    unsigned char   usb_buf[CORSAIR_LIGHTING_NODE_WRITE_PACKET_SIZE];

    /*-----------------------------------------------------*\
    | Zero out buffer                                       |
    \*-----------------------------------------------------*/
    memset(usb_buf, 0x00, sizeof(usb_buf));

    /*-----------------------------------------------------*\
    | Set up Port State packet                              |
    \*-----------------------------------------------------*/
    usb_buf[0x00]   = 0x00;
    usb_buf[0x01]   = CORSAIR_LIGHTING_NODE_PACKET_ID_PORT_STATE;
    usb_buf[0x02]   = channel;
    usb_buf[0x03]   = state;

    /*-----------------------------------------------------*\
    | Send packet                                           |
    \*-----------------------------------------------------*/
    WriteAndRead(usb_buf);
}

void CorsairLightingNodeController::SendBrightness
    (
    unsigned char   channel,
    unsigned char   brightness
    )
{
    unsigned char   usb_buf[CORSAIR_LIGHTING_NODE_WRITE_PACKET_SIZE];

    /*-----------------------------------------------------*\
    | Brightness goes from 0-100                            |
    \*-----------------------------------------------------*/
    if(brightness > 100)
    {
        brightness = 100;
    }

    /*-----------------------------------------------------*\
    | Zero out buffer                                       |
    \*-----------------------------------------------------*/
    memset(usb_buf, 0x00, sizeof(usb_buf));

    /*-----------------------------------------------------*\
    | Set up Port State packet                              |
    \*-----------------------------------------------------*/
    usb_buf[0x00]   = 0x00;
    usb_buf[0x01]   = CORSAIR_LIGHTING_NODE_PACKET_ID_BRIGHTNESS;
    usb_buf[0x02]   = channel;
    usb_buf[0x03]   = brightness;

    /*-----------------------------------------------------*\
    | Send packet                                           |
    \*-----------------------------------------------------*/
    WriteAndRead(usb_buf);
}

void CorsairLightingNodeController::SendLEDCount()
{

}

void CorsairLightingNodeController::SendProtocol()
{

}

int CorsairLightingNodeController::WriteAndRead
    (
    unsigned char *buf
    )
{
    int hid_read_ret;

    /*---------------------------------------------------------*\
    | HID I/O start                                             |
    |                                                           |
    | The read is always bounded.  The guard is a system-wide   |
    | mutex shared by every Corsair device, so a reply that     |
    | never arrives would otherwise block all of them forever.  |
    \*---------------------------------------------------------*/
    {
        CorsairHubLockHold hold(*hub_lock);

        if(!hold.Ok() || gone)
        {
            return -1;
        }

        /*-----------------------------------------------------*\
        | Drop answers that arrived late                        |
        \*-----------------------------------------------------*/
        unsigned char stale[CORSAIR_LIGHTING_NODE_READ_PACKET_SIZE];

        for(int i = 0; i < 32; i++)
        {
            int n = hid_read_timeout(dev, stale, sizeof(stale), 0);
            if(n <= 0)
            {
                break;
            }
        }

        if(hid_write(dev, buf, CORSAIR_LIGHTING_NODE_WRITE_PACKET_SIZE) < 0)
        {
            gone = true;
            return -1;
        }

        hid_read_ret = hid_read_timeout(dev, buf, CORSAIR_LIGHTING_NODE_READ_PACKET_SIZE, CORSAIR_LIGHTING_NODE_READ_TIMEOUT);

        if(hid_read_ret < 0)
        {
            gone = true;
        }
    }
    /*---------------------------------------------------------*\
    | HID I/O end (lock released)                               |
    \*---------------------------------------------------------*/

    return hid_read_ret;
}
