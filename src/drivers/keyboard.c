/* DESCRIPTION: E93 Keyboard Driver Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2022-2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "keyboard.h"

#include "../cpu/drvutils.h"
#include "../cpu/isr.h"
#include "../cpu/ports.h"
#include "mouse.h"
#include "screen.h"

// US QWERTY layout, scancode set 1. 0 means "no character".
static const char scancode_ascii[SCANCODE_MAX + 1] =
{
    0, KEY_CHAR_ESCAPE, '1', '2', '3', '4', '5', '6',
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
    0, KEY_CHAR_ESCAPE, '!', '@', '#', '$', '%', '^',
    '&', '*', '(', ')', '_', '+', KEY_CHAR_BACKSPACE,
    '\t', 'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I',
    'O', 'P', '{', '}', KEY_CHAR_ENTER, 0,
    'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L',
    ':', '"', '~', 0, '|', 'Z', 'X',
    'C', 'V', 'B', 'N', 'M', '<', '>', '?',
    0, '*', 0,
    ' '
};

// The keypad keys from 7 (0x47) to the decimal point (0x53) with Num Lock
// on, and the keys that they are with Num Lock off: Home, the arrow keys,
// Page Up, End, Page Down, Insert and Delete, which the keys of their own
// give after EXTENDED_PREFIX too. 0 means "no character"; - and + are the
// same in both.
static const char keypad_numbers[KEYPAD_LAST - KEYPAD_FIRST + 1] =
{
    '7', '8', '9', '-',
    '4', '5', '6', '+',
    '1', '2', '3',
    '0', '.'
};

static const char keypad_keys[KEYPAD_LAST - KEYPAD_FIRST + 1] =
{
    KEY_CHAR_HOME, KEY_CHAR_UP, KEY_CHAR_PAGE_UP, '-',
    KEY_CHAR_LEFT, 0, KEY_CHAR_RIGHT, '+',
    KEY_CHAR_END, KEY_CHAR_DOWN, KEY_CHAR_PAGE_DOWN,
    KEY_CHAR_INSERT, KEY_CHAR_DELETE
};

// The bits of the BIOS keyboard flags (0x417) and of the LED command
#define BDA_KEYBOARD_FLAGS 0x417
#define BDA_NUM_LOCK       0x20
#define BDA_CAPS_LOCK      0x40
#define LED_NUM_LOCK       0x02
#define LED_CAPS_LOCK      0x04
#define LED_COMMAND        0xED

// The keyboard controller: data at 0x60, status at 0x64 (bit 1: the
// controller has not taken the last byte yet; bit 5: the byte at 0x60 is
// the PS/2 mouse's)
#define KEYBOARD_DATA      0x60
#define KEYBOARD_STATUS    0x64
#define STATUS_INPUT_FULL  0x02
#define STATUS_AUX_DATA    0x20

// Ring buffer filled by the IRQ handler and emptied by keyboard_get_char()
static volatile char keyboard_buffer[KEYBOARD_BUFFER_SIZE];
static volatile uint32_t keyboard_buffer_head = 0;
static volatile uint32_t keyboard_buffer_tail = 0;

static uint8_t shift_pressed = 0;
// The two Ctrl keys, each on its own, so that letting one go while the
// other is held keeps Ctrl down
static uint8_t left_ctrl_pressed = 0;
static uint8_t right_ctrl_pressed = 0;
static volatile uint8_t break_pressed = 0;
static uint8_t caps_lock_on = 0;
static uint8_t num_lock_on = 0;
static uint8_t extended_scancode = 0;
static uint8_t pause_bytes_left = 0;

// Setting the LEDs takes two bytes, each answered by an ACK through IRQ1
enum led_step
{
    LED_IDLE,
    LED_WAIT_COMMAND_ACK,  // LED_COMMAND was sent, the LED bits go next
    LED_WAIT_BITS_ACK
};

static volatile uint8_t led_step = LED_IDLE;

// Sends a byte to the keyboard, after the controller has taken the last one
static void keyboard_send(uint8_t byte)
{
    for (uint32_t i = 0; i < 100000 && (port_byte_in(KEYBOARD_STATUS) & STATUS_INPUT_FULL); i++)
    {
    }

    port_byte_out(KEYBOARD_DATA, byte);
}

// Starts setting the LEDs; the IRQ handler sends the bits at the ACK
static void update_leds(void)
{
    led_step = LED_WAIT_COMMAND_ACK;
    keyboard_send(LED_COMMAND);
}

static uint8_t led_bits(void)
{
    return (uint8_t) ((num_lock_on ? LED_NUM_LOCK : 0) | (caps_lock_on ? LED_CAPS_LOCK : 0));
}

// Takes the keyboard's answer to the LED command. Returns 1 if the byte
// was an answer.
static uint8_t led_answer(uint8_t byte)
{
    if (byte == KEYBOARD_ACK && led_step == LED_WAIT_COMMAND_ACK)
    {
        led_step = LED_WAIT_BITS_ACK;
        keyboard_send(led_bits());
        return 1;
    }

    if ((byte == KEYBOARD_ACK || byte == KEYBOARD_RESEND) && led_step != LED_IDLE)
    {
        // A keyboard that does not take the command keeps its LEDs
        led_step = LED_IDLE;
        return 1;
    }

    return byte == KEYBOARD_ACK;
}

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

void keyboard_put_char(char character)
{
    // Ctrl+C from another device (the serial console) breaks too
    if (character == KEY_CHAR_BREAK)
    {
        break_pressed = 1;
    }

    keyboard_buffer_put(character);
}

uint8_t keyboard_has_char(void)
{
    return keyboard_buffer_tail != keyboard_buffer_head;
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

uint8_t keyboard_ctrl_pressed(void)
{
    return left_ctrl_pressed || right_ctrl_pressed;
}

uint8_t keyboard_take_break(void)
{
    uint8_t pressed = break_pressed;

    break_pressed = 0;
    return pressed;
}

// The character of a key with Ctrl held down, or 0 if the key is not one
// of E93's Ctrl keys; then it gives its own character. Only Ctrl+C is one:
// it also sets the break flag.
static char ctrl_key_to_char(uint8_t scancode)
{
    if (scancode == KEY_C)
    {
        break_pressed = 1;
        return KEY_CHAR_BREAK;
    }

    return 0;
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

// A keypad key gives a digit when Num Lock is on, and Shift switches to
// the other key, as on other PC systems
static char keypad_to_char(uint8_t scancode)
{
    uint8_t index = (uint8_t) (scancode - KEYPAD_FIRST);

    return (num_lock_on && !shift_pressed) ? keypad_numbers[index] : keypad_keys[index];
}

void keydown_handler(uint8_t scancode)
{
    char ctrl_character = keyboard_ctrl_pressed() ? ctrl_key_to_char(scancode) : 0;

    if (ctrl_character != 0)
    {
        keyboard_buffer_put(ctrl_character);
    }
    else if (scancode == LEFT_SHIFT || scancode == RIGHT_SHIFT)
    {
        shift_pressed = 1;
    }
    else if (scancode == CTRL)
    {
        left_ctrl_pressed = 1;
    }
    else if (scancode == CAPS_LOCK)
    {
        caps_lock_on = !caps_lock_on;
        update_leds();
    }
    else if (scancode == NUM_LOCK)
    {
        num_lock_on = !num_lock_on;
        update_leds();
    }
    else if (scancode >= F1_KEY && scancode <= F4_KEY)
    {
        keyboard_buffer_put((char) (KEY_CHAR_F1 + (scancode - F1_KEY)));
    }
    else if (scancode >= KEYPAD_FIRST && scancode <= KEYPAD_LAST)
    {
        char character = keypad_to_char(scancode);

        if (character != 0)
        {
            keyboard_buffer_put(character);
        }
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
    if (scancode == LEFT_SHIFT || scancode == RIGHT_SHIFT)
    {
        shift_pressed = 0;
    }
    else if (scancode == CTRL)
    {
        left_ctrl_pressed = 0;
    }
}

static void keyboard_callback(registers_struct_type * registers)
{
    UNUSED(registers);

    // A byte of the mouse that came before IRQ 12 took it (on a
    // controller without a mouse port, bit 5 is a time-out instead)
    if (mouse_kind() == MOUSE_KIND_PS2 && (port_byte_in(KEYBOARD_STATUS) & STATUS_AUX_DATA))
    {
        mouse_take_byte(port_byte_in(KEYBOARD_DATA));
        return;
    }

    uint8_t scancode = port_byte_in(KEYBOARD_DATA);

    if (led_answer(scancode))
    {
        return;
    }

    // Pause is not a key of E93; its bytes would be read as Num Lock
    if (pause_bytes_left > 0)
    {
        pause_bytes_left--;
        return;
    }

    if (scancode == PAUSE_PREFIX)
    {
        pause_bytes_left = 2;
        return;
    }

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

        // Right Ctrl
        if (scancode == CTRL || scancode == (CTRL | KEY_RELEASED))
        {
            right_ctrl_pressed = (scancode == CTRL);
        }
        // Keypad Enter
        else if (scancode == ENTER)
        {
            keyboard_buffer_put(KEY_CHAR_ENTER);
        }
        // The arrow keys, Insert, Delete, Home, End, Page Up and Page
        // Down: the keys of the keypad with Num Lock off. Keypad - and +
        // have no extended scancodes.
        else if (scancode >= KEYPAD_FIRST && scancode <= KEYPAD_LAST)
        {
            char character = keypad_keys[scancode - KEYPAD_FIRST];

            if (character != 0 && character != '-' && character != '+')
            {
                keyboard_buffer_put(character);
            }
        }
        else if (scancode == KEYPAD_DIVIDE)
        {
            keyboard_buffer_put('/');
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

    uintptr_t flags_address = BDA_KEYBOARD_FLAGS;

    // Hide the fixed BIOS data area address from the optimizer, as in
    // get_video_colored_type()
    asm("" : "+r"(flags_address));

    uint8_t flags = *(volatile uint8_t *) flags_address;

    num_lock_on = (flags & BDA_NUM_LOCK) != 0;
    caps_lock_on = (flags & BDA_CAPS_LOCK) != 0;

    register_interrupt_handler(IRQ1, keyboard_callback);
    update_leds();
}
