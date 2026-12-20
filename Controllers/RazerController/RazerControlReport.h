/*---------------------------------------------------------*\
| RazerControlReport.h                                      |
|                                                           |
|   Finds the interface of a Razer device that takes the    |
|   90-byte control report: its HID report descriptor       |
|   declares a feature report of 90 bytes without a report  |
|   ID                                                      |
|                                                           |
|   This file is part of the OpenRGB project                |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#pragma once

#include <cstddef>

inline bool RazerHasControlReport(const unsigned char* descriptor, std::size_t size)
{
    unsigned int report_id      = 0;
    unsigned int report_size    = 0;
    unsigned int report_count   = 0;
    std::size_t  pos            = 0;

    while(pos < size)
    {
        unsigned char key       = descriptor[pos];
        std::size_t   data_size = key & 0x03;
        unsigned int  type      = (key >> 2) & 0x03;
        unsigned int  tag       = key >> 4;

        if(key == 0xFE)
        {
            /*-------------------------------------------------*\
            | Long item: data size in the next byte             |
            \*-------------------------------------------------*/
            if(pos + 1 >= size)
            {
                return false;
            }

            pos += 3 + descriptor[pos + 1];
            continue;
        }

        if(data_size == 3)
        {
            data_size = 4;
        }

        if(pos + 1 + data_size > size)
        {
            return false;
        }

        unsigned int value = 0;

        for(std::size_t i = 0; i < data_size; i++)
        {
            value |= (unsigned int)descriptor[pos + 1 + i] << (8 * i);
        }

        if(type == 1)
        {
            /*-------------------------------------------------*\
            | Global items                                      |
            \*-------------------------------------------------*/
            if(tag == 7)        report_size     = value;
            else if(tag == 8)   report_id       = value;
            else if(tag == 9)   report_count    = value;
        }
        else if(type == 0 && tag == 0x0B)
        {
            /*-------------------------------------------------*\
            | Feature                                           |
            \*-------------------------------------------------*/
            if(report_id == 0 && report_size * report_count == 90 * 8)
            {
                return true;
            }
        }

        pos += 1 + data_size;
    }

    return false;
}
