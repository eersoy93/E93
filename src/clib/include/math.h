/* DESCRIPTION: E93 Standard C Library Mathematics Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef CLIB_MATH_H
#define CLIB_MATH_H

// The functions use the FPU (a 387 or later, or a 486DX): a program that
// uses floating point needs one

#define HUGE_VAL  (__builtin_huge_val())
#define HUGE_VALF (__builtin_huge_valf())
#define HUGE_VALL (__builtin_huge_vall())
#define INFINITY  (__builtin_inff())
#define NAN       (__builtin_nanf(""))

#define M_E      2.71828182845904523536
#define M_LOG2E  1.44269504088896340736
#define M_LOG10E 0.43429448190325182765
#define M_LN2    0.69314718055994530942
#define M_LN10   2.30258509299404568402
#define M_PI     3.14159265358979323846
#define M_PI_2   1.57079632679489661923
#define M_PI_4   0.78539816339744830962
#define M_SQRT2  1.41421356237309504880

#define isnan(x)    __builtin_isnan(x)
#define isinf(x)    __builtin_isinf_sign(x)
#define isfinite(x) __builtin_isfinite(x)
#define signbit(x)  __builtin_signbit(x)

double fabs(double x);
double floor(double x);
double ceil(double x);
double trunc(double x);
double round(double x);
double fmod(double x, double y);
double modf(double x, double * integer);
double frexp(double x, int * exponent);
double ldexp(double x, int exponent);

double sqrt(double x);
double hypot(double x, double y);
double exp(double x);
double log(double x);
double log10(double x);
double log2(double x);
double pow(double x, double y);

double sin(double x);
double cos(double x);
double tan(double x);
double asin(double x);
double acos(double x);
double atan(double x);
double atan2(double y, double x);
double sinh(double x);
double cosh(double x);
double tanh(double x);

#endif
