/* DESCRIPTION: E93 C Library Audio Functions Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "audio_libc.h"

#include "../cpu/timer.h"
#include "../drivers/isa_decode.h"
#include "../drivers/sb16.h"
#include "../kernel/command_service.h"
#include "io.h"
#include "pager.h"
#include "sound.h"
#include "string.h"
#include "switches.h"

#include <stddef.h>

// The switches of AUDIODEVS, in the order of switches_parse()
#define AUDIODEVS_SWITCH_V  0x01

#define LINE_SIZE           96

// Milliseconds in timer ticks, rounded up
#define TICKS(ms)           (((ms) * TIMER_FREQUENCY + 999) / 1000)

// The test of the PC speaker: a C major scale, each note this long
static const uint16_t scale[8] = { 523, 587, 659, 698, 784, 880, 988, 1047 };
#define NOTE_MS             150

// The tests of the Sound Blaster: a tone of each sample size that it has
// (16-bit samples from the Sound Blaster 16 on), with a pause between them
#define TONE_RATE           22050
#define TONE_MS             1000
#define TONE_AMPLITUDE      16384
#define TONE_PAUSE_MS       300

struct tone_test
{
    uint8_t bits;
    uint16_t frequency;
};

static const struct tone_test tone_tests[2] = { { 8, 440 }, { 16, 880 } };

static void append_number(char * text, uint32_t value)
{
    char number[12];

    int_to_ascii((int32_t) value, number);
    strcat(text, number);
}

// Such as "220h"
static void append_port(char * text, uint16_t port)
{
    char hex[9];

    isa_format_hex(port, 3, hex);
    strcat(text, hex);
    strcat(text, "h");
}

// Such as "4.05"
static void append_version(char * text, uint8_t major, uint8_t minor)
{
    append_number(text, major);
    strcat(text, (minor < 10) ? ".0" : ".");
    append_number(text, minor);
}

// The left and the right volume of a pair of mixer registers, such as
// "master 75%/75%"
static void append_volumes(char * text, char * name, uint8_t left_register, uint8_t bits)
{
    strcat(text, name);
    strcat(text, " ");
    append_number(text, sb16_volume_percent(sb16_mixer_read(left_register), bits));
    strcat(text, "%/");
    append_number(text, sb16_volume_percent(sb16_mixer_read((uint8_t) (left_register + 1)), bits));
    strcat(text, "%");
}

static boolean list_speaker(boolean verbose)
{
    if (!pager_println("PC speaker (driver: speaker)", INPUT_COLOR) ||
        !pager_println("  PIT channel 2 (ports 42h and 43h) and port 61h", OUTPUT_COLOR))
    {
        return FALSE;
    }

    return !verbose || pager_println("  Square waves of 20 to 20000 Hz, one at a time", OUTPUT_COLOR);
}

// The mixer of the Sound Blaster Pro, for AUDIODEVS /V: the left volume
// in bits 7-5 and the right one in bits 3-1 of a register
static void append_pro_volumes(char * text, char * name, uint8_t reg)
{
    uint8_t value = sb16_mixer_read(reg);

    strcat(text, name);
    strcat(text, " ");
    append_number(text, sb16_volume_percent(value, 3));
    strcat(text, "%/");
    append_number(text, sb16_volume_percent((uint8_t) (value << 4), 3));
    strcat(text, "%");
}

static boolean list_pro_mixer(void)
{
    char text[LINE_SIZE] = "    ";

    append_pro_volumes(text, "Master", 0x22);
    append_pro_volumes(text, ", voice", 0x04);
    append_pro_volumes(text, ", FM", 0x26);

    if (!pager_println("  Mixer volumes (left/right):", OUTPUT_COLOR) || !pager_println(text, OUTPUT_COLOR))
    {
        return FALSE;
    }

    // The microphone has 2 bits, bits 2-1
    text[4] = '\0';
    append_pro_volumes(text, "CD", 0x28);
    append_pro_volumes(text, ", line", 0x2E);
    strcat(text, ", microphone ");
    append_number(text, sb16_volume_percent((uint8_t) (sb16_mixer_read(0x0A) << 5), 2));
    strcat(text, "%");
    return pager_println(text, OUTPUT_COLOR);
}

// The mixer of the Sound Blaster 16, for AUDIODEVS /V
static boolean list_mixer(void)
{
    char text[LINE_SIZE] = "    ";

    append_volumes(text, "Master", 0x30, 5);
    append_volumes(text, ", voice", 0x32, 5);
    append_volumes(text, ", MIDI", 0x34, 5);

    if (!pager_println("  Mixer volumes (left/right):", OUTPUT_COLOR) || !pager_println(text, OUTPUT_COLOR))
    {
        return FALSE;
    }

    text[4] = '\0';
    append_volumes(text, "CD", 0x36, 5);
    append_volumes(text, ", line", 0x38, 5);
    strcat(text, ", microphone ");
    append_number(text, sb16_volume_percent(sb16_mixer_read(0x3A), 5));
    strcat(text, "%, PC speaker ");
    append_number(text, sb16_volume_percent(sb16_mixer_read(0x3B), 2));
    strcat(text, "%");

    if (!pager_println(text, OUTPUT_COLOR))
    {
        return FALSE;
    }

    // The output gain is 1, 2, 4 or 8 times in bits 7-6
    text[4] = '\0';
    strcat(text, "Output gain ");
    append_number(text, 1u << (sb16_mixer_read(0x41) >> 6));
    strcat(text, "x/");
    append_number(text, 1u << (sb16_mixer_read(0x42) >> 6));
    strcat(text, "x, ");
    append_volumes(text, "treble", 0x44, 4);
    append_volumes(text, ", bass", 0x46, 4);
    return pager_println(text, OUTPUT_COLOR);
}

static boolean list_sound_blaster(const struct sb16_info * info, boolean verbose)
{
    char text[LINE_SIZE] = "";

    if (!info->found)
    {
        strcat(text, "No Sound Blaster was found at ports ");

        for (uint8_t i = 0; i < SB16_PORT_COUNT; i++)
        {
            strcat(text, (i == 0) ? "" : (i == SB16_PORT_COUNT - 1) ? " and " : ", ");
            append_port(text, sb16_ports[i]);
        }

        strcat(text, ".");
        return pager_println(text, OUTPUT_COLOR);
    }

    strcat(text, isa_sound_blaster_name(info->dsp_major, info->dsp_minor));
    strcat(text, " (driver: sb16)");

    if (!pager_println(text, INPUT_COLOR))
    {
        return FALSE;
    }

    text[0] = '\0';
    strcat(text, "  Port ");
    append_port(text, info->base);
    strcat(text, ", IRQ ");

    if (info->irq == SB16_NONE)
    {
        strcat(text, "none");
    }
    else
    {
        append_number(text, info->irq);

        if (sb16_irq_line(info->irq) != info->irq)
        {
            strcat(text, " (9)");
        }
    }

    strcat(text, ", DMA ");

    if (info->dma8 == SB16_NONE)
    {
        strcat(text, "none");
    }
    else
    {
        append_number(text, info->dma8);
    }

    if (info->sb16)
    {
        strcat(text, ", 16-bit DMA ");

        if (info->dma16 == SB16_NONE)
        {
            strcat(text, "none");
        }
        else
        {
            append_number(text, info->dma16);
        }
    }

    strcat(text, ", DSP ");
    append_version(text, info->dsp_major, info->dsp_minor);

    if (!pager_println(text, OUTPUT_COLOR))
    {
        return FALSE;
    }

    if (info->pnp_csn != 0)
    {
        text[0] = '\0';
        strcat(text, "  Plug and Play card ");
        append_number(text, info->pnp_csn);
        strcat(text, ", activated by E93");

        if (!pager_println(text, OUTPUT_COLOR))
        {
            return FALSE;
        }
    }

    // Before the Sound Blaster 16
    if (info->irq_probed &&
        !pager_println("  8-bit samples only; the IRQ and the DMA channel were found by a test", OUTPUT_COLOR))
    {
        return FALSE;
    }

    if (!verbose)
    {
        return TRUE;
    }

    text[0] = '\0';
    strcat(text, "  DMA buffer: ");

    if (info->buffer == 0)
    {
        strcat(text, "none");
    }
    else
    {
        char hex[9];

        append_number(text, SB16_BUFFER_SIZE);
        strcat(text, " bytes at 0x");
        isa_format_hex(info->buffer, 8, hex);
        strcat(text, hex);
        strcat(text, ", in two blocks");
    }

    if (!pager_println(text, OUTPUT_COLOR))
    {
        return FALSE;
    }

    text[0] = '\0';
    strcat(text, "  Interrupts so far: ");
    append_number(text, sb16_interrupts(8));
    strcat(text, " of 8-bit and ");
    append_number(text, sb16_interrupts(16));
    strcat(text, " of 16-bit transfers");

    if (!pager_println(text, OUTPUT_COLOR))
    {
        return FALSE;
    }

    if (info->sb16)
    {
        return list_mixer();
    }

    return !info->mixer || list_pro_mixer();
}

void audio_devices_command(char * arguments)
{
    uint32_t switches = 0;
    char * unknown = switches_parse(arguments, "V", &switches);

    if (unknown != NULL)
    {
        command_argument_error("AUDIODEVS", unknown);
        return;
    }

    boolean verbose = (switches & AUDIODEVS_SWITCH_V) != 0;

    pager_start();

    if (list_speaker(verbose))
    {
        list_sound_blaster(sb16_get_info(), verbose);
    }
}

static void test_speaker(void)
{
    print("PC speaker: a C major scale, 523 to 1047 Hz... ", OUTPUT_COLOR);

    for (uint8_t i = 0; i < sizeof(scale) / sizeof(scale[0]); i++)
    {
        sound(scale[i], TICKS(NOTE_MS));
    }

    println("done.", OUTPUT_COLOR);
}

// The fill function of sb16_play(): the next samples of the tone
struct tone_context
{
    struct sb16_tone tone;
    uint8_t bits;
};

static void fill_tone(void * context, uint8_t * buffer, uint32_t samples)
{
    struct tone_context * tone = (struct tone_context *) context;

    sb16_tone_fill(&tone->tone, buffer, samples, tone->bits);
}

static void test_sound_blaster(void)
{
    const struct sb16_info * info = sb16_get_info();

    if (!info->found)
    {
        println("No Sound Blaster was found.", OUTPUT_COLOR);
        return;
    }

    // Before the Sound Blaster 16 the rate is that of a time constant
    uint32_t rate = info->sb16 ? TONE_RATE : sb16_time_constant_rate(sb16_time_constant(TONE_RATE));

    for (uint8_t i = 0; i < sizeof(tone_tests) / sizeof(tone_tests[0]); i++)
    {
        const struct tone_test * test = &tone_tests[i];
        char text[LINE_SIZE] = "";

        if (test->bits == 16 && !info->sb16)
        {
            continue;
        }

        strcat(text, isa_sound_blaster_name(info->dsp_major, info->dsp_minor));
        strcat(text, ": ");

        // A pause between the tones, so that they can be told apart
        if (i > 0)
        {
            wait_timer(TICKS(TONE_PAUSE_MS));
        }

        // "Sound Blaster 16: 440 Hz for 1 s (8-bit samples at 22050 Hz)... "
        append_number(text, test->frequency);
        strcat(text, " Hz for 1 s (");
        append_number(text, test->bits);
        strcat(text, "-bit samples at ");
        append_number(text, rate);
        strcat(text, " Hz)... ");
        print(text, OUTPUT_COLOR);

        struct tone_context context;

        context.bits = test->bits;
        sb16_tone_start(&context.tone, test->frequency, rate, TONE_AMPLITUDE);

        // The driver plays at the rate of the time constant of TONE_RATE
        uint8_t result = sb16_play(test->bits, TONE_RATE, sb16_samples_for_ms(rate, TONE_MS), fill_tone, &context);

        if (result == SB16_OK)
        {
            println("OK", OUTPUT_COLOR);
        }
        else
        {
            println("failed:", ERROR_COLOR);
            print("  ", ERROR_COLOR);
            print(sb16_error_text(result), ERROR_COLOR);
            println(".", ERROR_COLOR);
        }
    }
}

// The devices that AUDIOTEST can test
#define TEST_SPEAKER        0x01
#define TEST_SOUND_BLASTER  0x02

void audio_test_command(char * arguments)
{
    uint8_t tests = TEST_SPEAKER | TEST_SOUND_BLASTER;

    if (*arguments != '\0')
    {
        // One word: the device
        char * word = arguments;
        char * cursor = arguments;

        while (*cursor != ' ' && *cursor != '\0')
        {
            cursor++;
        }

        if (*cursor == ' ')
        {
            *cursor++ = '\0';

            while (*cursor == ' ')
            {
                cursor++;
            }
        }

        char name[16] = "";

        if (strlen(word) < sizeof(name))
        {
            strcat(name, word);
            str_to_upper(name);
        }

        if (strcmp(name, "SPEAKER") == 0)
        {
            tests = TEST_SPEAKER;
        }
        else if (strcmp(name, "SB") == 0 || strcmp(name, "SB16") == 0)
        {
            tests = TEST_SOUND_BLASTER;
        }
        else
        {
            command_argument_error("AUDIOTEST", word);
            return;
        }

        if (*cursor != '\0')
        {
            // The first word that is too many
            char * extra = cursor;

            while (*cursor != ' ' && *cursor != '\0')
            {
                cursor++;
            }

            *cursor = '\0';
            command_argument_error("AUDIOTEST", extra);
            return;
        }
    }

    if (tests & TEST_SPEAKER)
    {
        test_speaker();
    }

    if (tests & TEST_SOUND_BLASTER)
    {
        test_sound_blaster();
    }
}
