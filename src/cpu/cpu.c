/* DESCRIPTION: E93 CPU Detection Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "cpu.h"

#include "timer.h"
#include "../drivers/screen.h"

// EFLAGS bits
#define EFLAGS_IF  0x00000200   // Interrupts enabled
#define EFLAGS_AC  0x00040000   // Alignment check: only from the 486 on
#define EFLAGS_ID  0x00200000   // Can be changed if the CPU has CPUID

// The TSC bit of leaf 1 EDX, and the hypervisor bit of leaf 1 ECX
#define FEATURE_TSC_BIT         4
#define FEATURE_HYPERVISOR_BIT  31

// The PIT countdown (timer.h) is used once it counts at or below this, so
// that the count is surely running
#define COUNTDOWN_FIRST     0xFF00

// The PIT clocks of the measurements: about 27 ms with the TSC, and at
// least about 7 ms for each timing loop, which runs with interrupts off
#define TSC_WINDOW          0x8000
#define LOOP_WINDOW         0x2000

// How often the PIT is read before the measurement gives up, so that it
// cannot hang on a PIT that does not count. Each read takes about 1-3
// microseconds on real hardware.
#define POLL_LIMIT          0x00400000

// The timing loop grows up to this many iterations, and is tried at most
// this many times
#define LOOP_MAX_ITERATIONS 0x01000000
#define LOOP_MAX_TRIES      40

static struct cpu_info cpu_info_data;

struct cpu_info * cpu_get_info(void)
{
    return &cpu_info_data;
}

boolean cpu_has_feature(uint8_t word, uint8_t bit)
{
    if (word >= CPU_FEATURES_WORDS || bit >= 32)
    {
        return FALSE;
    }

    return (cpu_info_data.features[word] & ((uint32_t) 1 << bit)) != 0;
}

// Disables the interrupts and returns EFLAGS as it was
static uint32_t cpu_interrupts_off(void)
{
    uint32_t eflags;

    asm volatile("pushfl\n\tpopl %0\n\tcli" : "=r"(eflags) : : "memory");
    return eflags;
}

static void cpu_interrupts_restore(uint32_t eflags)
{
    if (eflags & EFLAGS_IF)
    {
        asm volatile("sti" : : : "memory");
    }
}

static void cpu_add_cache(struct cpu_info * info, struct cpu_cache * cache)
{
    // Leaf 2 can name a cache more than once
    for (uint8_t i = 0; i < info->cache_count; i++)
    {
        struct cpu_cache * known = &info->caches[i];

        if (known->level == cache->level && known->type == cache->type)
        {
            return;
        }
    }

    if (info->cache_count < CPU_CACHE_MAX)
    {
        info->caches[info->cache_count++] = *cache;
    }
}

static boolean cpu_has_cache_level(struct cpu_info * info, uint8_t level)
{
    for (uint8_t i = 0; i < info->cache_count; i++)
    {
        if (info->caches[i].level == level)
        {
            return TRUE;
        }
    }

    return FALSE;
}

// The descriptors of Intel's leaf 2: one byte each, in the registers whose
// bit 31 is clear. The lowest byte of EAX is not a descriptor.
static void cpu_read_leaf_2(struct cpu_info * info)
{
    struct cpuid_registers registers;
    struct cpu_cache cache;

    cpu_cpuid(2, 0, &registers);

    uint32_t values[4] = {registers.eax & 0xFFFFFF00, registers.ebx, registers.ecx, registers.edx};

    for (int i = 0; i < 4; i++)
    {
        if (values[i] & 0x80000000)
        {
            continue;
        }

        for (int shift = 0; shift < 32; shift += 8)
        {
            if (cpu_cache_from_descriptor((uint8_t) (values[i] >> shift), &cache))
            {
                cpu_add_cache(info, &cache);
            }
        }
    }
}

// Sorts the caches by level, data before instruction before unified
static void cpu_sort_caches(struct cpu_info * info)
{
    for (uint8_t i = 1; i < info->cache_count; i++)
    {
        struct cpu_cache cache = info->caches[i];
        uint8_t j = i;

        while (j > 0 && (info->caches[j - 1].level > cache.level
                         || (info->caches[j - 1].level == cache.level && info->caches[j - 1].type > cache.type)))
        {
            info->caches[j] = info->caches[j - 1];
            j--;
        }

        info->caches[j] = cache;
    }
}

static void cpu_read_caches(struct cpu_info * info)
{
    struct cpuid_registers registers;
    struct cpu_cache cache;

    // The deterministic cache parameters (Intel, VIA, Zhaoxin); other
    // vendors return 0 there, which ends the list
    if (info->max_leaf >= 4)
    {
        for (uint32_t subleaf = 0; subleaf < 16; subleaf++)
        {
            cpu_cpuid(4, subleaf, &registers);

            if (!cpu_cache_from_leaf_4(&registers, &cache))
            {
                break;
            }

            cpu_add_cache(info, &cache);
        }
    }

    // Older Intel CPUs, from the Pentium Pro on, only have the descriptors
    if (info->cache_count == 0 && info->vendor == CPU_VENDOR_INTEL && info->max_leaf >= 2)
    {
        cpu_read_leaf_2(info);
    }

    // AMD's L1 cache and TLB leaf, which Intel does not fill in
    boolean amd_style = info->vendor == CPU_VENDOR_AMD || info->vendor == CPU_VENDOR_HYGON
                        || info->vendor == CPU_VENDOR_CENTAUR || info->vendor == CPU_VENDOR_ZHAOXIN
                        || info->vendor == CPU_VENDOR_TRANSMETA;

    if (amd_style && info->max_extended_leaf >= 0x80000005)
    {
        cpu_cpuid(0x80000005, 0, &registers);

        if (!cpu_has_cache_level(info, 1))
        {
            if (cpu_cache_from_l1_register(registers.ecx, CPU_CACHE_DATA, &cache))
            {
                cpu_add_cache(info, &cache);
            }

            if (cpu_cache_from_l1_register(registers.edx, CPU_CACHE_INSTRUCTION, &cache))
            {
                cpu_add_cache(info, &cache);
            }
        }

        info->tlb_data_entries = (registers.ebx >> 16) & 0xFF;
        info->tlb_instruction_entries = registers.ebx & 0xFF;
    }

    // The L2 cache leaf, which Intel fills in too; the L3 part only AMD
    if (info->max_extended_leaf >= 0x80000006)
    {
        cpu_cpuid(0x80000006, 0, &registers);

        if (!cpu_has_cache_level(info, 2) && cpu_cache_from_l2_register(registers.ecx, &cache))
        {
            cpu_add_cache(info, &cache);
        }

        if ((info->vendor == CPU_VENDOR_AMD || info->vendor == CPU_VENDOR_HYGON)
            && !cpu_has_cache_level(info, 3) && cpu_cache_from_l3_register(registers.edx, &cache))
        {
            cpu_add_cache(info, &cache);
        }
    }

    cpu_sort_caches(info);
}

static void cpu_read_cpuid(struct cpu_info * info)
{
    struct cpuid_registers registers;
    struct cpu_signature signature;

    cpu_cpuid(0, 0, &registers);
    info->max_leaf = registers.eax;
    cpu_vendor_string(registers.ebx, registers.edx, registers.ecx, info->vendor_string);
    info->vendor = cpu_vendor_from_string(info->vendor_string);

    if (info->max_leaf >= 1)
    {
        cpu_cpuid(1, 0, &registers);
        info->signature = registers.eax;
        info->brand_index = registers.ebx & 0xFF;
        info->features[CPU_FEATURES_1_EDX] = registers.edx;
        info->features[CPU_FEATURES_1_ECX] = registers.ecx;

        cpu_decode_signature(registers.eax, &signature);
        info->family = signature.family;
        info->model = signature.model;
        info->stepping = signature.stepping;
        info->type = signature.type;
    }

    if (info->max_leaf >= 7)
    {
        cpu_cpuid(7, 0, &registers);
        info->features[CPU_FEATURES_7_EBX] = registers.ebx;
    }

    // CPUs without the extended leaves return something else here, such
    // as the values of their highest basic leaf
    cpu_cpuid(0x80000000, 0, &registers);

    if (registers.eax > 0x80000000 && registers.eax <= 0x8000FFFF)
    {
        info->max_extended_leaf = registers.eax;
    }

    if (info->max_extended_leaf >= 0x80000001)
    {
        cpu_cpuid(0x80000001, 0, &registers);
        info->features[CPU_FEATURES_EXT_EDX] = registers.edx;
        info->features[CPU_FEATURES_EXT_ECX] = registers.ecx;
    }

    if (info->max_extended_leaf >= 0x80000004)
    {
        struct cpuid_registers brand[3];

        for (uint32_t i = 0; i < 3; i++)
        {
            cpu_cpuid(0x80000002 + i, 0, &brand[i]);
        }

        cpu_brand_string(brand, info->brand_string);
    }

    if (cpu_has_feature(CPU_FEATURES_1_ECX, FEATURE_HYPERVISOR_BIT))
    {
        cpu_cpuid(0x40000000, 0, &registers);
        cpu_vendor_string(registers.ebx, registers.ecx, registers.edx, info->hypervisor_string);
    }

    cpu_read_caches(info);
}

static void cpu_detect_fpu(struct cpu_info * info)
{
    uint32_t cr0 = cpu_read_cr0();

    // With EM or TS set, FNINIT would raise exception 7
    cr0 &= ~(CPU_CR0_EM | CPU_CR0_TS);
    cpu_write_cr0(cr0);

    info->fpu = (uint8_t) cpu_fpu_probe();

    // Without an FPU, EM makes FPU instructions fault instead of doing
    // something undefined. With one, MP makes WAIT honour TS.
    if (info->fpu == CPU_FPU_NONE)
    {
        cr0 = (cr0 | CPU_CR0_EM) & ~CPU_CR0_MP;
    }
    else
    {
        cr0 |= CPU_CR0_MP;
    }

    cpu_write_cr0(cr0);
}

// Starts the PIT countdown and returns its count once it runs, or 0 if it
// does not count
static uint32_t cpu_countdown_begin(void)
{
    pit2_countdown_start();

    for (uint32_t i = 0; i < POLL_LIMIT; i++)
    {
        uint16_t count = pit2_countdown_read();

        if (count != 0 && count <= COUNTDOWN_FIRST)
        {
            return count;
        }
    }

    return 0;
}

// Counts the TSC cycles of TSC_WINDOW PIT clocks. Interrupts may come
// meanwhile: the TSC counts on. Returns the speed in kHz, or 0.
static uint32_t cpu_measure_tsc(void)
{
    for (int tries = 0; tries < 3; tries++)
    {
        uint32_t eflags = cpu_interrupts_off();
        uint32_t start = cpu_countdown_begin();
        uint64_t tsc_start = cpu_read_tsc();
        cpu_interrupts_restore(eflags);

        if (start == 0)
        {
            return 0;
        }

        for (uint32_t i = 0; i < POLL_LIMIT; i++)
        {
            // The count and the TSC are read in the same order as at the
            // start, so the time of the reads cancels out
            eflags = cpu_interrupts_off();
            uint32_t count = pit2_countdown_read();
            uint64_t tsc = cpu_read_tsc();
            boolean ended = pit2_countdown_ended();
            cpu_interrupts_restore(eflags);

            // Too late to tell how often the count went round: try again
            if (ended)
            {
                break;
            }

            if (start - count >= TSC_WINDOW)
            {
                return cpu_speed_khz(tsc - tsc_start, start - count);
            }
        }
    }

    return 0;
}

static void cpu_run_timing_loop(uint8_t loop, uint32_t iterations)
{
    if (loop == CPU_LOOP_DIVIDE)
    {
        cpu_loop_divide(iterations);
    }
    else
    {
        cpu_loop_add(iterations);
    }
}

// Runs the timing loop for the family until it takes at least LOOP_WINDOW
// PIT clocks, with interrupts off so that they do not slow it down.
// Returns the estimated speed in kHz, or 0.
static uint32_t cpu_measure_loop(uint32_t family)
{
    uint8_t loop = cpu_timing_loop(family);
    uint32_t iterations = 16;

    for (int tries = 0; tries < LOOP_MAX_TRIES; tries++)
    {
        uint32_t eflags = cpu_interrupts_off();
        uint32_t start = cpu_countdown_begin();

        if (start == 0)
        {
            cpu_interrupts_restore(eflags);
            return 0;
        }

        cpu_run_timing_loop(loop, iterations);

        uint32_t end = pit2_countdown_read();
        boolean ended = pit2_countdown_ended();
        cpu_interrupts_restore(eflags);

        // The count went round: the loop was much too long
        if (ended)
        {
            iterations = (iterations > 4) ? iterations / 4 : 1;
            continue;
        }

        uint32_t elapsed = start - end;

        if (elapsed >= LOOP_WINDOW)
        {
            uint64_t cycles = (uint64_t) iterations * cpu_timing_loop_cycles(loop, family);

            return cpu_speed_khz(cycles, elapsed);
        }

        if (iterations >= LOOP_MAX_ITERATIONS)
        {
            return 0;
        }

        // Grow faster while the loop is still very short
        iterations *= (elapsed < LOOP_WINDOW / 16) ? 8 : 2;
    }

    return 0;
}

static void cpu_measure_speed(struct cpu_info * info)
{
    // Keeps port 0x61 as it was before the first countdown, for the speaker
    uint8_t port_61 = pit2_countdown_start();

    if (cpu_has_feature(CPU_FEATURES_1_EDX, FEATURE_TSC_BIT))
    {
        info->speed_khz = cpu_measure_tsc();
        info->speed_method = CPU_SPEED_TSC;
    }
    else
    {
        info->speed_khz = cpu_measure_loop(info->family);
        info->speed_method = CPU_SPEED_LOOP;
    }

    pit2_countdown_stop(port_61);

    if (info->speed_khz == 0)
    {
        info->speed_method = CPU_SPEED_UNKNOWN;
    }
}

void cpu_init(void)
{
    printl_color("Detecting the CPU...\n", OUTPUT_COLOR);

    struct cpu_info * info = &cpu_info_data;

    // A 386 cannot set the AC flag. A CPU that can change the ID flag has
    // CPUID; 486s and some later CPUs (or ones with CPUID turned off) can not.
    if (cpu_changeable_eflags(EFLAGS_AC) == 0)
    {
        info->family = 3;
    }
    else if (cpu_changeable_eflags(EFLAGS_ID) == 0)
    {
        info->family = 4;
    }
    else
    {
        info->has_cpuid = TRUE;
        info->family = 4;
        cpu_read_cpuid(info);
    }

    if (!info->has_cpuid)
    {
        info->cyrix_division = (boolean) cpu_division_keeps_flags();
        info->vendor = info->cyrix_division ? CPU_VENDOR_CYRIX : CPU_VENDOR_UNKNOWN;
    }

    cpu_detect_fpu(info);
    cpu_measure_speed(info);
}
