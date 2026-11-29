/* DESCRIPTION: E93 Real-Time Clock Driver Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef RTC_H
#define RTC_H

#include <stdint.h>

struct rtc_time
{
    uint16_t year;     // 1980-2079: two-digit years from 80 are 19xx, the others 20xx
    uint8_t month;
    uint8_t day;
    uint8_t hour;      // 0-23
    uint8_t minute;
    uint8_t second;
};

// Reads the date and time of the CMOS real-time clock (the time that the
// BIOS keeps, usually local time). Returns 0 if the clock does not give a
// valid date; then *time is not to be used.
uint8_t rtc_read(struct rtc_time * time);

#endif
