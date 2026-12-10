/* DESCRIPTION: E93 Standard C Library Date and Time Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include <stdint.h>
#include <time.h>

#include "clib.h"

// A time_t counts the seconds from 1970-01-01 00:00:00 of the clock's
// time (Gregorian calendar, no leap seconds)

#define SECONDS_PER_DAY 86400LL

static const char * const day_names[7] =
{
    "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"
};

static const char * const month_names[12] =
{
    "January", "February", "March", "April", "May", "June",
    "July", "August", "September", "October", "November", "December"
};

// The days of the year before each month, in a common year
static const int days_before_month[12] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };

// a / b rounded down, also for negative a (b > 0)
static long long floor_divide(long long a, long long b)
{
    long long quotient = a / b;

    return (a % b < 0) ? quotient - 1 : quotient;
}

static int is_leap_year(long long year)
{
    return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
}

// The leap years from year 1 to the year (0 or before: negative counts)
static long long leap_years_to(long long year)
{
    return floor_divide(year, 4) - floor_divide(year, 100) + floor_divide(year, 400);
}

// The days from 1970-01-01 to the first day of the year
static long long days_before_year(long long year)
{
    return 365 * (year - 1970) + leap_years_to(year - 1) - leap_years_to(1969);
}

static void fill_date(long long value, struct tm * date)
{
    long long days = floor_divide(value, SECONDS_PER_DAY);
    long long seconds = value - days * SECONDS_PER_DAY;
    long long year = 1970 + floor_divide(days, 365);

    // The guess of the year is at most a few years after the right one
    while (days_before_year(year) > days)
    {
        year--;
    }

    while (days_before_year(year + 1) <= days)
    {
        year++;
    }

    int day_of_year = (int) (days - days_before_year(year));
    int leap = is_leap_year(year);
    int month = 11;

    while (month > 0 && days_before_month[month] + ((leap && month >= 2) ? 1 : 0) > day_of_year)
    {
        month--;
    }

    date->tm_year = (int) (year - 1900);
    date->tm_mon = month;
    date->tm_mday = day_of_year - days_before_month[month] - ((leap && month >= 2) ? 1 : 0) + 1;
    date->tm_yday = day_of_year;
    date->tm_hour = (int) (seconds / 3600);
    date->tm_min = (int) (seconds / 60 % 60);
    date->tm_sec = (int) (seconds % 60);

    // 1970-01-01 was a Thursday
    date->tm_wday = (int) (days - floor_divide(days + 4, 7) * 7 + 4);
    date->tm_isdst = 0;
}

// The fields may be outside their ranges; they are carried over
time_t mktime(struct tm * date)
{
    long long year = 1900LL + date->tm_year + floor_divide(date->tm_mon, 12);
    int month = (int) (date->tm_mon - floor_divide(date->tm_mon, 12) * 12);
    long long days = days_before_year(year) + days_before_month[month] +
                     ((is_leap_year(year) && month >= 2) ? 1 : 0) + date->tm_mday - 1;
    time_t value = days * SECONDS_PER_DAY + date->tm_hour * 3600LL + date->tm_min * 60LL + date->tm_sec;

    fill_date(value, date);
    return value;
}

time_t time(time_t * now)
{
    struct e93_time clock_time;
    time_t value = (time_t) -1;

    if (e93_time(&clock_time) == 0)
    {
        struct tm date =
        {
            .tm_sec = clock_time.second, .tm_min = clock_time.minute, .tm_hour = clock_time.hour,
            .tm_mday = clock_time.day, .tm_mon = clock_time.month - 1, .tm_year = clock_time.year - 1900,
        };

        value = mktime(&date);
    }

    if (now != NULL)
    {
        *now = value;
    }

    return value;
}

clock_t clock(void)
{
    return (clock_t) e93_clock();
}

double difftime(time_t end, time_t start)
{
    return (double) (end - start);
}

struct tm * gmtime(const time_t * value)
{
    static struct tm date;

    fill_date(*value, &date);
    return &date;
}

// E93 knows no time zones
struct tm * localtime(const time_t * value)
{
    return gmtime(value);
}

char * asctime(const struct tm * date)
{
    static char text[32];

    strftime(text, sizeof(text), "%a %b %e %H:%M:%S %Y\n", date);
    return text;
}

char * ctime(const time_t * value)
{
    return asctime(localtime(value));
}

// The text of strftime(), which stops at its size
struct time_text
{
    char * text;
    size_t size;
    size_t length;
    int full;
};

static void add_text(struct time_text * out, const char * text, size_t count)
{
    for (size_t i = 0; i < count && text[i] != '\0'; i++)
    {
        if (out->length + 1 >= out->size)
        {
            out->full = 1;
            return;
        }

        out->text[out->length++] = text[i];
    }
}

// A number of at least width digits, with the pad character before it
static void add_number(struct time_text * out, long long value, int width, char pad)
{
    char digits[24];
    int length = 0;
    int negative = (value < 0);
    unsigned long long magnitude = negative ? 0 - (unsigned long long) value : (unsigned long long) value;

    do
    {
        digits[sizeof(digits) - 1 - length++] = (char) ('0' + magnitude % 10);
        magnitude /= 10;
    }
    while (magnitude != 0);

    while (length < width)
    {
        digits[sizeof(digits) - 1 - length++] = pad;
    }

    if (negative)
    {
        add_text(out, "-", 1);
    }

    add_text(out, digits + sizeof(digits) - length, (size_t) length);
}

static const char * name_of(const char * const * names, int index, int count)
{
    return (index >= 0 && index < count) ? names[index] : "?";
}

static void add_format(struct time_text * out, const char * format, const struct tm * date);

static void add_conversion(struct time_text * out, char conversion, const struct tm * date)
{
    int hour12 = (date->tm_hour % 12 == 0) ? 12 : date->tm_hour % 12;

    switch (conversion)
    {
        case 'a':
            add_text(out, name_of(day_names, date->tm_wday, 7), 3);
            break;

        case 'A':
            add_text(out, name_of(day_names, date->tm_wday, 7), 16);
            break;

        case 'b':
        case 'h':
            add_text(out, name_of(month_names, date->tm_mon, 12), 3);
            break;

        case 'B':
            add_text(out, name_of(month_names, date->tm_mon, 12), 16);
            break;

        case 'c':
            add_format(out, "%a %b %e %H:%M:%S %Y", date);
            break;

        case 'C':
            add_number(out, floor_divide(1900LL + date->tm_year, 100), 2, '0');
            break;

        case 'd':
            add_number(out, date->tm_mday, 2, '0');
            break;

        case 'D':
        case 'x':
            add_format(out, "%m/%d/%y", date);
            break;

        case 'e':
            add_number(out, date->tm_mday, 2, ' ');
            break;

        case 'F':
            add_format(out, "%Y-%m-%d", date);
            break;

        case 'H':
            add_number(out, date->tm_hour, 2, '0');
            break;

        case 'I':
            add_number(out, hour12, 2, '0');
            break;

        case 'j':
            add_number(out, date->tm_yday + 1, 3, '0');
            break;

        case 'm':
            add_number(out, date->tm_mon + 1, 2, '0');
            break;

        case 'M':
            add_number(out, date->tm_min, 2, '0');
            break;

        case 'n':
            add_text(out, "\n", 1);
            break;

        case 'p':
            add_text(out, (date->tm_hour < 12) ? "AM" : "PM", 2);
            break;

        case 'r':
            add_format(out, "%I:%M:%S %p", date);
            break;

        case 'R':
            add_format(out, "%H:%M", date);
            break;

        case 'S':
            add_number(out, date->tm_sec, 2, '0');
            break;

        case 't':
            add_text(out, "\t", 1);
            break;

        case 'T':
        case 'X':
            add_format(out, "%H:%M:%S", date);
            break;

        case 'u':
            add_number(out, (date->tm_wday == 0) ? 7 : date->tm_wday, 1, '0');
            break;

        case 'w':
            add_number(out, date->tm_wday, 1, '0');
            break;

        // The weeks from the first Sunday or Monday of the year
        case 'U':
            add_number(out, (date->tm_yday + 7 - date->tm_wday) / 7, 2, '0');
            break;

        case 'W':
            add_number(out, (date->tm_yday + 7 - (date->tm_wday + 6) % 7) / 7, 2, '0');
            break;

        case 'y':
            add_number(out, (1900LL + date->tm_year) % 100, 2, '0');
            break;

        case 'Y':
            add_number(out, 1900LL + date->tm_year, 1, '0');
            break;

        // No time zone
        case 'Z':
        case 'z':
            break;

        case '%':
            add_text(out, "%", 1);
            break;

        default:
            add_text(out, "%", 1);
            add_text(out, &conversion, 1);
            break;
    }
}

static void add_format(struct time_text * out, const char * format, const struct tm * date)
{
    for (; *format != '\0' && !out->full; format++)
    {
        if (*format != '%' || format[1] == '\0')
        {
            add_text(out, format, 1);
            continue;
        }

        format++;

        // The E and O modifiers of other locales are left out
        if ((*format == 'E' || *format == 'O') && format[1] != '\0')
        {
            format++;
        }

        add_conversion(out, *format, date);
    }
}

size_t strftime(char * text, size_t size, const char * format, const struct tm * date)
{
    struct time_text out = { text, size, 0, 0 };

    if (size == 0)
    {
        return 0;
    }

    add_format(&out, format, date);
    text[out.length] = '\0';
    return out.full ? 0 : out.length;
}
