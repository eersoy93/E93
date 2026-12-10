/* DESCRIPTION: E93 Standard C Library 64-Bit Division Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include <stdint.h>

// GCC calls these functions for the divisions of 64-bit integers, which
// the i386 does not have (they are in libgcc, which E93 does not link)

uint64_t __udivmoddi4(uint64_t numerator, uint64_t denominator, uint64_t * remainder);
uint64_t __udivdi3(uint64_t numerator, uint64_t denominator);
uint64_t __umoddi3(uint64_t numerator, uint64_t denominator);
int64_t __divdi3(int64_t numerator, int64_t denominator);
int64_t __moddi3(int64_t numerator, int64_t denominator);
int64_t __divmoddi4(int64_t numerator, int64_t denominator, int64_t * remainder);

// Long division a bit at a time, or the CPU's division when both fit in
// 32 bits; a denominator of 0 divides by 0 as the CPU does (an exception)
uint64_t __udivmoddi4(uint64_t numerator, uint64_t denominator, uint64_t * remainder)
{
    uint64_t quotient = 0;
    uint64_t rest = 0;

    if ((numerator >> 32) == 0 && (denominator >> 32) == 0)
    {
        volatile uint32_t divisor = (uint32_t) denominator;

        quotient = (uint32_t) numerator / divisor;
        rest = (uint32_t) numerator % divisor;
    }
    else
    {
        for (int bit = 63; bit >= 0; bit--)
        {
            // The bit that leaves rest at the top makes it larger than the
            // denominator; the subtraction wraps around to the right value
            uint64_t carry = rest >> 63;
            rest = (rest << 1) | ((numerator >> bit) & 1);

            if (carry != 0 || rest >= denominator)
            {
                rest -= denominator;
                quotient |= (uint64_t) 1 << bit;
            }
        }
    }

    if (remainder != 0)
    {
        *remainder = rest;
    }

    return quotient;
}

uint64_t __udivdi3(uint64_t numerator, uint64_t denominator)
{
    return __udivmoddi4(numerator, denominator, 0);
}

uint64_t __umoddi3(uint64_t numerator, uint64_t denominator)
{
    uint64_t remainder;

    __udivmoddi4(numerator, denominator, &remainder);
    return remainder;
}

static uint64_t magnitude(int64_t value)
{
    return (value < 0) ? 0 - (uint64_t) value : (uint64_t) value;
}

// The quotient is rounded toward 0, and the remainder has the sign of the
// numerator
int64_t __divdi3(int64_t numerator, int64_t denominator)
{
    uint64_t quotient = __udivmoddi4(magnitude(numerator), magnitude(denominator), 0);

    return ((numerator < 0) != (denominator < 0)) ? (int64_t) (0 - quotient) : (int64_t) quotient;
}

int64_t __moddi3(int64_t numerator, int64_t denominator)
{
    uint64_t remainder;

    __udivmoddi4(magnitude(numerator), magnitude(denominator), &remainder);
    return (numerator < 0) ? (int64_t) (0 - remainder) : (int64_t) remainder;
}

int64_t __divmoddi4(int64_t numerator, int64_t denominator, int64_t * remainder)
{
    int64_t quotient = __divdi3(numerator, denominator);

    *remainder = numerator - quotient * denominator;
    return quotient;
}
