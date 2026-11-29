/* DESCRIPTION: E93 CPU Detection Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef CPU_H
#define CPU_H

#include <stdint.h>

#include "cpu_decode.h"
#include "../libc/boolean.h"

// What cpu_info.fpu is
#define CPU_FPU_NONE  0
#define CPU_FPU_287   1
#define CPU_FPU_387   2     // A 387 or a later FPU, such as the one in a 486DX

// How cpu_info.speed_khz was found
#define CPU_SPEED_UNKNOWN  0     // The measurement failed; speed_khz is 0
#define CPU_SPEED_TSC      1     // Measured with the TSC against the PIT
#define CPU_SPEED_LOOP     2     // Estimated with a timing loop against the PIT

#define CPU_CACHE_MAX 8

// The CR0 bits that cpu_init() changes after the FPU test
#define CPU_CR0_MP  0x00000002
#define CPU_CR0_EM  0x00000004
#define CPU_CR0_TS  0x00000008

struct cpu_info
{
    boolean has_cpuid;
    boolean cyrix_division;         // Without CPUID: DIV kept the flags, as on Cyrix CPUs
    uint8_t vendor;                 // CPU_VENDOR_ (cpu_decode.h)
    char vendor_string[13];         // From CPUID leaf 0, "" without CPUID
    uint32_t max_leaf;              // The highest basic CPUID leaf
    uint32_t max_extended_leaf;     // The highest leaf from 0x80000000, or 0

    // From CPUID leaf 1. Without CPUID, family is 3 for a 386 and 4 for a
    // 486 (from the EFLAGS tests), and the others are 0.
    uint32_t signature;
    uint32_t family;
    uint32_t model;
    uint32_t stepping;
    uint32_t type;
    uint32_t brand_index;

    // The feature flag registers, by CPU_FEATURES_ (cpu_decode.h)
    uint32_t features[CPU_FEATURES_WORDS];

    char brand_string[49];          // "" if the CPU has none
    char hypervisor_string[13];     // From leaf 0x40000000, "" without a hypervisor

    uint8_t fpu;                    // CPU_FPU_
    uint8_t speed_method;           // CPU_SPEED_
    uint32_t speed_khz;

    uint8_t cache_count;
    struct cpu_cache caches[CPU_CACHE_MAX];

    // The L1 TLB entries for 4 KB pages, from leaf 0x80000005 (not Intel),
    // or 0 if not known
    uint8_t tlb_data_entries;
    uint8_t tlb_instruction_entries;
};

// Finds out what the CPU is and measures its speed, once at startup. It
// also sets CR0 for the FPU: EM without an FPU, so that FPU instructions
// fault, and MP with one. Takes about 30 ms.
void cpu_init(void);

// What cpu_init() found
struct cpu_info * cpu_get_info(void);

// Returns TRUE if the CPU has the feature: a bit of a CPU_FEATURES_ word,
// such as cpu_has_feature(CPU_FEATURES_1_EDX, 4) for the TSC
boolean cpu_has_feature(uint8_t word, uint8_t bit);

// The assembly routines of cpu_detect.asm
uint32_t cpu_changeable_eflags(uint32_t mask);
void cpu_cpuid(uint32_t leaf, uint32_t subleaf, struct cpuid_registers * registers);
uint32_t cpu_read_cr0(void);
void cpu_write_cr0(uint32_t value);
uint64_t cpu_read_tsc(void);
uint32_t cpu_fpu_probe(void);
uint32_t cpu_division_keeps_flags(void);
void cpu_loop_divide(uint32_t iterations);
void cpu_loop_add(uint32_t iterations);

#endif
