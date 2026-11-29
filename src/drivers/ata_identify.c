/* DESCRIPTION: E93 ATA IDENTIFY Data Decoding Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "ata_identify.h"

#include <stddef.h>

#include "../libc/memory_map.h"

// The longest text that ata_identify_describe() puts together before it
// wraps it, with the NUL
#define TEXT_SIZE      512

// Word 255: the signature in bits 7-0 that says bits 15-8 are a checksum
#define CHECKSUM_SIGNATURE  0xA5

// A feature of words 82-84, and whether the same bit of words 85-87 tells
// that it is enabled (for the other bits, words 85-87 only repeat 82-84)
struct ata_feature
{
    uint8_t word;           // 0, 1 or 2: word 82, 83 or 84
    uint8_t bit;
    boolean has_enable;
    char * name;
};

static const struct ata_feature ata_features[] = {
    { 0, 0, TRUE, "SMART" },
    { 0, 1, TRUE, "Security" },
    { 0, 2, TRUE, "Removable Media" },
    { 0, 3, FALSE, "Power Management" },
    { 0, 4, FALSE, "PACKET" },
    { 0, 5, TRUE, "Write cache" },
    { 0, 6, TRUE, "Look-ahead" },
    { 0, 7, TRUE, "Release interrupt" },
    { 0, 8, TRUE, "SERVICE interrupt" },
    { 0, 9, FALSE, "DEVICE RESET" },
    { 0, 10, FALSE, "Host Protected Area" },
    { 0, 12, FALSE, "WRITE BUFFER" },
    { 0, 13, FALSE, "READ BUFFER" },
    { 0, 14, FALSE, "NOP" },
    { 1, 0, FALSE, "DOWNLOAD MICROCODE" },
    { 1, 1, FALSE, "Queued DMA" },
    { 1, 2, FALSE, "CFA" },
    { 1, 3, TRUE, "Advanced Power Management" },
    { 1, 4, TRUE, "Removable Media Status Notification" },
    { 1, 5, TRUE, "Power-Up In Standby" },
    { 1, 6, FALSE, "SET FEATURES spin-up" },
    { 1, 8, TRUE, "SET MAX security" },
    { 1, 9, TRUE, "Automatic Acoustic Management" },
    { 1, 10, FALSE, "48-bit LBA" },
    { 1, 11, FALSE, "Device Configuration Overlay" },
    { 1, 12, FALSE, "FLUSH CACHE" },
    { 1, 13, FALSE, "FLUSH CACHE EXT" },
    { 2, 0, FALSE, "SMART error log" },
    { 2, 1, FALSE, "SMART self-test" },
    { 2, 2, FALSE, "Media serial number" },
    { 2, 3, FALSE, "Media Card Pass Through" },
    { 2, 4, FALSE, "Streaming" },
    { 2, 5, FALSE, "General Purpose Logging" },
    { 2, 6, FALSE, "WRITE DMA FUA EXT" },
    { 2, 8, FALSE, "World wide name" },
    { 2, 13, FALSE, "IDLE IMMEDIATE with UNLOAD" },
};

#define ATA_FEATURE_COUNT (sizeof(ata_features) / sizeof(ata_features[0]))

// The text helpers keep the NUL inside the buffer of size bytes

static uint16_t text_length(const char * text)
{
    uint16_t length = 0;

    while (text[length] != '\0')
    {
        length++;
    }

    return length;
}

static void text_add(char * text, uint16_t size, const char * more)
{
    uint16_t length = text_length(text);

    while (*more != '\0' && length + 1 < size)
    {
        text[length++] = *more++;
    }

    text[length] = '\0';
}

static void text_add_number(char * text, uint16_t size, uint64_t value)
{
    char number[21];

    ata_format_number(value, number);
    text_add(text, size, number);
}

// Adds ", " before an item of a list when the list has one already, after
// the label of length start
static void text_add_item(char * text, uint16_t size, uint16_t start, const char * item)
{
    if (text_length(text) > start)
    {
        text_add(text, size, ", ");
    }

    text_add(text, size, item);
}

// Divides the value by 10 with 32-bit divisions and returns the remainder
static uint8_t divide_by_10(uint64_t * value)
{
    uint32_t high = (uint32_t) (*value >> 32);
    uint32_t low = (uint32_t) *value;
    uint32_t quotient_high = high / 10;
    uint32_t part = ((high % 10) << 16) | (low >> 16);
    uint32_t quotient_middle = part / 10;

    part = ((part % 10) << 16) | (low & 0xFFFF);

    uint32_t quotient_low = part / 10;

    *value = ((uint64_t) quotient_high << 32) | (quotient_middle << 16) | quotient_low;
    return (uint8_t) (part % 10);
}

void ata_format_number(uint64_t value, char text[21])
{
    char digits[21];
    uint8_t count = 0;

    do
    {
        digits[count++] = (char) ('0' + divide_by_10(&value));
    } while (value != 0);

    for (uint8_t i = 0; i < count; i++)
    {
        text[i] = digits[count - 1 - i];
    }

    text[count] = '\0';
}

void ata_identify_string(const uint16_t * words, uint8_t first, uint8_t count, char * text)
{
    uint16_t length = 0;
    boolean all_ones = TRUE;

    for (uint8_t i = 0; i < count; i++)
    {
        uint16_t word = words[first + i];
        char pair[2] = { (char) (word >> 8), (char) (word & 0xFF) };

        if (word != 0xFFFF)
        {
            all_ones = FALSE;
        }

        for (uint8_t j = 0; j < 2; j++)
        {
            uint8_t character = (uint8_t) pair[j];

            if (character == 0)
            {
                character = ' ';
            }
            else if (character < 0x20 || character > 0x7E)
            {
                character = '?';
            }

            text[length++] = (char) character;
        }
    }

    // Words that are all 0xFFFF are not a string
    if (all_ones)
    {
        length = 0;
    }

    while (length > 0 && text[length - 1] == ' ')
    {
        length--;
    }

    text[length] = '\0';

    uint16_t start = 0;

    while (text[start] == ' ')
    {
        start++;
    }

    for (uint16_t i = 0; i + start <= length; i++)
    {
        text[i] = text[i + start];
    }
}

// Returns whether the word tells something: 0x0000 and 0xFFFF mean that
// it is not reported
static boolean reported(uint16_t word)
{
    return word != 0x0000 && word != 0xFFFF;
}

// Returns the word, or 0 if it is 0xFFFF
static uint16_t word_or_zero(uint16_t word)
{
    return (word == 0xFFFF) ? 0 : word;
}

// Words 83, 84, 87, 106 and 209 are valid when bits 15-14 are 01b
static boolean signature_01(uint16_t word)
{
    return (word & 0xC000) == 0x4000;
}

static void decode_capacity(const uint16_t words[ATA_IDENTIFY_WORDS], struct ata_identity * identity)
{
    // The default geometry: at most 16 heads and 63 sectors per track
    if (reported(words[1]) && words[3] >= 1 && words[3] <= 16 && words[6] >= 1 && words[6] <= 63)
    {
        identity->chs = TRUE;
        identity->cylinders = words[1];
        identity->heads = words[3];
        identity->sectors_per_track = words[6];
    }

    uint16_t word_53 = word_or_zero(words[53]);

    if ((word_53 & 0x0001) && reported(words[54]) && words[55] >= 1 && words[55] <= 16 && words[56] >= 1
        && words[56] <= 63)
    {
        identity->current_chs = TRUE;
        identity->current_cylinders = words[54];
        identity->current_heads = words[55];
        identity->current_sectors_per_track = words[56];
        // Words 57-58 should be the product; it is counted here, so that a
        // wrong value is not shown
        identity->current_chs_sectors = (uint32_t) words[54] * words[55] * words[56];
    }

    uint16_t word_49 = word_or_zero(words[49]);

    identity->lba = (word_49 & 0x0200) != 0;

    if (identity->lba)
    {
        uint32_t sectors = (uint32_t) words[60] | ((uint32_t) words[61] << 16);

        // 28 bits can address 0FFFFFFFh sectors at most
        if (sectors <= 0x0FFFFFFF)
        {
            identity->lba28_sectors = sectors;
        }
    }

    if (identity->supported_valid[1] && (identity->supported[1] & 0x0400))
    {
        identity->lba48 = TRUE;
        identity->lba48_enabled = identity->enabled_valid[1] && (identity->enabled[1] & 0x0400);

        uint64_t sectors = (uint64_t) words[100] | ((uint64_t) words[101] << 16) | ((uint64_t) words[102] << 32)
                           | ((uint64_t) words[103] << 48);

        if (sectors < (1ULL << 48))
        {
            identity->lba48_sectors = sectors;
        }
    }

    if (identity->lba48_sectors != 0)
    {
        identity->sectors = identity->lba48_sectors;
    }
    else if (identity->lba28_sectors != 0)
    {
        identity->sectors = identity->lba28_sectors;
    }
    else if (identity->current_chs)
    {
        identity->sectors = identity->current_chs_sectors;
    }
    else if (identity->chs)
    {
        identity->sectors = (uint32_t) identity->cylinders * identity->heads * identity->sectors_per_track;
    }

    // The sector sizes (word 106), 512 bytes if not reported
    identity->logical_sector_size = 512;
    identity->physical_sector_size = 512;

    if (signature_01(words[106]))
    {
        if (words[106] & 0x1000)
        {
            // Words 117-118: the logical sector size in words
            uint32_t size = 2 * ((uint32_t) words[117] | ((uint32_t) words[118] << 16));

            if (size >= 512 && size <= 0x100000)
            {
                identity->logical_sector_size = size;
            }
        }

        identity->physical_sector_size = identity->logical_sector_size;

        if (words[106] & 0x2000)
        {
            identity->physical_sector_size <<= (words[106] & 0x000F);
        }

        if (signature_01(words[209]))
        {
            identity->alignment_valid = TRUE;
            identity->alignment = words[209] & 0x3FFF;
        }
    }

    identity->bytes = identity->sectors * identity->logical_sector_size;
}

static void decode_modes(const uint16_t words[ATA_IDENTIFY_WORDS], struct ata_identity * identity)
{
    uint16_t word_49 = word_or_zero(words[49]);
    uint16_t word_53 = word_or_zero(words[53]);

    identity->dma = (word_49 & 0x0100) != 0;
    identity->iordy = (word_49 & 0x0800) != 0;
    identity->iordy_can_disable = (word_49 & 0x0400) != 0;

    // Word 51 bits 15-8: the PIO mode of the first standards (0 to 2)
    if (words[51] != 0xFFFF && (words[51] >> 8) <= 2)
    {
        identity->pio_max = (uint8_t) (words[51] >> 8);
    }

    // Word 64 (valid by word 53 bit 1): bit 0 for PIO 3, bit 1 for PIO 4
    if (word_53 & 0x0002)
    {
        uint16_t word_64 = word_or_zero(words[64]);

        if (word_64 & 0x0002)
        {
            identity->pio_max = 4;
        }
        else if (word_64 & 0x0001)
        {
            identity->pio_max = 3;
        }

        if (reported(words[68]))
        {
            identity->pio_cycle_iordy = words[68];
        }
    }

    if (words[63] != 0xFFFF)
    {
        identity->mwdma_supported = (uint8_t) (words[63] & 0x07);
        identity->mwdma_selected = (uint8_t) ((words[63] >> 8) & 0x07);
    }

    if ((word_53 & 0x0004) && words[88] != 0xFFFF)
    {
        identity->udma_valid = TRUE;
        identity->udma_supported = (uint8_t) (words[88] & 0x7F);
        identity->udma_selected = (uint8_t) ((words[88] >> 8) & 0x7F);
    }
}

static void decode_features(const uint16_t words[ATA_IDENTIFY_WORDS], struct ata_identity * identity)
{
    // Word 82 has no validity bits
    identity->supported_valid[0] = reported(words[82]);
    identity->supported_valid[1] = signature_01(words[83]);
    identity->supported_valid[2] = signature_01(words[84]);
    identity->enabled_valid[0] = identity->supported_valid[0] && words[85] != 0xFFFF;
    identity->enabled_valid[1] = identity->supported_valid[1] && words[86] != 0xFFFF;
    identity->enabled_valid[2] = signature_01(words[87]);

    for (uint8_t i = 0; i < ATA_FEATURE_WORDS; i++)
    {
        if (identity->supported_valid[i])
        {
            identity->supported[i] = words[82 + i];
        }

        if (identity->enabled_valid[i])
        {
            identity->enabled[i] = words[85 + i];
        }
    }

    // Word 76 bit 0 is 0 in the SATA capabilities
    if (reported(words[76]) && !(words[76] & 0x0001))
    {
        identity->sata_capabilities = words[76];

        if (words[77] != 0xFFFF)
        {
            identity->sata_speed = (uint8_t) ((words[77] >> 1) & 0x07);
        }
    }

    // Word 75: the queue depth less one, for queued DMA or NCQ
    boolean queued = (identity->supported[1] & 0x0002) || (identity->sata_capabilities & 0x0100);

    if (queued && words[75] != 0xFFFF)
    {
        identity->queue_depth = (uint8_t) ((words[75] & 0x1F) + 1);
    }

    if (words[128] != 0xFFFF && (words[128] & 0x0001))
    {
        identity->security = words[128];
    }

    // Word 217: 1 is a device that does not rotate, 0401h-FFFEh the rpm
    if (words[217] == 0x0001 || (words[217] >= 0x0401 && words[217] <= 0xFFFE))
    {
        identity->rotation_rate = words[217];
    }

    identity->trim = words[169] != 0xFFFF && (words[169] & 0x0001);

    if (identity->supported_valid[2] && (identity->supported[2] & 0x0100))
    {
        uint64_t wwn = ((uint64_t) words[108] << 48) | ((uint64_t) words[109] << 32) | ((uint64_t) words[110] << 16)
                       | words[111];

        if (wwn != 0 && wwn != 0xFFFFFFFFFFFFFFFFULL)
        {
            identity->wwn_valid = TRUE;
            identity->wwn = wwn;
        }
    }
}

static void decode_general(uint16_t word, struct ata_identity * identity)
{
    identity->general = word;

    if (word == ATA_COMPACT_FLASH_SIGNATURE)
    {
        identity->compact_flash = TRUE;
        identity->removable = TRUE;
        return;
    }

    if (identity->packet)
    {
        // Bits 15-14 are 10b for an ATAPI device
        if ((word & 0xC000) != 0x8000)
        {
            return;
        }

        identity->packet_valid = TRUE;
        identity->packet_type = (uint8_t) ((word >> 8) & 0x1F);
        identity->drq_timing = (uint8_t) ((word >> 5) & 0x03);

        if ((word & 0x0003) == 0)
        {
            identity->packet_size = 12;
        }
        else if ((word & 0x0003) == 1)
        {
            identity->packet_size = 16;
        }
    }
    else if (word & 0x8000)
    {
        // Bit 15 is 0 for an ATA device
        return;
    }

    identity->removable = (word & 0x0080) != 0;
    identity->incomplete = (word & 0x0004) != 0;
}

void ata_identify_decode(const uint16_t words[ATA_IDENTIFY_WORDS], boolean packet, struct ata_identity * identity)
{
    uint8_t * bytes = (uint8_t *) identity;

    for (uint32_t i = 0; i < sizeof(*identity); i++)
    {
        bytes[i] = 0;
    }

    identity->packet = packet;

    boolean all_zero = TRUE;
    boolean all_ones = TRUE;
    uint8_t sum = 0;

    for (uint16_t i = 0; i < ATA_IDENTIFY_WORDS; i++)
    {
        all_zero = all_zero && words[i] == 0x0000;
        all_ones = all_ones && words[i] == 0xFFFF;
        sum = (uint8_t) (sum + (words[i] & 0xFF) + (words[i] >> 8));
    }

    if (all_zero)
    {
        identity->status = ATA_IDENTIFY_ALL_ZERO;
        return;
    }

    if (all_ones)
    {
        identity->status = ATA_IDENTIFY_ALL_ONES;
        return;
    }

    // With the signature, the sum of the 512 bytes is 0 (modulo 256)
    if ((words[255] & 0xFF) == CHECKSUM_SIGNATURE)
    {
        if (sum != 0)
        {
            identity->status = ATA_IDENTIFY_BAD_CHECKSUM;
            return;
        }

        identity->checksum = TRUE;
    }

    identity->status = ATA_IDENTIFY_OK;

    decode_general(words[0], identity);
    ata_identify_string(words, 10, 10, identity->serial);
    ata_identify_string(words, 23, 4, identity->firmware);
    ata_identify_string(words, 27, 20, identity->model);

    if (reported(words[80]))
    {
        // Bits 0 and 15 are reserved
        identity->major_version = words[80] & 0x7FFE;
    }

    decode_features(words, identity);
    decode_modes(words, identity);

    if (!packet)
    {
        decode_capacity(words, identity);

        if (words[47] != 0xFFFF)
        {
            identity->multiple_max = (uint8_t) (words[47] & 0xFF);
        }

        if (words[59] != 0xFFFF && (words[59] & 0x0100))
        {
            identity->multiple_valid = TRUE;
            identity->multiple_current = (uint8_t) (words[59] & 0xFF);
        }
    }
}

char * ata_identify_status_text(uint8_t status)
{
    switch (status)
    {
        case ATA_IDENTIFY_ALL_ZERO:
            return "none (all words are 0)";
        case ATA_IDENTIFY_ALL_ONES:
            return "none (all words are FFFFh)";
        case ATA_IDENTIFY_BAD_CHECKSUM:
            return "bad checksum, not used";
        default:
            return NULL;
    }
}

char * ata_packet_type_name(uint8_t type)
{
    switch (type)
    {
        case ATA_PACKET_DIRECT_ACCESS:
            return "direct-access device";
        case ATA_PACKET_SEQUENTIAL:
            return "tape drive";
        case 0x04:
            return "write-once device";
        case ATA_PACKET_CD_ROM:
            return "CD-ROM drive";
        case ATA_PACKET_OPTICAL:
            return "optical memory device";
        case ATA_PACKET_UNKNOWN:
            return "device of unknown type";
        default:
            return "device";
    }
}

char * ata_identify_kind(struct ata_identity * identity)
{
    if (identity->packet)
    {
        if (identity->status != ATA_IDENTIFY_OK || !identity->packet_valid)
        {
            return "ATAPI device";
        }

        switch (identity->packet_type)
        {
            case ATA_PACKET_DIRECT_ACCESS:
                return "ATAPI direct-access device";
            case ATA_PACKET_SEQUENTIAL:
                return "ATAPI tape drive";
            case ATA_PACKET_CD_ROM:
                return "ATAPI CD-ROM drive";
            case ATA_PACKET_OPTICAL:
                return "ATAPI optical drive";
            default:
                return "ATAPI device";
        }
    }

    if (identity->status != ATA_IDENTIFY_OK)
    {
        return "ATA device";
    }

    if (identity->compact_flash)
    {
        return "CompactFlash card";
    }

    return identity->removable ? "ATA removable media device" : "ATA disk";
}

char * ata_major_version_name(uint8_t bit)
{
    static char * names[] = {
        NULL, "ATA-1", "ATA-2", "ATA-3", "ATA/ATAPI-4", "ATA/ATAPI-5", "ATA/ATAPI-6", "ATA/ATAPI-7",
        "ATA8-ACS", "ACS-2", "ACS-3", "ACS-4", "ACS-5"
    };

    if (bit >= sizeof(names) / sizeof(names[0]))
    {
        return NULL;
    }

    return names[bit];
}

void ata_format_capacity(struct ata_identity * identity, char text[48])
{
    text[0] = '\0';

    if (identity->status != ATA_IDENTIFY_OK || identity->packet || identity->sectors == 0)
    {
        text_add(text, 48, "unknown");
        return;
    }

    char size[16];

    memory_format_size(identity->bytes, size);
    text_add_number(text, 48, identity->sectors);
    text_add(text, 48, (identity->sectors == 1) ? " sector, " : " sectors, ");
    text_add(text, 48, size);
}

boolean ata_write_wrapped(char * text, ata_line_writer write, void * context)
{
    char line[ATA_LINE_SIZE];
    uint16_t length = 2;
    uint16_t i = 0;
    boolean words_on_line = FALSE;

    line[0] = ' ';
    line[1] = ' ';

    while (text[i] != '\0')
    {
        if (text[i] == ' ')
        {
            i++;
            continue;
        }

        uint16_t word = 0;

        while (text[i + word] != '\0' && text[i + word] != ' ')
        {
            word++;
        }

        // A word that does not fit goes to the next line, unless the line
        // has nothing else or the word would not fit on any line
        if (words_on_line && length + 1 + word > ATA_LINE_WIDTH && word <= ATA_LINE_WIDTH - 4)
        {
            line[length] = '\0';

            if (!write(context, line))
            {
                return FALSE;
            }

            length = 4;
            line[0] = line[1] = line[2] = line[3] = ' ';
            words_on_line = FALSE;
        }

        if (words_on_line)
        {
            line[length++] = ' ';
        }

        for (uint16_t j = 0; j < word; j++)
        {
            if (length == ATA_LINE_WIDTH)
            {
                line[length] = '\0';

                if (!write(context, line))
                {
                    return FALSE;
                }

                length = 4;
                line[0] = line[1] = line[2] = line[3] = ' ';
            }

            line[length++] = text[i + j];
        }

        words_on_line = TRUE;
        i = (uint16_t) (i + word);
    }

    line[length] = '\0';
    return write(context, line);
}

// Adds the modes of the bits (bit n: mode n), such as "0-4" or "0, 2"
static void add_modes(char * text, uint16_t size, uint8_t bits)
{
    uint8_t lowest = 8;
    uint8_t highest = 0;

    for (uint8_t i = 0; i < 8; i++)
    {
        if (bits & (1 << i))
        {
            if (lowest == 8)
            {
                lowest = i;
            }

            highest = i;
        }
    }

    uint8_t span = (uint8_t) (((1 << (highest + 1)) - 1) & ~((1 << lowest) - 1));

    if (span == bits && highest > lowest)
    {
        text_add_number(text, size, lowest);
        text_add(text, size, "-");
        text_add_number(text, size, highest);
        return;
    }

    boolean first = TRUE;

    for (uint8_t i = 0; i < 8; i++)
    {
        if (bits & (1 << i))
        {
            if (!first)
            {
                text_add(text, size, ", ");
            }

            text_add_number(text, size, i);
            first = FALSE;
        }
    }
}

// Returns the mode of a selected mode field with exactly one bit set, or
// -1 when it has none or more (which is not valid)
static int8_t selected_mode(uint8_t bits)
{
    int8_t mode = -1;

    for (uint8_t i = 0; i < 8; i++)
    {
        if (bits & (1 << i))
        {
            if (mode >= 0)
            {
                return -1;
            }

            mode = (int8_t) i;
        }
    }

    return mode;
}

// Adds "modes 0-2, mode 2 selected", or "not supported"
static void add_dma_modes(char * text, uint16_t size, uint8_t supported, uint8_t selected)
{
    if (supported == 0)
    {
        text_add(text, size, "not supported");
        return;
    }

    text_add(text, size, (supported & (supported - 1)) ? "modes " : "mode ");
    add_modes(text, size, supported);

    int8_t mode = selected_mode(selected);

    if (mode >= 0 && (supported & (1 << mode)))
    {
        text_add(text, size, ", mode ");
        text_add_number(text, size, (uint8_t) mode);
        text_add(text, size, " selected");
    }
    else if (selected == 0)
    {
        text_add(text, size, ", none selected");
    }
}

static void add_chs(char * text, uint16_t size, uint16_t cylinders, uint16_t heads, uint16_t sectors)
{
    text_add_number(text, size, cylinders);
    text_add(text, size, "/");
    text_add_number(text, size, heads);
    text_add(text, size, "/");
    text_add_number(text, size, sectors);
}

static void add_size(char * text, uint16_t size, uint32_t bytes)
{
    text_add_number(text, size, bytes);
    text_add(text, size, " bytes");
}

static void add_speed(char * text, uint16_t size, uint8_t generation)
{
    static char * speeds[] = { "1.5 Gb/s", "3.0 Gb/s", "6.0 Gb/s" };

    if (generation >= 1 && generation <= 3)
    {
        text_add(text, size, speeds[generation - 1]);
    }
}

// The helpers below each put one line together in text and write it

static boolean write_line(char * text, ata_line_writer write, void * context)
{
    return ata_write_wrapped(text, write, context);
}

static boolean describe_strings(struct ata_identity * identity, char * text, ata_line_writer write,
                                void * context)
{
    static char * labels[] = { "Model: ", "Serial number: ", "Firmware revision: " };
    char * values[] = { identity->model, identity->serial, identity->firmware };

    for (uint8_t i = 0; i < 3; i++)
    {
        text[0] = '\0';
        text_add(text, TEXT_SIZE, labels[i]);
        text_add(text, TEXT_SIZE, (values[i][0] != '\0') ? values[i] : "not reported");

        if (!write_line(text, write, context))
        {
            return FALSE;
        }
    }

    return TRUE;
}

static boolean describe_packet(struct ata_identity * identity, char * text, ata_line_writer write, void * context)
{
    static char * drq_timings[] = { "DRQ within 3 ms", "DRQ with an interrupt", "DRQ within 50 us", NULL };


    text[0] = '\0';
    text_add(text, TEXT_SIZE, "Packet device: ");

    if (!identity->packet_valid)
    {
        text_add(text, TEXT_SIZE, "word 0 does not describe it");
        return write_line(text, write, context);
    }

    uint16_t start = text_length(text);

    text_add(text, TEXT_SIZE, ata_packet_type_name(identity->packet_type));

    if (identity->packet_type != ATA_PACKET_DIRECT_ACCESS && identity->packet_type != ATA_PACKET_SEQUENTIAL
        && identity->packet_type != 0x04 && identity->packet_type != ATA_PACKET_CD_ROM
        && identity->packet_type != ATA_PACKET_OPTICAL && identity->packet_type != ATA_PACKET_UNKNOWN)
    {
        text_add(text, TEXT_SIZE, " type ");
        text_add_number(text, TEXT_SIZE, identity->packet_type);
    }

    if (identity->packet_size != 0)
    {
        text_add_item(text, TEXT_SIZE, start, (identity->packet_size == 12) ? "12-byte packets" : "16-byte packets");
    }

    if (identity->removable)
    {
        text_add_item(text, TEXT_SIZE, start, "removable media");
    }

    if (!write_line(text, write, context))
    {
        return FALSE;
    }

    if (drq_timings[identity->drq_timing] == NULL)
    {
        return TRUE;
    }

    text[0] = '\0';
    text_add(text, TEXT_SIZE, "After PACKET: ");
    text_add(text, TEXT_SIZE, drq_timings[identity->drq_timing]);
    return write_line(text, write, context);
}

static boolean describe_capacity(struct ata_identity * identity, char * text, ata_line_writer write,
                                 void * context)
{
    char capacity[48];

    ata_format_capacity(identity, capacity);
    text[0] = '\0';
    text_add(text, TEXT_SIZE, "Capacity: ");
    text_add(text, TEXT_SIZE, capacity);

    if (identity->removable)
    {
        text_add(text, TEXT_SIZE, " (removable media)");
    }

    if (!write_line(text, write, context))
    {
        return FALSE;
    }

    text[0] = '\0';
    text_add(text, TEXT_SIZE, "LBA: ");

    if (!identity->lba)
    {
        text_add(text, TEXT_SIZE, "not supported");
    }
    else
    {
        if (identity->lba48)
        {
            text_add(text, TEXT_SIZE, "48-bit, ");
            text_add_number(text, TEXT_SIZE, identity->lba48_sectors);
            text_add(text, TEXT_SIZE, " sectors; ");
        }

        text_add(text, TEXT_SIZE, "28-bit, ");
        text_add_number(text, TEXT_SIZE, identity->lba28_sectors);
        text_add(text, TEXT_SIZE, " sectors");
    }

    if (!write_line(text, write, context))
    {
        return FALSE;
    }

    text[0] = '\0';
    text_add(text, TEXT_SIZE, "CHS: ");

    if (identity->chs)
    {
        add_chs(text, TEXT_SIZE, identity->cylinders, identity->heads, identity->sectors_per_track);
        text_add(text, TEXT_SIZE, " (default)");
    }

    if (identity->current_chs)
    {
        if (identity->chs)
        {
            text_add(text, TEXT_SIZE, ", ");
        }

        add_chs(text, TEXT_SIZE, identity->current_cylinders, identity->current_heads,
                identity->current_sectors_per_track);
        text_add(text, TEXT_SIZE, " (current, ");
        text_add_number(text, TEXT_SIZE, identity->current_chs_sectors);
        text_add(text, TEXT_SIZE, " sectors)");
    }

    if (!identity->chs && !identity->current_chs)
    {
        text_add(text, TEXT_SIZE, "not reported");
    }

    if (!write_line(text, write, context))
    {
        return FALSE;
    }

    text[0] = '\0';
    text_add(text, TEXT_SIZE, "Sector size: ");
    add_size(text, TEXT_SIZE, identity->logical_sector_size);
    text_add(text, TEXT_SIZE, " logical, ");
    add_size(text, TEXT_SIZE, identity->physical_sector_size);
    text_add(text, TEXT_SIZE, " physical");

    if (identity->alignment_valid && identity->alignment != 0)
    {
        text_add(text, TEXT_SIZE, "; logical sector 0 is at ");
        text_add_number(text, TEXT_SIZE, identity->alignment);
        text_add(text, TEXT_SIZE, " in the first physical sector");
    }

    return write_line(text, write, context);
}

static boolean describe_standards(struct ata_identity * identity, char * text, ata_line_writer write,
                                  void * context)
{
    text[0] = '\0';
    text_add(text, TEXT_SIZE, "Standards: ");

    uint16_t start = text_length(text);
    uint8_t bit = 1;

    // A run of three or more standards is shown as "first to last"
    while (bit < 15)
    {
        if (!(identity->major_version & (1 << bit)))
        {
            bit++;
            continue;
        }

        uint8_t last = bit;

        while (last + 1 < 15 && (identity->major_version & (1 << (last + 1)))
               && ata_major_version_name((uint8_t) (last + 1)) != NULL)
        {
            last++;
        }

        char * name = ata_major_version_name(bit);

        if (name == NULL)
        {
            char later[24] = "major version bit ";

            text_add_number(later, sizeof(later), bit);
            text_add_item(text, TEXT_SIZE, start, later);
            bit++;
            continue;
        }

        if (last >= bit + 2)
        {
            text_add_item(text, TEXT_SIZE, start, name);
            text_add(text, TEXT_SIZE, " to ");
            text_add(text, TEXT_SIZE, ata_major_version_name(last));
            bit = (uint8_t) (last + 1);
            continue;
        }

        text_add_item(text, TEXT_SIZE, start, name);
        bit++;
    }

    if (text_length(text) == start)
    {
        text_add(text, TEXT_SIZE, "not reported");
    }

    return write_line(text, write, context);
}

static boolean describe_modes(struct ata_identity * identity, char * text, ata_line_writer write, void * context)
{
    text[0] = '\0';
    text_add(text, TEXT_SIZE, "PIO: ");
    text_add(text, TEXT_SIZE, (identity->pio_max > 0) ? "modes 0-" : "mode ");
    text_add_number(text, TEXT_SIZE, identity->pio_max);

    if (identity->iordy)
    {
        text_add(text, TEXT_SIZE, identity->iordy_can_disable ? ", IORDY (can be turned off)" : ", IORDY");
    }

    if (identity->iordy && identity->pio_cycle_iordy != 0)
    {
        text_add(text, TEXT_SIZE, ", ");
        text_add_number(text, TEXT_SIZE, identity->pio_cycle_iordy);
        text_add(text, TEXT_SIZE, " ns cycle with IORDY");
    }

    if (!write_line(text, write, context))
    {
        return FALSE;
    }

    text[0] = '\0';
    text_add(text, TEXT_SIZE, "Multiword DMA: ");

    // Without DMA in word 49, the modes of word 63 do not count
    add_dma_modes(text, TEXT_SIZE, identity->dma ? identity->mwdma_supported : 0, identity->mwdma_selected);

    if (!write_line(text, write, context))
    {
        return FALSE;
    }

    text[0] = '\0';
    text_add(text, TEXT_SIZE, "Ultra DMA: ");

    if (identity->udma_valid)
    {
        add_dma_modes(text, TEXT_SIZE, identity->dma ? identity->udma_supported : 0, identity->udma_selected);
    }
    else
    {
        text_add(text, TEXT_SIZE, "not reported");
    }

    if (!write_line(text, write, context))
    {
        return FALSE;
    }

    if (!identity->packet)
    {
        text[0] = '\0';
        text_add(text, TEXT_SIZE, "Multiple sectors: ");

        if (identity->multiple_max == 0)
        {
            text_add(text, TEXT_SIZE, "not supported");
        }
        else
        {
            text_add(text, TEXT_SIZE, "up to ");
            text_add_number(text, TEXT_SIZE, identity->multiple_max);
            text_add(text, TEXT_SIZE, " a block");

            if (identity->multiple_valid)
            {
                text_add(text, TEXT_SIZE, ", set to ");
                text_add_number(text, TEXT_SIZE, identity->multiple_current);
            }
        }

        if (!write_line(text, write, context))
        {
            return FALSE;
        }
    }

    if (identity->queue_depth != 0)
    {
        text[0] = '\0';
        text_add(text, TEXT_SIZE, "Queue depth: ");
        text_add_number(text, TEXT_SIZE, identity->queue_depth);

        if (!write_line(text, write, context))
        {
            return FALSE;
        }
    }

    return TRUE;
}

static boolean describe_media(struct ata_identity * identity, char * text, ata_line_writer write, void * context)
{
    if (identity->rotation_rate != 0)
    {
        text[0] = '\0';
        text_add(text, TEXT_SIZE, "Rotation: ");

        if (identity->rotation_rate == 1)
        {
            text_add(text, TEXT_SIZE, "none (solid state)");
        }
        else
        {
            text_add_number(text, TEXT_SIZE, identity->rotation_rate);
            text_add(text, TEXT_SIZE, " rpm");
        }

        if (!write_line(text, write, context))
        {
            return FALSE;
        }
    }

    if (identity->trim)
    {
        text[0] = '\0';
        text_add(text, TEXT_SIZE, "TRIM: supported");

        if (!write_line(text, write, context))
        {
            return FALSE;
        }
    }

    if (identity->sata_capabilities != 0)
    {
        text[0] = '\0';
        text_add(text, TEXT_SIZE, "SATA: ");

        uint16_t start = text_length(text);

        for (uint8_t generation = 1; generation <= 3; generation++)
        {
            if (identity->sata_capabilities & (1 << generation))
            {
                if (text_length(text) > start)
                {
                    text_add(text, TEXT_SIZE, ", ");
                }

                add_speed(text, TEXT_SIZE, generation);
            }
        }

        if (identity->sata_capabilities & 0x0100)
        {
            text_add_item(text, TEXT_SIZE, start, "NCQ");
        }

        if (identity->sata_speed >= 1 && identity->sata_speed <= 3)
        {
            text_add_item(text, TEXT_SIZE, start, "now ");
            add_speed(text, TEXT_SIZE, identity->sata_speed);
        }

        if (text_length(text) == start)
        {
            text_add(text, TEXT_SIZE, "no speeds reported");
        }

        if (!write_line(text, write, context))
        {
            return FALSE;
        }
    }

    if (identity->security != 0)
    {
        text[0] = '\0';
        text_add(text, TEXT_SIZE, "Security: ");
        text_add(text, TEXT_SIZE, (identity->security & 0x0002) ? "enabled" : "not enabled");

        if (identity->security & 0x0004)
        {
            text_add(text, TEXT_SIZE, ", locked");
        }

        if (identity->security & 0x0008)
        {
            text_add(text, TEXT_SIZE, ", frozen");
        }

        if (identity->security & 0x0010)
        {
            text_add(text, TEXT_SIZE, ", no password attempts left");
        }

        if (!write_line(text, write, context))
        {
            return FALSE;
        }
    }

    if (identity->wwn_valid)
    {
        char hex[19];

        memory_format_hex(identity->wwn, 16, hex);
        text[0] = '\0';
        text_add(text, TEXT_SIZE, "World wide name: ");
        text_add(text, TEXT_SIZE, hex + 2);

        if (!write_line(text, write, context))
        {
            return FALSE;
        }
    }

    return TRUE;
}

static boolean describe_features(struct ata_identity * identity, char * text, ata_line_writer write,
                                 void * context)
{
    text[0] = '\0';
    text_add(text, TEXT_SIZE, "Features: ");

    uint16_t start = text_length(text);
    boolean any_valid = identity->supported_valid[0] || identity->supported_valid[1] || identity->supported_valid[2];

    for (uint8_t i = 0; i < ATA_FEATURE_COUNT; i++)
    {
        const struct ata_feature * feature = &ata_features[i];

        if (identity->supported[feature->word] & (1 << feature->bit))
        {
            text_add_item(text, TEXT_SIZE, start, feature->name);
        }
    }

    if (text_length(text) == start)
    {
        text_add(text, TEXT_SIZE, any_valid ? "none" : "not reported");
    }

    if (!write_line(text, write, context))
    {
        return FALSE;
    }

    // The features that can be turned on and off and are off
    text[0] = '\0';
    text_add(text, TEXT_SIZE, "Not enabled: ");
    start = text_length(text);

    for (uint8_t i = 0; i < ATA_FEATURE_COUNT; i++)
    {
        const struct ata_feature * feature = &ata_features[i];
        uint16_t bit = (uint16_t) (1 << feature->bit);

        if (feature->has_enable && (identity->supported[feature->word] & bit) && identity->enabled_valid[feature->word]
            && !(identity->enabled[feature->word] & bit))
        {
            text_add_item(text, TEXT_SIZE, start, feature->name);
        }
    }

    if (text_length(text) > start && !write_line(text, write, context))
    {
        return FALSE;
    }

    return TRUE;
}

boolean ata_identify_describe(struct ata_identity * identity, ata_line_writer write, void * context)
{
    char text[TEXT_SIZE];

    if (identity->status != ATA_IDENTIFY_OK)
    {
        text[0] = '\0';
        text_add(text, TEXT_SIZE, "IDENTIFY data: ");
        text_add(text, TEXT_SIZE, ata_identify_status_text(identity->status));
        return write_line(text, write, context);
    }

    if (!describe_strings(identity, text, write, context))
    {
        return FALSE;
    }

    if (identity->packet ? !describe_packet(identity, text, write, context)
                         : !describe_capacity(identity, text, write, context))
    {
        return FALSE;
    }

    if (!describe_standards(identity, text, write, context) || !describe_modes(identity, text, write, context)
        || !describe_media(identity, text, write, context) || !describe_features(identity, text, write, context))
    {
        return FALSE;
    }

    text[0] = '\0';
    text_add(text, TEXT_SIZE, "IDENTIFY data: ");
    text_add(text, TEXT_SIZE, identity->checksum ? "checksum correct" : "no checksum");

    if (identity->incomplete)
    {
        text_add(text, TEXT_SIZE, ", incomplete (the device says so)");
    }

    return write_line(text, write, context);
}
