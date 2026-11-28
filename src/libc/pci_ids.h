/* DESCRIPTION: E93 C Library PCI ID Database Functions Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef PCI_IDS_H
#define PCI_IDS_H

#include <stdint.h>

// The PCI ID database (from https://pci-ids.ucw.cz/) on the boot CD
#define PCI_IDS_PATH       "/BOOT/PCI.IDS"

// Size of the name buffers, with the terminating NUL
#define PCI_IDS_NAME_SIZE  128

struct pci_ids_entry
{
    uint16_t vendor_id;
    uint16_t device_id;
    char vendor_name[PCI_IDS_NAME_SIZE];  // Empty if the vendor is not listed
    char device_name[PCI_IDS_NAME_SIZE];  // Empty if the device is not listed
};

// Looks up the names of all entries with one pass over the database.
// Returns an ISO9660_* result code; ISO9660_OK if the file could be read.
uint8_t pci_ids_lookup(struct pci_ids_entry * entries, uint32_t count);

#endif
