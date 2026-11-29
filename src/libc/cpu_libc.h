/* DESCRIPTION: E93 C Library CPU Functions Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef CPU_LIBC_H
#define CPU_LIBC_H

// The SHOWCPU command: shows the brand, the model, the speed and the FPU of
// the CPU, and with /V also the CPUID details, the feature flags, the
// caches and CR0. It shows what cpu_init() (cpu/cpu.h) found at startup.
void show_cpu(char * arguments);

#endif
