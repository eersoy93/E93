/* DESCRIPTION: E93 Standard C Library Mathematics Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include <errno.h>
#include <math.h>

// The functions are computed with the instructions of the FPU (387 and
// later) in its 80-bit registers: FSQRT, FSIN, FCOS, FPTAN, FPATAN, FYL2X
// (y * log2(x)), F2XM1 (2 ^ x - 1 for |x| <= 1), FSCALE, FPREM, FXTRACT
// and FRNDINT with the rounding of the control word. A domain error gives
// a NaN and EDOM, a result too large an infinity and ERANGE.

#define LN_2    0.693147180559945309417232121458176568L
#define LOG10_2 0.301029995663981195213738894724493027L
#define LOG2_E  1.44269504088896340735992468100189214L
#define TWO_PI  6.28318530717958647692528676655900577L

// The rounding control of the FPU's control word (bits 10 and 11)
#define ROUND_NEAREST 0x0000
#define ROUND_DOWN    0x0400
#define ROUND_UP      0x0800
#define ROUND_ZERO    0x0C00

static long double round_with(long double x, unsigned short rounding)
{
    unsigned short saved;
    unsigned short control;

    asm volatile("fnstcw %0" : "=m" (saved));
    control = (unsigned short) ((saved & ~ROUND_ZERO) | rounding);
    asm volatile("fldcw %0" : : "m" (control));
    asm volatile("frndint" : "=t" (x) : "0" (x));
    asm volatile("fldcw %0" : : "m" (saved));
    return x;
}

static double domain_error(void)
{
    errno = EDOM;
    return __builtin_nan("");
}

// The result as a double, with ERANGE if it is too large for one
static double range_checked(long double result)
{
    double value = (double) result;

    if (__builtin_isinf(value))
    {
        errno = ERANGE;
    }

    return value;
}

double fabs(double x)
{
    asm("fabs" : "=t" (x) : "0" (x));
    return x;
}

double floor(double x)
{
    return (double) round_with(x, ROUND_DOWN);
}

double ceil(double x)
{
    return (double) round_with(x, ROUND_UP);
}

double trunc(double x)
{
    return (double) round_with(x, ROUND_ZERO);
}

// Halves away from 0
double round(double x)
{
    long double whole = round_with(x, ROUND_ZERO);
    long double rest = (long double) x - whole;

    if (rest >= 0.5L)
    {
        whole += 1.0L;
    }
    else if (rest <= -0.5L)
    {
        whole -= 1.0L;
    }

    return (double) whole;
}

// FPREM reduces a part of the exponents at a time, until C2 is clear
static long double remainder_of(long double x, long double y)
{
    long double result;

    asm("1: fprem\n\t"
        "fnstsw %%ax\n\t"
        "testb $4, %%ah\n\t"
        "jnz 1b"
        : "=t" (result) : "0" (x), "u" (y) : "ax", "cc");

    return result;
}

double fmod(double x, double y)
{
    if (y == 0.0 || __builtin_isinf(x))
    {
        return domain_error();
    }

    return (double) remainder_of(x, y);
}

double modf(double x, double * integer)
{
    if (__builtin_isinf(x))
    {
        *integer = x;
        return (x < 0) ? -0.0 : 0.0;
    }

    *integer = trunc(x);
    return x - *integer;
}

double frexp(double x, int * exponent)
{
    if (x == 0.0 || __builtin_isnan(x) || __builtin_isinf(x))
    {
        *exponent = 0;
        return x;
    }

    long double significand;
    long double power;

    // FXTRACT: the significand (1 <= |s| < 2) and the exponent
    asm("fxtract" : "=t" (significand), "=u" (power) : "0" ((long double) x));
    *exponent = (int) power + 1;
    return (double) (significand / 2.0L);
}

static long double scale(long double x, long double power)
{
    asm("fscale" : "=t" (x) : "0" (x), "u" (power));
    return x;
}

double ldexp(double x, int exponent)
{
    if (exponent > 100000)
    {
        exponent = 100000;
    }
    else if (exponent < -100000)
    {
        exponent = -100000;
    }

    return range_checked(scale(x, exponent));
}

double sqrt(double x)
{
    if (x < 0.0)
    {
        return domain_error();
    }

    asm("fsqrt" : "=t" (x) : "0" (x));
    return x;
}

double hypot(double x, double y)
{
    if (__builtin_isinf(x) || __builtin_isinf(y))
    {
        return __builtin_huge_val();
    }

    long double sum = (long double) x * x + (long double) y * y;

    asm("fsqrt" : "=t" (sum) : "0" (sum));
    return range_checked(sum);
}

// y * log2(x), for x > 0
static long double y_log2_x(long double x, long double y)
{
    long double result;

    asm("fyl2x" : "=t" (result) : "0" (x), "u" (y) : "st(1)");
    return result;
}

// 2 ^ x: 2 ^ (the fraction) with F2XM1, scaled by 2 ^ (the integer)
static long double power_of_two(long double x)
{
    if (__builtin_isinf(x))
    {
        return (x < 0) ? 0.0L : x;
    }

    long double whole = round_with(x, ROUND_NEAREST);
    long double fraction = x - whole;
    long double result;

    asm("f2xm1" : "=t" (result) : "0" (fraction));

    if (whole > 100000.0L)
    {
        whole = 100000.0L;
    }
    else if (whole < -100000.0L)
    {
        whole = -100000.0L;
    }

    return scale(result + 1.0L, whole);
}

// The logarithms: log_b(x) = log_b(2) * log2(x)
static double logarithm(double x, long double of_two)
{
    if (__builtin_isnan(x))
    {
        return x;
    }

    if (x < 0.0)
    {
        return domain_error();
    }

    if (x == 0.0)
    {
        errno = ERANGE;
        return -__builtin_huge_val();
    }

    return (double) y_log2_x(x, of_two);
}

double log(double x)
{
    return logarithm(x, LN_2);
}

double log10(double x)
{
    return logarithm(x, LOG10_2);
}

double log2(double x)
{
    return logarithm(x, 1.0L);
}

double exp(double x)
{
    if (__builtin_isnan(x))
    {
        return x;
    }

    return range_checked(power_of_two((long double) x * LOG2_E));
}

double pow(double x, double y)
{
    if (y == 0.0 || x == 1.0)
    {
        return 1.0;
    }

    if (__builtin_isnan(x) || __builtin_isnan(y))
    {
        return __builtin_nan("");
    }

    long double whole = round_with(y, ROUND_ZERO);
    int is_integer = (whole == (long double) y);

    // An integer power by squaring, which is exact where it can be
    if (is_integer && whole <= 2147483647.0L && whole >= -2147483647.0L)
    {
        long count = (long) whole;
        unsigned long left = (unsigned long) ((count < 0) ? -count : count);
        long double base = x;
        long double result = 1.0L;

        if (x == 0.0 && count < 0)
        {
            errno = ERANGE;
            return ((left & 1) && __builtin_signbit(x)) ? -__builtin_huge_val() : __builtin_huge_val();
        }

        while (left != 0)
        {
            if (left & 1)
            {
                result *= base;
            }

            base *= base;
            left >>= 1;
        }

        return range_checked((count < 0) ? 1.0L / result : result);
    }

    if (x == 0.0)
    {
        if (y < 0.0)
        {
            errno = ERANGE;
            return __builtin_huge_val();
        }

        return 0.0;
    }

    long double magnitude = (x < 0.0) ? -(long double) x : x;

    // A negative number has a real power only for an integer, negative for
    // an odd one
    if (x < 0.0 && !is_integer)
    {
        return domain_error();
    }

    int negative = (x < 0.0 && round_with(whole / 2.0L, ROUND_ZERO) * 2.0L != whole);

    if (__builtin_isinf(y))
    {
        if (magnitude == 1.0L)
        {
            return 1.0;
        }

        return ((magnitude > 1.0L) == (y > 0.0)) ? __builtin_huge_val() : 0.0;
    }

    long double result = power_of_two(y_log2_x(magnitude, y));

    return range_checked(negative ? -result : result);
}

// FSIN, FCOS and FPTAN take |x| < 2 ^ 63: larger ones are brought down
static long double reduce_angle(double x)
{
    long double angle = x;

    if (angle > 4e18L || angle < -4e18L)
    {
        angle = remainder_of(angle, TWO_PI);
    }

    return angle;
}

double sin(double x)
{
    if (__builtin_isinf(x))
    {
        return domain_error();
    }

    long double angle = reduce_angle(x);

    asm("fsin" : "=t" (angle) : "0" (angle));
    return (double) angle;
}

double cos(double x)
{
    if (__builtin_isinf(x))
    {
        return domain_error();
    }

    long double angle = reduce_angle(x);

    asm("fcos" : "=t" (angle) : "0" (angle));
    return (double) angle;
}

// FPTAN pushes 1.0 after the tangent, which is popped again
double tan(double x)
{
    if (__builtin_isinf(x))
    {
        return domain_error();
    }

    long double angle = reduce_angle(x);

    asm("fptan\n\t"
        "fstp %%st(0)"
        : "=t" (angle) : "0" (angle));
    return (double) angle;
}

// FPATAN: the angle of the point (x, y), from -pi to pi
double atan2(double y, double x)
{
    long double result;

    asm("fpatan" : "=t" (result) : "0" ((long double) x), "u" ((long double) y) : "st(1)");
    return (double) result;
}

double atan(double x)
{
    return atan2(x, 1.0);
}

double asin(double x)
{
    if (x > 1.0 || x < -1.0)
    {
        return domain_error();
    }

    return atan2(x, sqrt((1.0 - x) * (1.0 + x)));
}

double acos(double x)
{
    if (x > 1.0 || x < -1.0)
    {
        return domain_error();
    }

    return atan2(sqrt((1.0 - x) * (1.0 + x)), x);
}

double sinh(double x)
{
    long double e = power_of_two((long double) x * LOG2_E);

    return range_checked((e - 1.0L / e) / 2.0L);
}

double cosh(double x)
{
    long double e = power_of_two((long double) x * LOG2_E);

    return range_checked((e + 1.0L / e) / 2.0L);
}

double tanh(double x)
{
    if (x > 22.0)
    {
        return 1.0;
    }

    if (x < -22.0)
    {
        return -1.0;
    }

    long double e = power_of_two(2.0L * x * LOG2_E);

    return (double) ((e - 1.0L) / (e + 1.0L));
}
