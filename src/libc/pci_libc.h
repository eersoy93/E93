/* DESCRIPTION: E93 C Library PCI Functions Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2024-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef PCI_LIBC_H
#define PCI_LIBC_H

#include <stdint.h>

// The PCIDEVS command: lists the PCI devices, and with /V their
// configuration: the class, the command and status registers, the
// interrupt, the bridge windows, the BARs with their sizes and the
// capabilities
void list_pci_devices(char * arguments);

#endif
