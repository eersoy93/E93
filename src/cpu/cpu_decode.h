/* DESCRIPTION: E93 CPU Identification Decoding Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef CPU_DECODE_H
#define CPU_DECODE_H

#include <stdint.h>

// The pure part of the CPU detection: it turns the values that CPUID and
// the timing measurement give into names and numbers. It does not touch
// the hardware, so the host unit tests can give it made-up values.

// The input frequency of the PIT (8253/8254) in Hz
#define CPU_PIT_FREQUENCY 1193182

// The registers that CPUID returns, in this order
struct cpuid_registers
{
    uint32_t eax;
    uint32_t ebx;
    uint32_t ecx;
    uint32_t edx;
};

// The CPU vendors that the vendor string of CPUID leaf 0 names
#define CPU_VENDOR_UNKNOWN    0
#define CPU_VENDOR_INTEL      1
#define CPU_VENDOR_AMD        2
#define CPU_VENDOR_CYRIX      3
#define CPU_VENDOR_CENTAUR    4
#define CPU_VENDOR_TRANSMETA  5
#define CPU_VENDOR_NEXGEN     6
#define CPU_VENDOR_UMC        7
#define CPU_VENDOR_SIS        8
#define CPU_VENDOR_NSC        9
#define CPU_VENDOR_RISE       10
#define CPU_VENDOR_TI         11
#define CPU_VENDOR_VORTEX86   12
#define CPU_VENDOR_RDC        13
#define CPU_VENDOR_HYGON      14
#define CPU_VENDOR_ZHAOXIN    15

// The family, model and stepping of the CPUID leaf 1 EAX value. family and
// model include the extended fields, as the vendors tell to show them.
struct cpu_signature
{
    uint32_t family;
    uint32_t model;
    uint32_t stepping;
    uint32_t type;      // 0: OEM, 1: OverDrive, 2: second CPU of a dual system
};

void cpu_decode_signature(uint32_t eax, struct cpu_signature * signature);

// Makes a NUL-terminated string from the 12 bytes of a vendor string:
// EBX, EDX and ECX of leaf 0, or EBX, ECX and EDX of leaf 0x40000000
// (order them before the call). Bytes that are not printable become '?'.
void cpu_vendor_string(uint32_t first, uint32_t second, uint32_t third, char string[13]);

// Returns the CPU_VENDOR_ value of a vendor string from leaf 0
uint8_t cpu_vendor_from_string(char * vendor_string);

// Returns the brand (the maker) of the CPU, such as "Intel". The family
// tells Centaur's CPUs of IDT from those of VIA.
char * cpu_vendor_name(uint8_t vendor, uint32_t family);

// Returns the name of a CPU model, such as "Pentium MMX (P55C)", from the
// vendor and the decoded family and model, or NULL if it is not known.
// CPUs that have a brand string (CPUID 0x80000002-0x80000004) give their
// name with it; this is for the ones without it.
char * cpu_model_name(uint8_t vendor, uint32_t family, uint32_t model);

// Returns the name that the brand index (bits 7-0 of the CPUID leaf 1 EBX)
// of an Intel CPU without a brand string gives, or NULL
char * cpu_intel_brand_index_name(uint32_t brand_index, uint32_t signature);

// Returns the name of a hypervisor from its leaf 0x40000000 string, or NULL
char * cpu_hypervisor_name(char * hypervisor_string);

// Makes the brand string from the registers of CPUID 0x80000002-0x80000004:
// without the spaces at its start and end, with one space for each run of
// spaces and '?' for bytes that are not printable. "" if it is empty.
void cpu_brand_string(struct cpuid_registers registers[3], char string[49]);

// The registers of CPUID that hold feature flags
#define CPU_FEATURES_1_EDX    0   // Leaf 1 EDX
#define CPU_FEATURES_1_ECX    1   // Leaf 1 ECX
#define CPU_FEATURES_7_EBX    2   // Leaf 7 (subleaf 0) EBX
#define CPU_FEATURES_EXT_EDX  3   // Leaf 0x80000001 EDX
#define CPU_FEATURES_EXT_ECX  4   // Leaf 0x80000001 ECX
#define CPU_FEATURES_WORDS    5

// Returns the name of a feature flag bit, such as "SSE2", or NULL for a
// bit without a name. The bits of leaf 0x80000001 EDX that are copies of
// leaf 1 EDX (on AMD CPUs) have no name, so they are not shown twice.
char * cpu_feature_name(uint8_t word, uint8_t bit);

// Returns the name of a CR0 bit that the CPU detection cares about, such
// as "PE" for bit 0, or NULL
char * cpu_cr0_bit_name(uint8_t bit);

// A cache of the CPU
#define CPU_CACHE_DATA         1
#define CPU_CACHE_INSTRUCTION  2
#define CPU_CACHE_UNIFIED      3

#define CPU_CACHE_FULLY_ASSOCIATIVE 0xFFFF

struct cpu_cache
{
    uint8_t level;          // 1, 2 or 3
    uint8_t type;           // CPU_CACHE_
    uint16_t ways;          // 0 if not known, CPU_CACHE_FULLY_ASSOCIATIVE
    uint16_t line_size;     // In bytes, 0 if not known
    uint32_t size_kb;
};

// Each returns 1 and fills cache if the value describes a cache, 0 if not.

// A descriptor byte of Intel's CPUID leaf 2
uint8_t cpu_cache_from_descriptor(uint8_t descriptor, struct cpu_cache * cache);

// A subleaf of the deterministic cache parameters (Intel's leaf 4)
uint8_t cpu_cache_from_leaf_4(struct cpuid_registers * registers, struct cpu_cache * cache);

// ECX (data) or EDX (instruction) of leaf 0x80000005 (AMD and others)
uint8_t cpu_cache_from_l1_register(uint32_t value, uint8_t type, struct cpu_cache * cache);

// ECX (L2) or EDX (L3, AMD only) of leaf 0x80000006
uint8_t cpu_cache_from_l2_register(uint32_t ecx, struct cpu_cache * cache);
uint8_t cpu_cache_from_l3_register(uint32_t edx, struct cpu_cache * cache);

// Returns dividend / divisor, without the 64-bit division of the compiler's
// run-time library, which the kernel does not have. divisor must not be 0.
uint64_t cpu_divide_64(uint64_t dividend, uint32_t divisor);

// Returns the speed in kHz of a CPU that ran the cycles while the PIT
// counted pit_clocks, or 0 if pit_clocks is 0
uint32_t cpu_speed_khz(uint64_t cycles, uint32_t pit_clocks);

// The timing loops of cpu_detect.asm, for CPUs without a TSC
#define CPU_LOOP_DIVIDE  0  // 16 DIV r32 instructions per iteration, for 386s
#define CPU_LOOP_ADD     1  // 64 dependent ADD r32, r32 per iteration, for 486s and later

// Returns which timing loop suits the CPU family (3 for a 386)
uint8_t cpu_timing_loop(uint32_t family);

// Returns the clock cycles that one iteration of the timing loop takes on
// a CPU of the family, from the instruction timings of the manuals
uint32_t cpu_timing_loop_cycles(uint8_t loop, uint32_t family);

#endif
