/* DESCRIPTION: E93 Real-Time Clock Driver Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "rtc.h"

#include "../cpu/ports.h"

// The CMOS index and data ports. Bit 7 of the index turns off the NMI,
// which E93 leaves on.
#define CMOS_INDEX      0x70
#define CMOS_DATA       0x71

// The registers of the clock (MC146818 and compatible ones)
#define RTC_SECONDS     0x00
#define RTC_MINUTES     0x02
#define RTC_HOURS       0x04
#define RTC_DAY         0x07
#define RTC_MONTH       0x08
#define RTC_YEAR        0x09
#define RTC_STATUS_A    0x0A
#define RTC_STATUS_B    0x0B
#define RTC_STATUS_D    0x0D

#define STATUS_A_UPDATE 0x80   // An update of the registers is in progress
#define STATUS_B_24HOUR 0x02   // The hours are 0-23, not 1-12 with bit 7 for PM
#define STATUS_B_BINARY 0x04   // The values are binary, not BCD

// Tries at most this many times to read two equal sets of registers
#define RTC_TRIES       8
#define RTC_UPDATE_WAIT 100000

static uint8_t read_register(uint8_t reg)
{
    uint32_t eflags = 0;

    asm volatile("pushfl; popl %0; cli" : "=r"(eflags) : : "memory");

    port_byte_out(CMOS_INDEX, reg);
    uint8_t value = port_byte_in(CMOS_DATA);

    // The BIOS leaves the index at status register D
    port_byte_out(CMOS_INDEX, RTC_STATUS_D);

    if (eflags & 0x200)
    {
        asm volatile("sti" : : : "memory");
    }

    return value;
}

// Reads the six registers once an update is not in progress
static void read_registers(uint8_t values[6])
{
    static const uint8_t registers[6] = { RTC_SECONDS, RTC_MINUTES, RTC_HOURS, RTC_DAY, RTC_MONTH, RTC_YEAR };

    for (uint32_t i = 0; i < RTC_UPDATE_WAIT && (read_register(RTC_STATUS_A) & STATUS_A_UPDATE); i++)
    {
    }

    for (uint8_t i = 0; i < 6; i++)
    {
        values[i] = read_register(registers[i]);
    }
}

static uint8_t from_bcd(uint8_t value)
{
    return (uint8_t) ((value >> 4) * 10 + (value & 0x0F));
}

uint8_t rtc_read(struct rtc_time * time)
{
    uint8_t values[6];
    uint8_t again[6];
    uint8_t same = 0;

    // The registers may change between two reads; read until two agree
    read_registers(values);

    for (uint8_t try = 0; try < RTC_TRIES && !same; try++)
    {
        read_registers(again);
        same = 1;

        for (uint8_t i = 0; i < 6; i++)
        {
            if (again[i] != values[i])
            {
                same = 0;
            }
            values[i] = again[i];
        }
    }

    uint8_t status_b = read_register(RTC_STATUS_B);
    uint8_t pm = values[2] & 0x80;

    values[2] &= 0x7F;

    if (!(status_b & STATUS_B_BINARY))
    {
        for (uint8_t i = 0; i < 6; i++)
        {
            values[i] = from_bcd(values[i]);
        }
    }

    uint8_t hour = values[2];

    if (!(status_b & STATUS_B_24HOUR))
    {
        // 12 AM is 0, 12 PM is 12
        hour = (uint8_t) (hour % 12 + (pm ? 12 : 0));
    }

    time->second = values[0];
    time->minute = values[1];
    time->hour = hour;
    time->day = values[3];
    time->month = values[4];
    time->year = (uint16_t) ((values[5] >= 80) ? 1900 + values[5] : 2000 + values[5]);

    return same && time->second < 60 && time->minute < 60 && time->hour < 24 && time->day >= 1 &&
           time->day <= 31 && time->month >= 1 && time->month <= 12 && values[5] < 100;
}
