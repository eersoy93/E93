/* DESCRIPTION: E93 Standard C Library Floating-Point Digits Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "clib.h"

// The decimal digits of a floating-point number, for printf(): the number
// is brought to 1 <= x < 10 with the powers 10 ^ (2 ^ i) (a long double
// is at most about 10 ^ 4932), and the digits are then taken one at a
// time. The 64-bit significand of the long double gives the 17 digits of
// a double.

const long double clib_powers_of_ten[CLIB_POWER_COUNT] =
{
    1e1L, 1e2L, 1e4L, 1e8L, 1e16L, 1e32L, 1e64L, 1e128L, 1e256L, 1e512L, 1e1024L, 1e2048L, 1e4096L
};

#define powers_of_ten clib_powers_of_ten
#define POWER_COUNT CLIB_POWER_COUNT

// x (positive) as 1 <= x < 10 (rounding may leave it just below 1 or at
// 10, which the rounding of the digits takes care of) and the power of 10
static long double normalize(long double x, int * exponent)
{
    int power = 0;

    if (x >= 10.0L)
    {
        for (int i = POWER_COUNT - 1; i >= 0; i--)
        {
            if (x >= powers_of_ten[i])
            {
                x /= powers_of_ten[i];
                power += 1 << i;
            }
        }
    }
    else if (x < 1.0L)
    {
        for (int i = POWER_COUNT - 1; i >= 0; i--)
        {
            if (x * powers_of_ten[i] < 10.0L)
            {
                x *= powers_of_ten[i];
                power -= 1 << i;
            }
        }
    }

    *exponent = power;
    return x;
}

int clib_float_exponent(long double x)
{
    int exponent;

    normalize(x, &exponent);
    return exponent;
}

int clib_float_digits(long double x, int count, char * digits, int * exponent)
{
    int power;
    long double rest = normalize(x, &power);

    if (count <= 0)
    {
        // 0.5 rounds to the even 0
        *exponent = power + ((rest > 5.0L) ? 1 : 0);

        if (rest > 5.0L)
        {
            digits[0] = '1';
            return 1;
        }

        return 0;
    }

    int exact = (count < CLIB_FLOAT_DIGITS) ? count : CLIB_FLOAT_DIGITS;

    for (int i = 0; i < exact; i++)
    {
        int digit = (int) rest;

        if (digit < 0)
        {
            digit = 0;
        }
        else if (digit > 9)
        {
            digit = 9;
        }

        digits[i] = (char) ('0' + digit);
        rest = (rest - digit) * 10.0L;
    }

    // Rounded at the last digit asked for, a half to the even digit (the
    // half is exact only for a number that has no more digits after it);
    // 99...9 becomes 100...0
    int round_up = (rest > 5.0L) || (rest == 5.0L && exact > 0 && ((digits[exact - 1] - '0') & 1));

    if (count <= CLIB_FLOAT_DIGITS && round_up)
    {
        int i = exact - 1;

        while (i >= 0 && digits[i] == '9')
        {
            digits[i--] = '0';
        }

        if (i >= 0)
        {
            digits[i]++;
        }
        else
        {
            digits[0] = '1';
            power++;
        }
    }

    for (int i = exact; i < count; i++)
    {
        digits[i] = '0';
    }

    *exponent = power;
    return count;
}
