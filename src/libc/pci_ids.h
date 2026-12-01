/* DESCRIPTION: E93 C Library PCI ID Database Functions Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef PCI_IDS_H
#define PCI_IDS_H

#include <stdint.h>

// The PCI ID database (from https://pci-ids.ucw.cz/) on the boot CD, or
// on a hard disk volume (C:, D:, ...) without it on the CD
#define PCI_IDS_PATH       "/ETC/PCI.IDS"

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

// More names of a PCI function, for PCIDEVS /V
struct pci_ids_details
{
    // Set by the caller
    uint16_t subsystem_vendor_id;
    uint16_t subsystem_id;
    uint8_t class_id;
    uint8_t subclass_id;
    uint8_t prog_if;

    // Set by pci_ids_lookup_details(); empty if not listed
    char subsystem_vendor_name[PCI_IDS_NAME_SIZE];
    char subsystem_name[PCI_IDS_NAME_SIZE];   // Listed under the device of the entry
    char class_name[PCI_IDS_NAME_SIZE];
    char subclass_name[PCI_IDS_NAME_SIZE];
    char prog_if_name[PCI_IDS_NAME_SIZE];
};

// Looks up the names of the entries like pci_ids_lookup(), and those of
// details[i] for entries[i]: the subsystem vendor, the subsystem (under the
// vendor and device of the entry), and the class, subclass and programming
// interface from the list of device classes. That list is at the end of
// the file, so the whole file is read.
uint8_t pci_ids_lookup_details(struct pci_ids_entry * entries, struct pci_ids_details * details, uint32_t count);

#endif
