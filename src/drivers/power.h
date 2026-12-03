/* DESCRIPTION: E93 Power Driver Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef POWER_H
#define POWER_H

#include "../libc/boolean.h"

// Turning the computer off and restarting it. The decoding of the ACPI
// tables is in acpi_decode.c.

// Turns the computer off through ACPI: the S5 (soft off) sleep state of
// the DSDT is written to the PM1 control registers. Returns only if the
// computer has no ACPI tables or did not turn off.
void power_off_acpi(void);

// Turns the computer off through the APM BIOS (INT 15h, in real mode).
// Returns only if there is no APM BIOS or it did not turn off.
void power_off_apm(void);

// Restarts the computer: through the ACPI reset register if the FADT has
// one, then the keyboard controller's reset line, and at last a triple
// fault, which every CPU answers with a reset
void power_reboot(void) __attribute__((noreturn));

#endif
