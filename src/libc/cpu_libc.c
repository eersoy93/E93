/* DESCRIPTION: E93 C Library CPU Functions Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "cpu_libc.h"

#include "../cpu/cpu.h"
#include "../drivers/screen.h"
#include "../kernel/command_service.h"
#include "boolean.h"
#include "io.h"
#include "pager.h"
#include "string.h"
#include "switches.h"

#include <stddef.h>

// The bit of /V from switches_parse()
#define SHOWCPU_SWITCH_V 0x01

static boolean print_number(uint32_t number)
{
    char text[12] = "";

    int_to_ascii((int32_t) number, text);
    return pager_print(text, OUTPUT_COLOR);
}

static boolean print_hex(uint32_t number)
{
    char text[11] = "";

    hex_to_ascii(number, text);
    return pager_print(text, OUTPUT_COLOR);
}

static boolean print_line(char * label, char * value)
{
    return pager_print(label, OUTPUT_COLOR) && pager_println(value, OUTPUT_COLOR);
}

static char * cpu_brand(struct cpu_info * info)
{
    if (!info->has_cpuid && info->vendor == CPU_VENDOR_UNKNOWN)
    {
        return "Unknown (no CPUID)";
    }

    return cpu_vendor_name(info->vendor, info->family);
}

// Prints the model: the brand string, or a name from the family and model
static boolean print_model(struct cpu_info * info)
{
    if (!pager_print("Model: ", OUTPUT_COLOR))
    {
        return FALSE;
    }

    if (!info->has_cpuid)
    {
        return pager_println((info->family == 3) ? "386 class" : "486 class", OUTPUT_COLOR);
    }

    if (info->brand_string[0] != '\0')
    {
        return pager_println(info->brand_string, OUTPUT_COLOR);
    }

    char * name = NULL;

    if (info->vendor == CPU_VENDOR_INTEL)
    {
        name = cpu_intel_brand_index_name(info->brand_index, info->signature);
    }

    if (name == NULL)
    {
        name = cpu_model_name(info->vendor, info->family, info->model);
    }

    if (name != NULL)
    {
        return pager_println(name, OUTPUT_COLOR);
    }

    return pager_print("Family ", OUTPUT_COLOR) && print_number(info->family)
           && pager_print(", model ", OUTPUT_COLOR) && print_number(info->model)
           && pager_println("", OUTPUT_COLOR);
}

static boolean print_speed(struct cpu_info * info)
{
    if (!pager_print("Speed: ", OUTPUT_COLOR))
    {
        return FALSE;
    }

    if (info->speed_method == CPU_SPEED_UNKNOWN)
    {
        return pager_println("Unknown", OUTPUT_COLOR);
    }

    // Without a TSC the speed comes from instruction timings
    if (info->speed_method == CPU_SPEED_LOOP && !pager_print("about ", OUTPUT_COLOR))
    {
        return FALSE;
    }

    return print_number((info->speed_khz + 500) / 1000) && pager_println(" MHz", OUTPUT_COLOR);
}

static boolean print_cpuid_details(struct cpu_info * info)
{
    if (!info->has_cpuid)
    {
        if (info->family == 3)
        {
            return pager_println("CPUID: No (386 class: the EFLAGS AC bit cannot be changed)", OUTPUT_COLOR);
        }

        return pager_println("CPUID: No (486 class: the EFLAGS ID bit cannot be changed)", OUTPUT_COLOR)
               && print_line("DIV flags test: ", info->cyrix_division ? "Cyrix (DIV keeps the flags)"
                                                                      : "Not Cyrix (DIV changes the flags)");
    }

    if (!pager_print("CPUID: Yes, highest leaf ", OUTPUT_COLOR) || !print_hex(info->max_leaf))
    {
        return FALSE;
    }

    if (info->max_extended_leaf != 0
        && (!pager_print(" and ", OUTPUT_COLOR) || !print_hex(info->max_extended_leaf)))
    {
        return FALSE;
    }

    if (!pager_println("", OUTPUT_COLOR) || !print_line("Vendor string: ", info->vendor_string))
    {
        return FALSE;
    }

    if (info->max_leaf >= 1
        && (!pager_print("Family ", OUTPUT_COLOR) || !print_number(info->family)
            || !pager_print(", model ", OUTPUT_COLOR) || !print_number(info->model)
            || !pager_print(", stepping ", OUTPUT_COLOR) || !print_number(info->stepping)
            || !pager_print(" (signature ", OUTPUT_COLOR) || !print_hex(info->signature)
            || !pager_println(")", OUTPUT_COLOR)))
    {
        return FALSE;
    }

    if (info->type == 1 && !pager_println("Type: OverDrive", OUTPUT_COLOR))
    {
        return FALSE;
    }

    if (info->type == 2 && !pager_println("Type: Second CPU of a dual system", OUTPUT_COLOR))
    {
        return FALSE;
    }

    if (info->brand_string[0] != '\0' && !print_line("Brand string: ", info->brand_string))
    {
        return FALSE;
    }

    if (info->hypervisor_string[0] != '\0')
    {
        char * name = cpu_hypervisor_name(info->hypervisor_string);

        if (name == NULL)
        {
            return print_line("Hypervisor: ", info->hypervisor_string);
        }

        if (!pager_print("Hypervisor: ", OUTPUT_COLOR) || !pager_print(name, OUTPUT_COLOR)
            || !pager_print(" (", OUTPUT_COLOR) || !pager_print(info->hypervisor_string, OUTPUT_COLOR)
            || !pager_println(")", OUTPUT_COLOR))
        {
            return FALSE;
        }
    }

    return TRUE;
}

// Prints the names of the feature flags of the words, wrapped to the
// screen and indented, after the title. Prints nothing if none are set.
static boolean print_features(struct cpu_info * info, char * title, uint8_t first_word, uint8_t last_word)
{
    int cols = screen_get_cols();
    int col = 0;
    boolean started = FALSE;

    for (uint8_t word = first_word; word <= last_word; word++)
    {
        for (uint8_t bit = 0; bit < 32; bit++)
        {
            char * name = cpu_feature_name(word, bit);

            if (name == NULL || (info->features[word] & ((uint32_t) 1 << bit)) == 0)
            {
                continue;
            }

            if (!started)
            {
                if (!pager_println(title, OUTPUT_COLOR))
                {
                    return FALSE;
                }

                started = TRUE;
            }

            int length = strlen(name);

            // Lines end before the last column, where the screen would
            // move to the next row by itself
            if (col > 0 && col + 1 + length >= cols)
            {
                if (!pager_println("", OUTPUT_COLOR))
                {
                    return FALSE;
                }

                col = 0;
            }

            if (!pager_print((col == 0) ? "  " : " ", OUTPUT_COLOR) || !pager_print(name, OUTPUT_COLOR))
            {
                return FALSE;
            }

            col += ((col == 0) ? 2 : 1) + length;
        }
    }

    return !started || pager_println("", OUTPUT_COLOR);
}

static boolean print_cache(struct cpu_cache * cache)
{
    char * type = "";

    if (cache->type == CPU_CACHE_DATA)
    {
        type = " data";
    }
    else if (cache->type == CPU_CACHE_INSTRUCTION)
    {
        type = " instruction";
    }

    if (!pager_print("L", OUTPUT_COLOR) || !print_number(cache->level) || !pager_print(type, OUTPUT_COLOR)
        || !pager_print(" cache: ", OUTPUT_COLOR))
    {
        return FALSE;
    }

    boolean megabytes = cache->size_kb >= 1024 && cache->size_kb % 1024 == 0;

    if (!print_number(megabytes ? cache->size_kb / 1024 : cache->size_kb)
        || !pager_print(megabytes ? " MB" : " KB", OUTPUT_COLOR))
    {
        return FALSE;
    }

    if (cache->ways == CPU_CACHE_FULLY_ASSOCIATIVE)
    {
        if (!pager_print(", fully associative", OUTPUT_COLOR))
        {
            return FALSE;
        }
    }
    else if (cache->ways == 1)
    {
        if (!pager_print(", direct-mapped", OUTPUT_COLOR))
        {
            return FALSE;
        }
    }
    else if (cache->ways != 0)
    {
        if (!pager_print(", ", OUTPUT_COLOR) || !print_number(cache->ways) || !pager_print("-way", OUTPUT_COLOR))
        {
            return FALSE;
        }
    }

    if (cache->line_size != 0
        && (!pager_print(", ", OUTPUT_COLOR) || !print_number(cache->line_size)
            || !pager_print("-byte lines", OUTPUT_COLOR)))
    {
        return FALSE;
    }

    return pager_println("", OUTPUT_COLOR);
}

static boolean print_caches(struct cpu_info * info)
{
    for (uint8_t i = 0; i < info->cache_count; i++)
    {
        if (!print_cache(&info->caches[i]))
        {
            return FALSE;
        }
    }

    if (info->tlb_data_entries != 0 || info->tlb_instruction_entries != 0)
    {
        return pager_print("L1 TLB for 4 KB pages: ", OUTPUT_COLOR) && print_number(info->tlb_data_entries)
               && pager_print(" data, ", OUTPUT_COLOR) && print_number(info->tlb_instruction_entries)
               && pager_println(" instruction entries", OUTPUT_COLOR);
    }

    return TRUE;
}

static boolean print_cr0(void)
{
    uint32_t cr0 = cpu_read_cr0();

    if (!pager_print("CR0: ", OUTPUT_COLOR) || !print_hex(cr0) || !pager_print(" (", OUTPUT_COLOR))
    {
        return FALSE;
    }

    boolean first = TRUE;

    for (uint8_t bit = 0; bit < 32; bit++)
    {
        char * name = cpu_cr0_bit_name(bit);

        if (name == NULL || (cr0 & ((uint32_t) 1 << bit)) == 0)
        {
            continue;
        }

        if ((!first && !pager_print(" ", OUTPUT_COLOR)) || !pager_print(name, OUTPUT_COLOR))
        {
            return FALSE;
        }

        first = FALSE;
    }

    return pager_println(")", OUTPUT_COLOR);
}

static void show_cpu_details(struct cpu_info * info)
{
    if (!print_cpuid_details(info))
    {
        return;
    }

    if (info->fpu != CPU_FPU_NONE
        && !print_line("FPU type: ", (info->fpu == CPU_FPU_287) ? "287" : "387 or later"))
    {
        return;
    }

    char * method = "Failed (the PIT did not count)";

    if (info->speed_method == CPU_SPEED_TSC)
    {
        method = "TSC against the PIT";
    }
    else if (info->speed_method == CPU_SPEED_LOOP)
    {
        method = "Timing loop against the PIT (no TSC)";
    }

    if (!print_line("Speed measurement: ", method)
        || !print_features(info, "Features:", CPU_FEATURES_1_EDX, CPU_FEATURES_7_EBX)
        || !print_features(info, "Extended features:", CPU_FEATURES_EXT_EDX, CPU_FEATURES_EXT_ECX)
        || !print_caches(info))
    {
        return;
    }

    print_cr0();
}

void show_cpu(char * arguments)
{
    uint32_t switches = 0;
    char * unknown = switches_parse(arguments, "V", &switches);

    if (unknown != NULL)
    {
        command_argument_error("SHOWCPU", unknown);
        return;
    }

    struct cpu_info * info = cpu_get_info();

    pager_start();

    if (!print_line("Brand: ", cpu_brand(info)) || !print_model(info) || !print_speed(info)
        || !print_line("FPU: ", (info->fpu != CPU_FPU_NONE) ? "Yes" : "No"))
    {
        return;
    }

    if (switches & SHOWCPU_SWITCH_V)
    {
        show_cpu_details(info);
    }
}
