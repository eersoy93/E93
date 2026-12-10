/* DESCRIPTION: E93 Standard C Library Date and Time Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef CLIB_TIME_H
#define CLIB_TIME_H

#include <stddef.h>

// time() reads the real-time clock (E93_SYS_TIME), which has the time that
// the BIOS keeps, usually local time: E93 knows no time zones, so
// localtime() and gmtime() are the same. clock() counts the timer ticks
// since the program started (E93_SYS_CLOCK), not only its own time.

typedef long long time_t;
typedef long clock_t;

#define CLOCKS_PER_SEC 50L

struct tm
{
    int tm_sec;
    int tm_min;
    int tm_hour;
    int tm_mday;
    int tm_mon;      // 0-11
    int tm_year;     // Since 1900
    int tm_wday;     // 0-6, from Sunday
    int tm_yday;     // 0-365
    int tm_isdst;
};

clock_t clock(void);
time_t time(time_t * now);
double difftime(time_t end, time_t start);
time_t mktime(struct tm * date);
struct tm * gmtime(const time_t * value);
struct tm * localtime(const time_t * value);
char * asctime(const struct tm * date);
char * ctime(const time_t * value);
size_t strftime(char * text, size_t size, const char * format, const struct tm * date);

#endif
