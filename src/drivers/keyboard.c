/* DESCRIPTION: E93 Keyboard Driver Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2022-2024 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "keyboard.h"

#include "../cpu/drvutils.h"
#include "../cpu/isr.h"
#include "../cpu/ports.h"
#include "screen.h"

volatile uint8_t current_scancode;

volatile enum current_modes current_mode;

const char * scancode_name[] = {"ERROR", "Esc", "1", "2", "3", "4", "5", "6",
                                "7", "8", "9", "0", "-", "=", "Backspace",
                                "Tab", "Q", "W", "E", "R", "T", "Y", "U", "I",
                                "O", "P", "[", "]", "Enter", "Left Ctrl",
                                "A", "S", "D", "F", "G", "H", "J", "K", "L",
                                ";", "'", "`", "Left Shift", "\\", "Z", "X",
                                "C", "V", "B", "N", "M", ",", ".", "/",
                                "Right Shift", "Keypad *", "Left Alt",
                                "Spacebar"};

// US QWERTY layout, scancode set 1. 0 means "no character".
static const char scancode_ascii[SCANCODE_MAX + 1] =
{
    0, 0, '1', '2', '3', '4', '5', '6',
    '7', '8', '9', '0', '-', '=', KEY_CHAR_BACKSPACE,
    '\t', 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i',
    'o', 'p', '[', ']', KEY_CHAR_ENTER, 0,
    'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l',
    ';', '\'', '`', 0, '\\', 'z', 'x',
    'c', 'v', 'b', 'n', 'm', ',', '.', '/',
    0, '*', 0,
    ' '
};

static const char scancode_ascii_shift[SCANCODE_MAX + 1] =
{
    0, 0, '!', '@', '#', '$', '%', '^',
    '&', '*', '(', ')', '_', '+', KEY_CHAR_BACKSPACE,
    '\t', 'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I',
    'O', 'P', '{', '}', KEY_CHAR_ENTER, 0,
    'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L',
    ':', '"', '~', 0, '|', 'Z', 'X',
    'C', 'V', 'B', 'N', 'M', '<', '>', '?',
    0, '*', 0,
    ' '
};

// Ring buffer filled by the IRQ handler and emptied by keyboard_get_char()
static volatile char keyboard_buffer[KEYBOARD_BUFFER_SIZE];
static volatile uint32_t keyboard_buffer_head = 0;
static volatile uint32_t keyboard_buffer_tail = 0;

static uint8_t shift_pressed = 0;
static uint8_t caps_lock_on = 0;
static uint8_t extended_scancode = 0;

static void keyboard_buffer_put(char character)
{
    uint32_t next_head = (keyboard_buffer_head + 1) & (KEYBOARD_BUFFER_SIZE - 1);

    // Drop the character if the buffer is full
    if (next_head != keyboard_buffer_tail)
    {
        keyboard_buffer[keyboard_buffer_head] = character;
        keyboard_buffer_head = next_head;
    }
}

char keyboard_get_char(void)
{
    if (keyboard_buffer_tail == keyboard_buffer_head)
    {
        return 0;
    }

    char character = keyboard_buffer[keyboard_buffer_tail];
    keyboard_buffer_tail = (keyboard_buffer_tail + 1) & (KEYBOARD_BUFFER_SIZE - 1);

    return character;
}

static char scancode_to_char(uint8_t scancode)
{
    if (scancode > SCANCODE_MAX)
    {
        return 0;
    }

    char character = shift_pressed ? scancode_ascii_shift[scancode] : scancode_ascii[scancode];

    // Caps Lock only changes letters
    if (caps_lock_on)
    {
        if (character >= 'a' && character <= 'z')
        {
            character = character - 'a' + 'A';
        }
        else if (character >= 'A' && character <= 'Z')
        {
            character = character - 'A' + 'a';
        }
    }

    return character;
}

void keydown_handler(uint8_t scancode)
{
    current_scancode = scancode;
    current_mode = KEYDOWN;

    if (scancode == LEFT_SHIFT || scancode == RIGHT_SHIFT)
    {
        shift_pressed = 1;
    }
    else if (scancode == CAPS_LOCK)
    {
        caps_lock_on = !caps_lock_on;
    }
    else
    {
        char character = scancode_to_char(scancode);
        if (character != 0)
        {
            keyboard_buffer_put(character);
        }
    }
}

void keyup_handler(uint8_t scancode)
{
    current_scancode = scancode;
    current_mode = KEYUP;

    if (scancode == LEFT_SHIFT || scancode == RIGHT_SHIFT)
    {
        shift_pressed = 0;
    }
}

static void keyboard_callback(registers_struct_type * registers)
{
    uint8_t scancode = port_byte_in(0x60);

    UNUSED(registers);

    if (scancode == EXTENDED_PREFIX)
    {
        extended_scancode = 1;
        return;
    }

    if (extended_scancode)
    {
        // Extended keys (arrows, right Ctrl/Alt, keypad Enter and /, ...)
        // share scancodes with other keys, so they are handled separately.
        extended_scancode = 0;

        // Keypad Enter
        if (scancode == ENTER)
        {
            keyboard_buffer_put(KEY_CHAR_ENTER);
        }

        return;
    }

    if ((scancode & 0x80) == 0x80)
    {
        keyup_handler(scancode & 0x7F);
    }
    else
    {
        keydown_handler(scancode);
    }
}

void init_keyboard(void)
{
    printl_color("Initializing the keyboard...\n", OUTPUT_COLOR);
    current_mode = KEYUP;
    current_scancode = 0;
    register_interrupt_handler(IRQ1, keyboard_callback);
}
