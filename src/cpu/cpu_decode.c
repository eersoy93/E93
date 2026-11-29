/* DESCRIPTION: E93 CPU Identification Decoding Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "cpu_decode.h"

#include <stddef.h>

// The vendor strings of CPUID leaf 0 (from the CPUID page of Wikipedia
// and the manuals of the vendors)
struct cpu_vendor_entry
{
    char * string;
    uint8_t vendor;
};

static struct cpu_vendor_entry cpu_vendors[] = {
    {"GenuineIntel", CPU_VENDOR_INTEL},
    {"AuthenticAMD", CPU_VENDOR_AMD},
    {"AMDisbetter!", CPU_VENDOR_AMD},       // Early AMD K5 samples
    {"CyrixInstead", CPU_VENDOR_CYRIX},
    {"CentaurHauls", CPU_VENDOR_CENTAUR},
    {"TransmetaCPU", CPU_VENDOR_TRANSMETA},
    {"GenuineTMx86", CPU_VENDOR_TRANSMETA},
    {"NexGenDriven", CPU_VENDOR_NEXGEN},
    {"UMC UMC UMC ", CPU_VENDOR_UMC},
    {"SiS SiS SiS ", CPU_VENDOR_SIS},
    {"Geode by NSC", CPU_VENDOR_NSC},
    {"RiseRiseRise", CPU_VENDOR_RISE},
    {"TI CPU@Work ", CPU_VENDOR_TI},
    {"Vortex86 SoC", CPU_VENDOR_VORTEX86},
    {"Genuine  RDC", CPU_VENDOR_RDC},
    {"HygonGenuine", CPU_VENDOR_HYGON},
    {"  Shanghai  ", CPU_VENDOR_ZHAOXIN}
};

#define CPU_VENDOR_COUNT (sizeof(cpu_vendors) / sizeof(cpu_vendors[0]))

// The brands of the vendors, in the order of the CPU_VENDOR_ values.
// Centaur's CPUs are handled in cpu_vendor_name().
static char * cpu_vendor_names[] = {
    "Unknown",
    "Intel",
    "AMD",
    "Cyrix",
    "VIA (Centaur)",
    "Transmeta",
    "NexGen",
    "UMC",
    "SiS",
    "National Semiconductor",
    "Rise",
    "Texas Instruments",
    "DM&P (Vortex86)",
    "RDC",
    "Hygon",
    "Zhaoxin"
};

#define CPU_VENDOR_NAME_COUNT (sizeof(cpu_vendor_names) / sizeof(cpu_vendor_names[0]))

// The names of the CPU models without a brand string. A model of
// CPU_ANY_MODEL names the whole family, after its known models.
#define CPU_ANY_MODEL 0xFFFF

struct cpu_model_entry
{
    uint8_t vendor;
    uint16_t family;
    uint16_t model;
    char * name;
};

static struct cpu_model_entry cpu_models[] = {
    {CPU_VENDOR_INTEL, 4, 0, "486DX"},
    {CPU_VENDOR_INTEL, 4, 1, "486DX"},
    {CPU_VENDOR_INTEL, 4, 2, "486SX"},
    {CPU_VENDOR_INTEL, 4, 3, "486DX2"},
    {CPU_VENDOR_INTEL, 4, 4, "486SL"},
    {CPU_VENDOR_INTEL, 4, 5, "486SX2"},
    {CPU_VENDOR_INTEL, 4, 7, "486DX2 (write-back)"},
    {CPU_VENDOR_INTEL, 4, 8, "486DX4"},
    {CPU_VENDOR_INTEL, 4, 9, "486DX4 (write-back)"},
    {CPU_VENDOR_INTEL, 4, CPU_ANY_MODEL, "486"},
    {CPU_VENDOR_INTEL, 5, 1, "Pentium (P5)"},
    {CPU_VENDOR_INTEL, 5, 2, "Pentium (P54C)"},
    {CPU_VENDOR_INTEL, 5, 3, "Pentium OverDrive (P24T)"},
    {CPU_VENDOR_INTEL, 5, 4, "Pentium MMX (P55C)"},
    {CPU_VENDOR_INTEL, 5, 7, "Mobile Pentium (P54LM)"},
    {CPU_VENDOR_INTEL, 5, 8, "Mobile Pentium MMX (Tillamook)"},
    {CPU_VENDOR_INTEL, 5, 9, "Quark"},
    {CPU_VENDOR_INTEL, 5, CPU_ANY_MODEL, "Pentium"},
    {CPU_VENDOR_INTEL, 6, 1, "Pentium Pro"},
    {CPU_VENDOR_INTEL, 6, 3, "Pentium II (Klamath)"},
    {CPU_VENDOR_INTEL, 6, 5, "Pentium II (Deschutes)"},
    {CPU_VENDOR_INTEL, 6, 6, "Celeron (Mendocino)"},
    {CPU_VENDOR_INTEL, 6, 7, "Pentium III (Katmai)"},
    {CPU_VENDOR_INTEL, 6, 8, "Pentium III (Coppermine)"},
    {CPU_VENDOR_INTEL, 6, 9, "Pentium M (Banias)"},
    {CPU_VENDOR_INTEL, 6, 10, "Pentium III Xeon (Cascades)"},
    {CPU_VENDOR_INTEL, 6, 11, "Pentium III (Tualatin)"},
    {CPU_VENDOR_INTEL, 6, 13, "Pentium M (Dothan)"},
    {CPU_VENDOR_INTEL, 6, 14, "Core (Yonah)"},
    {CPU_VENDOR_INTEL, 6, 15, "Core 2 (Merom)"},
    {CPU_VENDOR_INTEL, 6, 22, "Core 2 (Merom)"},
    {CPU_VENDOR_INTEL, 6, 23, "Core 2 (Penryn)"},
    {CPU_VENDOR_INTEL, 6, 28, "Atom (Bonnell)"},
    {CPU_VENDOR_INTEL, 15, CPU_ANY_MODEL, "Pentium 4"},
    {CPU_VENDOR_AMD, 4, 3, "Am486DX2"},
    {CPU_VENDOR_AMD, 4, 7, "Am486DX2 (write-back)"},
    {CPU_VENDOR_AMD, 4, 8, "Am486DX4"},
    {CPU_VENDOR_AMD, 4, 9, "Am486DX4 (write-back)"},
    {CPU_VENDOR_AMD, 4, 14, "Am5x86"},
    {CPU_VENDOR_AMD, 4, 15, "Am5x86 (write-back)"},
    {CPU_VENDOR_AMD, 4, CPU_ANY_MODEL, "Am486"},
    {CPU_VENDOR_AMD, 5, 0, "K5 (SSA/5)"},
    {CPU_VENDOR_AMD, 5, 1, "K5"},
    {CPU_VENDOR_AMD, 5, 2, "K5"},
    {CPU_VENDOR_AMD, 5, 3, "K5"},
    {CPU_VENDOR_AMD, 5, 6, "K6"},
    {CPU_VENDOR_AMD, 5, 7, "K6 (Little Foot)"},
    {CPU_VENDOR_AMD, 5, 8, "K6-2"},
    {CPU_VENDOR_AMD, 5, 9, "K6-III"},
    {CPU_VENDOR_AMD, 5, 10, "Geode LX"},
    {CPU_VENDOR_AMD, 5, 13, "K6-2+ or K6-III+"},
    {CPU_VENDOR_AMD, 6, 1, "Athlon (K7)"},
    {CPU_VENDOR_AMD, 6, 2, "Athlon (K75)"},
    {CPU_VENDOR_AMD, 6, 3, "Duron (Spitfire)"},
    {CPU_VENDOR_AMD, 6, 4, "Athlon (Thunderbird)"},
    {CPU_VENDOR_AMD, 6, 6, "Athlon (Palomino)"},
    {CPU_VENDOR_AMD, 6, 7, "Duron (Morgan)"},
    {CPU_VENDOR_AMD, 6, 8, "Athlon (Thoroughbred)"},
    {CPU_VENDOR_AMD, 6, 10, "Athlon (Barton)"},
    {CPU_VENDOR_AMD, 6, CPU_ANY_MODEL, "Athlon"},
    {CPU_VENDOR_AMD, 15, CPU_ANY_MODEL, "K8 (Athlon 64 or Opteron)"},
    {CPU_VENDOR_CYRIX, 4, 4, "MediaGX"},
    {CPU_VENDOR_CYRIX, 4, 9, "5x86"},
    {CPU_VENDOR_CYRIX, 5, 2, "6x86"},
    {CPU_VENDOR_CYRIX, 5, 4, "MediaGX MMX"},
    {CPU_VENDOR_CYRIX, 6, 0, "6x86MX (MII)"},
    {CPU_VENDOR_CYRIX, 6, 5, "Cyrix III (Joshua)"},
    {CPU_VENDOR_CENTAUR, 5, 4, "WinChip C6"},
    {CPU_VENDOR_CENTAUR, 5, 8, "WinChip 2"},
    {CPU_VENDOR_CENTAUR, 5, 9, "WinChip 3"},
    {CPU_VENDOR_CENTAUR, 6, 6, "C3 (Samuel)"},
    {CPU_VENDOR_CENTAUR, 6, 7, "C3 (Samuel 2 or Ezra)"},
    {CPU_VENDOR_CENTAUR, 6, 8, "C3 (Ezra-T)"},
    {CPU_VENDOR_CENTAUR, 6, 9, "C3 (Nehemiah)"},
    {CPU_VENDOR_CENTAUR, 6, 10, "C7 (Esther)"},
    {CPU_VENDOR_CENTAUR, 6, 13, "C7 (Esther)"},
    {CPU_VENDOR_CENTAUR, 6, 15, "Nano"},
    {CPU_VENDOR_NEXGEN, 5, 0, "Nx586"},
    {CPU_VENDOR_UMC, 4, 1, "U5D"},
    {CPU_VENDOR_UMC, 4, 2, "U5S"},
    {CPU_VENDOR_RISE, 5, 0, "mP6"},
    {CPU_VENDOR_RISE, 5, 2, "mP6"},
    {CPU_VENDOR_SIS, 5, 0, "55x"},
    {CPU_VENDOR_NSC, 5, 4, "Geode GX1"},
    {CPU_VENDOR_NSC, 5, 5, "Geode GX2"},
    {CPU_VENDOR_TRANSMETA, 5, CPU_ANY_MODEL, "Crusoe"},
    {CPU_VENDOR_TRANSMETA, 15, CPU_ANY_MODEL, "Efficeon"}
};

#define CPU_MODEL_COUNT (sizeof(cpu_models) / sizeof(cpu_models[0]))

// The hypervisor strings of CPUID leaf 0x40000000, without the NUL bytes
// at their ends
struct cpu_hypervisor_entry
{
    char * string;
    char * name;
};

static struct cpu_hypervisor_entry cpu_hypervisors[] = {
    {"KVMKVMKVM", "KVM"},
    {"Linux KVM Hv", "KVM with Hyper-V interface"},
    {"TCGTCGTCGTCG", "QEMU TCG"},
    {"Microsoft Hv", "Microsoft Hyper-V"},
    {"VMwareVMware", "VMware"},
    {"XenVMMXenVMM", "Xen"},
    {"VBoxVBoxVBox", "VirtualBox"},
    {"bhyve bhyve ", "bhyve"},
    {"BHyVE BHyVE ", "bhyve"},
    {"prl hyperv  ", "Parallels"},
    {" lrpepyh  vr", "Parallels"},
    {"ACRNACRNACRN", "ACRN"},
    {"___ NVMM ___", "NetBSD NVMM"},
    {"OpenBSDVMM58", "OpenBSD VMM"},
    {"HAXMHAXMHAXM", "Intel HAXM"}
};

#define CPU_HYPERVISOR_COUNT (sizeof(cpu_hypervisors) / sizeof(cpu_hypervisors[0]))

// The feature flags, with the mnemonics of the Intel and AMD manuals
static char * cpu_features_1_edx[32] = {
    "FPU", "VME", "DE", "PSE", "TSC", "MSR", "PAE", "MCE",
    "CX8", "APIC", NULL, "SEP", "MTRR", "PGE", "MCA", "CMOV",
    "PAT", "PSE-36", "PSN", "CLFSH", NULL, "DS", "ACPI", "MMX",
    "FXSR", "SSE", "SSE2", "SS", "HTT", "TM", "IA64", "PBE"
};

static char * cpu_features_1_ecx[32] = {
    "SSE3", "PCLMULQDQ", "DTES64", "MONITOR", "DS-CPL", "VMX", "SMX", "EIST",
    "TM2", "SSSE3", "CNXT-ID", "SDBG", "FMA", "CX16", "XTPR", "PDCM",
    NULL, "PCID", "DCA", "SSE4.1", "SSE4.2", "X2APIC", "MOVBE", "POPCNT",
    "TSC-DEADLINE", "AES", "XSAVE", "OSXSAVE", "AVX", "F16C", "RDRAND", "HYPERVISOR"
};

static char * cpu_features_7_ebx[32] = {
    "FSGSBASE", "TSC-ADJUST", "SGX", "BMI1", "HLE", "AVX2", NULL, "SMEP",
    "BMI2", "ERMS", "INVPCID", "RTM", "PQM", NULL, "MPX", "PQE",
    "AVX512F", "AVX512DQ", "RDSEED", "ADX", "SMAP", "AVX512IFMA", NULL, "CLFLUSHOPT",
    "CLWB", "PT", "AVX512PF", "AVX512ER", "AVX512CD", "SHA", "AVX512BW", "AVX512VL"
};

// Only the bits that are not copies of leaf 1 EDX
static char * cpu_features_ext_edx[32] = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL,
    NULL, NULL, NULL, "SYSCALL", NULL, NULL, NULL, NULL,
    NULL, NULL, NULL, "MP", "NX", NULL, "MMXEXT", NULL,
    NULL, "FFXSR", "PAGE1GB", "RDTSCP", NULL, "LM", "3DNOWEXT", "3DNOW"
};

static char * cpu_features_ext_ecx[32] = {
    "LAHF-SAHF", "CMP-LEGACY", "SVM", "EXTAPIC", "CR8-LEGACY", "LZCNT", "SSE4A", "MISALIGNSSE",
    "PREFETCHW", "OSVW", "IBS", "XOP", "SKINIT", "WDT", NULL, "LWP",
    "FMA4", "TCE", NULL, NULL, NULL, "TBM", "TOPOEXT", NULL,
    NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL
};

static char ** cpu_feature_words[CPU_FEATURES_WORDS] = {
    cpu_features_1_edx,
    cpu_features_1_ecx,
    cpu_features_7_ebx,
    cpu_features_ext_edx,
    cpu_features_ext_ecx
};

// The cache descriptors of Intel's leaf 2 (from the CPUID page of
// Wikipedia and Intel's manuals). Only caches are here, not TLBs.
struct cpu_descriptor_entry
{
    uint8_t descriptor;
    uint8_t level;
    uint8_t type;
    uint8_t ways;
    uint8_t line_size;
    uint16_t size_kb;
};

static struct cpu_descriptor_entry cpu_descriptors[] = {
    {0x06, 1, CPU_CACHE_INSTRUCTION, 4, 32, 8},
    {0x08, 1, CPU_CACHE_INSTRUCTION, 4, 32, 16},
    {0x09, 1, CPU_CACHE_INSTRUCTION, 4, 64, 32},
    {0x0A, 1, CPU_CACHE_DATA, 2, 32, 8},
    {0x0C, 1, CPU_CACHE_DATA, 4, 32, 16},
    {0x0D, 1, CPU_CACHE_DATA, 4, 64, 16},
    {0x0E, 1, CPU_CACHE_DATA, 6, 64, 24},
    {0x21, 2, CPU_CACHE_UNIFIED, 8, 64, 256},
    {0x22, 3, CPU_CACHE_UNIFIED, 4, 64, 512},
    {0x23, 3, CPU_CACHE_UNIFIED, 8, 64, 1024},
    {0x25, 3, CPU_CACHE_UNIFIED, 8, 64, 2048},
    {0x29, 3, CPU_CACHE_UNIFIED, 8, 64, 4096},
    {0x2C, 1, CPU_CACHE_DATA, 8, 64, 32},
    {0x30, 1, CPU_CACHE_INSTRUCTION, 8, 64, 32},
    {0x41, 2, CPU_CACHE_UNIFIED, 4, 32, 128},
    {0x42, 2, CPU_CACHE_UNIFIED, 4, 32, 256},
    {0x43, 2, CPU_CACHE_UNIFIED, 4, 32, 512},
    {0x44, 2, CPU_CACHE_UNIFIED, 4, 32, 1024},
    {0x45, 2, CPU_CACHE_UNIFIED, 4, 32, 2048},
    {0x46, 3, CPU_CACHE_UNIFIED, 4, 64, 4096},
    {0x47, 3, CPU_CACHE_UNIFIED, 8, 64, 8192},
    {0x48, 2, CPU_CACHE_UNIFIED, 12, 64, 3072},
    {0x4E, 2, CPU_CACHE_UNIFIED, 24, 64, 6144},
    {0x60, 1, CPU_CACHE_DATA, 8, 64, 16},
    {0x66, 1, CPU_CACHE_DATA, 4, 64, 8},
    {0x67, 1, CPU_CACHE_DATA, 4, 64, 16},
    {0x68, 1, CPU_CACHE_DATA, 4, 64, 32},
    {0x78, 2, CPU_CACHE_UNIFIED, 4, 64, 1024},
    {0x79, 2, CPU_CACHE_UNIFIED, 8, 64, 128},
    {0x7A, 2, CPU_CACHE_UNIFIED, 8, 64, 256},
    {0x7B, 2, CPU_CACHE_UNIFIED, 8, 64, 512},
    {0x7C, 2, CPU_CACHE_UNIFIED, 8, 64, 1024},
    {0x7D, 2, CPU_CACHE_UNIFIED, 8, 64, 2048},
    {0x7F, 2, CPU_CACHE_UNIFIED, 2, 64, 512},
    {0x80, 2, CPU_CACHE_UNIFIED, 8, 64, 512},
    {0x82, 2, CPU_CACHE_UNIFIED, 8, 32, 256},
    {0x83, 2, CPU_CACHE_UNIFIED, 8, 32, 512},
    {0x84, 2, CPU_CACHE_UNIFIED, 8, 32, 1024},
    {0x85, 2, CPU_CACHE_UNIFIED, 8, 32, 2048},
    {0x86, 2, CPU_CACHE_UNIFIED, 4, 64, 512},
    {0x87, 2, CPU_CACHE_UNIFIED, 8, 64, 1024}
};

#define CPU_DESCRIPTOR_COUNT (sizeof(cpu_descriptors) / sizeof(cpu_descriptors[0]))

// Returns 1 if the strings are the same
static uint8_t cpu_same_string(char * a, char * b)
{
    while (*a != '\0' && *a == *b)
    {
        a++;
        b++;
    }

    return *a == *b;
}

void cpu_decode_signature(uint32_t eax, struct cpu_signature * signature)
{
    uint32_t family = (eax >> 8) & 0x0F;
    uint32_t model = (eax >> 4) & 0x0F;

    // The extended model is used with families 6 and 15, the extended
    // family only with family 15
    if (family == 6 || family == 15)
    {
        model += ((eax >> 16) & 0x0F) << 4;
    }

    if (family == 15)
    {
        family += (eax >> 20) & 0xFF;
    }

    signature->family = family;
    signature->model = model;
    signature->stepping = eax & 0x0F;
    signature->type = (eax >> 12) & 0x03;
}

void cpu_vendor_string(uint32_t first, uint32_t second, uint32_t third, char string[13])
{
    uint32_t words[3] = {first, second, third};
    int length = 0;

    for (int i = 0; i < 12; i++)
    {
        char character = (char) ((words[i / 4] >> ((i % 4) * 8)) & 0xFF);

        if (character == '\0')
        {
            break;
        }

        if (character < ' ' || character > '~')
        {
            character = '?';
        }

        string[length++] = character;
    }

    string[length] = '\0';
}

uint8_t cpu_vendor_from_string(char * vendor_string)
{
    for (uint32_t i = 0; i < CPU_VENDOR_COUNT; i++)
    {
        if (cpu_same_string(vendor_string, cpu_vendors[i].string))
        {
            return cpu_vendors[i].vendor;
        }
    }

    return CPU_VENDOR_UNKNOWN;
}

char * cpu_vendor_name(uint8_t vendor, uint32_t family)
{
    // Centaur made the WinChip (family 5) for IDT, and the later CPUs for VIA
    if (vendor == CPU_VENDOR_CENTAUR && family == 5)
    {
        return "IDT (Centaur)";
    }

    if (vendor >= CPU_VENDOR_NAME_COUNT)
    {
        return cpu_vendor_names[CPU_VENDOR_UNKNOWN];
    }

    return cpu_vendor_names[vendor];
}

char * cpu_model_name(uint8_t vendor, uint32_t family, uint32_t model)
{
    char * family_name = NULL;

    for (uint32_t i = 0; i < CPU_MODEL_COUNT; i++)
    {
        if (cpu_models[i].vendor != vendor || cpu_models[i].family != family)
        {
            continue;
        }

        if (cpu_models[i].model == model)
        {
            return cpu_models[i].name;
        }

        if (cpu_models[i].model == CPU_ANY_MODEL)
        {
            family_name = cpu_models[i].name;
        }
    }

    return family_name;
}

char * cpu_intel_brand_index_name(uint32_t brand_index, uint32_t signature)
{
    // The brand index is used like this only by the Pentium III family
    if (((signature >> 8) & 0x0F) != 6)
    {
        return NULL;
    }

    switch (brand_index & 0xFF)
    {
        case 0x01:
            return "Celeron";
        case 0x02:
        case 0x04:
            return "Pentium III";
        case 0x03:
            // Celerons with this signature have the index of the Xeon
            return ((signature & 0x0FFF3FFF) == 0x6B1) ? "Celeron" : "Pentium III Xeon";
        case 0x06:
            return "Mobile Pentium III-M";
        case 0x07:
            return "Mobile Celeron";
        default:
            return NULL;
    }
}

char * cpu_hypervisor_name(char * hypervisor_string)
{
    for (uint32_t i = 0; i < CPU_HYPERVISOR_COUNT; i++)
    {
        if (cpu_same_string(hypervisor_string, cpu_hypervisors[i].string))
        {
            return cpu_hypervisors[i].name;
        }
    }

    return NULL;
}

void cpu_brand_string(struct cpuid_registers registers[3], char string[49])
{
    int length = 0;
    uint8_t space = 0;

    for (int i = 0; i < 48; i++)
    {
        struct cpuid_registers * part = &registers[i / 16];
        uint32_t words[4] = {part->eax, part->ebx, part->ecx, part->edx};
        char character = (char) ((words[(i % 16) / 4] >> ((i % 4) * 8)) & 0xFF);

        if (character == '\0')
        {
            break;
        }

        if (character == ' ')
        {
            space = 1;
            continue;
        }

        if (character < ' ' || character > '~')
        {
            character = '?';
        }

        // One space between words; none before the first one
        if (space && length > 0)
        {
            string[length++] = ' ';
        }

        space = 0;
        string[length++] = character;
    }

    string[length] = '\0';
}

char * cpu_feature_name(uint8_t word, uint8_t bit)
{
    if (word >= CPU_FEATURES_WORDS || bit >= 32)
    {
        return NULL;
    }

    return cpu_feature_words[word][bit];
}

char * cpu_cr0_bit_name(uint8_t bit)
{
    switch (bit)
    {
        case 0:
            return "PE";    // Protected mode
        case 1:
            return "MP";    // WAIT honours TS
        case 2:
            return "EM";    // FPU instructions fault (no FPU)
        case 3:
            return "TS";    // Task switched
        case 4:
            return "ET";    // 387 interface (386), always set on later CPUs
        case 5:
            return "NE";    // FPU errors as exception 16 (486 and later)
        case 16:
            return "WP";    // Write protection in ring 0 (486 and later)
        case 18:
            return "AM";    // Alignment checks (486 and later)
        case 29:
            return "NW";    // Not write-through (486 and later)
        case 30:
            return "CD";    // Cache disabled (486 and later)
        case 31:
            return "PG";    // Paging
        default:
            return NULL;
    }
}

uint8_t cpu_cache_from_descriptor(uint8_t descriptor, struct cpu_cache * cache)
{
    for (uint32_t i = 0; i < CPU_DESCRIPTOR_COUNT; i++)
    {
        if (cpu_descriptors[i].descriptor == descriptor)
        {
            cache->level = cpu_descriptors[i].level;
            cache->type = cpu_descriptors[i].type;
            cache->ways = cpu_descriptors[i].ways;
            cache->line_size = cpu_descriptors[i].line_size;
            cache->size_kb = cpu_descriptors[i].size_kb;
            return 1;
        }
    }

    return 0;
}

uint8_t cpu_cache_from_leaf_4(struct cpuid_registers * registers, struct cpu_cache * cache)
{
    uint32_t type = registers->eax & 0x1F;

    // 0 means that there are no more caches; others are not known
    if (type < CPU_CACHE_DATA || type > CPU_CACHE_UNIFIED)
    {
        return 0;
    }

    uint32_t ways = (registers->ebx >> 22) + 1;
    uint32_t partitions = ((registers->ebx >> 12) & 0x3FF) + 1;
    uint32_t line_size = (registers->ebx & 0xFFF) + 1;
    uint64_t sets = (uint64_t) registers->ecx + 1;

    cache->level = (registers->eax >> 5) & 0x07;
    cache->type = (uint8_t) type;
    cache->ways = (registers->eax & (1 << 9)) ? CPU_CACHE_FULLY_ASSOCIATIVE : (uint16_t) ways;
    cache->line_size = (uint16_t) line_size;
    cache->size_kb = (uint32_t) (((uint64_t) ways * partitions * line_size * sets) >> 10);
    return 1;
}

uint8_t cpu_cache_from_l1_register(uint32_t value, uint8_t type, struct cpu_cache * cache)
{
    uint32_t size_kb = value >> 24;
    uint32_t ways = (value >> 16) & 0xFF;

    if (size_kb == 0 || ways == 0)
    {
        return 0;
    }

    cache->level = 1;
    cache->type = type;
    cache->ways = (ways == 0xFF) ? CPU_CACHE_FULLY_ASSOCIATIVE : (uint16_t) ways;
    cache->line_size = value & 0xFF;
    cache->size_kb = size_kb;
    return 1;
}

// Returns the ways of the 4-bit associativity field of leaf 0x80000006,
// or 0 if the value does not tell them
static uint16_t cpu_l2_ways(uint32_t field)
{
    switch (field)
    {
        case 0x1:
            return 1;
        case 0x2:
            return 2;
        case 0x4:
            return 4;
        case 0x6:
            return 8;
        case 0x8:
            return 16;
        case 0xA:
            return 32;
        case 0xB:
            return 48;
        case 0xC:
            return 64;
        case 0xD:
            return 96;
        case 0xE:
            return 128;
        case 0xF:
            return CPU_CACHE_FULLY_ASSOCIATIVE;
        default:
            return 0;
    }
}

uint8_t cpu_cache_from_l2_register(uint32_t ecx, struct cpu_cache * cache)
{
    uint32_t size_kb = ecx >> 16;
    uint32_t ways = (ecx >> 12) & 0x0F;

    // An associativity of 0 means that the cache is off
    if (size_kb == 0 || ways == 0)
    {
        return 0;
    }

    cache->level = 2;
    cache->type = CPU_CACHE_UNIFIED;
    cache->ways = cpu_l2_ways(ways);
    cache->line_size = ecx & 0xFF;
    cache->size_kb = size_kb;
    return 1;
}

uint8_t cpu_cache_from_l3_register(uint32_t edx, struct cpu_cache * cache)
{
    // The size is in units of 512 KB
    uint32_t size_kb = (edx >> 18) * 512;
    uint32_t ways = (edx >> 12) & 0x0F;

    if (size_kb == 0 || ways == 0)
    {
        return 0;
    }

    cache->level = 3;
    cache->type = CPU_CACHE_UNIFIED;
    cache->ways = cpu_l2_ways(ways);
    cache->line_size = edx & 0xFF;
    cache->size_kb = size_kb;
    return 1;
}

uint64_t cpu_divide_64(uint64_t dividend, uint32_t divisor)
{
    // Long division in base 2, one bit of the quotient at a time
    uint64_t quotient = 0;
    uint64_t remainder = 0;

    for (int bit = 63; bit >= 0; bit--)
    {
        remainder = (remainder << 1) | ((dividend >> bit) & 1);

        if (remainder >= divisor)
        {
            remainder -= divisor;
            quotient |= (uint64_t) 1 << bit;
        }
    }

    return quotient;
}

uint32_t cpu_speed_khz(uint64_t cycles, uint32_t pit_clocks)
{
    if (pit_clocks == 0)
    {
        return 0;
    }

    // kHz = cycles / (pit_clocks / CPU_PIT_FREQUENCY) / 1000, rounded
    uint64_t numerator = cycles * CPU_PIT_FREQUENCY;
    uint64_t denominator = (uint64_t) pit_clocks * 1000;
    uint64_t khz = cpu_divide_64(numerator + denominator / 2, (uint32_t) denominator);

    return (khz > 0xFFFFFFFF) ? 0xFFFFFFFF : (uint32_t) khz;
}

uint8_t cpu_timing_loop(uint32_t family)
{
    // DIV takes about as long on every 386, and is not slowed down by the
    // fetching of the code from a slow memory. On 486s and later CPUs a
    // dependent ADD takes one clock, whoever made them.
    return (family <= 3) ? CPU_LOOP_DIVIDE : CPU_LOOP_ADD;
}

uint32_t cpu_timing_loop_cycles(uint8_t loop, uint32_t family)
{
    // From the instruction timings of the 386, 486 and Pentium manuals:
    // DIV r32 takes 38, 40 and 41 clocks; ADD r32, r32 2, 1 and 1 clocks.
    // DEC r32 and a taken JNZ add about 11 clocks on a 386, 4 on a 486
    // and 1 on later CPUs, which pair or fuse them.
    if (loop == CPU_LOOP_DIVIDE)
    {
        if (family <= 3)
        {
            return 16 * 38 + 11;
        }

        return (family == 4) ? 16 * 40 + 4 : 16 * 41 + 1;
    }

    if (family <= 3)
    {
        return 64 * 2 + 11;
    }

    return (family == 4) ? 64 + 4 : 64 + 1;
}
