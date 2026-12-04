/* DESCRIPTION: E93 PS/2 Mouse Driver Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "mouse.h"

#include "isa_decode.h"
#include "mouse_decode.h"
#include "../libc/function.h"
#include "../cpu/isr.h"
#include "../cpu/ports.h"

// The keyboard controller: data at 60h, status and commands at 64h
#define CONTROLLER_DATA    0x60
#define CONTROLLER_STATUS  0x64
#define STATUS_OUTPUT_FULL 0x01   // A byte waits at 60h
#define STATUS_INPUT_FULL  0x02   // The controller has not taken the last byte yet
#define STATUS_AUX_DATA    0x20   // The byte at 60h is the mouse's

// The controller's commands
#define COMMAND_READ_CONFIG   0x20
#define COMMAND_WRITE_CONFIG  0x60
#define COMMAND_DISABLE_AUX   0xA7
#define COMMAND_ENABLE_AUX    0xA8
#define COMMAND_DISABLE_KEYS  0xAD
#define COMMAND_ENABLE_KEYS   0xAE
#define COMMAND_WRITE_AUX     0xD4   // The next byte at 60h goes to the mouse

// The configuration byte: bit 1 enables IRQ 12, bit 5 stops the mouse's clock
#define CONFIG_AUX_IRQ        0x02
#define CONFIG_AUX_DISABLED   0x20

// The mouse's commands and its answer
#define MOUSE_SET_DEFAULTS    0xF6
#define MOUSE_ENABLE_REPORTS  0xF4
#define MOUSE_ACK             0xFA

// The BIOS equipment word in the BIOS data area
#define BDA_EQUIPMENT         0x410

// How many times the status is read before a wait gives up
#define WAIT_LOOPS            200000

static boolean present = FALSE;
static struct mouse_decoder decoder;
static struct mouse_position position;
static int32_t limit_width = 0;
static int32_t limit_height = 0;
static volatile uint32_t sequence = 0;

static boolean wait_input_empty(void)
{
    for (uint32_t i = 0; i < WAIT_LOOPS; i++)
    {
        if ((port_byte_in(CONTROLLER_STATUS) & STATUS_INPUT_FULL) == 0)
        {
            return TRUE;
        }
    }

    return FALSE;
}

static boolean wait_output_full(void)
{
    for (uint32_t i = 0; i < WAIT_LOOPS; i++)
    {
        if (port_byte_in(CONTROLLER_STATUS) & STATUS_OUTPUT_FULL)
        {
            return TRUE;
        }
    }

    return FALSE;
}

static boolean send_command(uint8_t command)
{
    if (!wait_input_empty())
    {
        return FALSE;
    }

    port_byte_out(CONTROLLER_STATUS, command);
    return TRUE;
}

static boolean send_data(uint8_t data)
{
    if (!wait_input_empty())
    {
        return FALSE;
    }

    port_byte_out(CONTROLLER_DATA, data);
    return TRUE;
}

// Sends a command to the mouse and waits for its ACK
static boolean mouse_command(uint8_t command)
{
    if (!send_command(COMMAND_WRITE_AUX) || !send_data(command) || !wait_output_full())
    {
        return FALSE;
    }

    return port_byte_in(CONTROLLER_DATA) == MOUSE_ACK;
}

// Reads the bytes that wait at 60h
static void flush_output(void)
{
    for (uint32_t i = 0; i < 32 && (port_byte_in(CONTROLLER_STATUS) & STATUS_OUTPUT_FULL); i++)
    {
        port_byte_in(CONTROLLER_DATA);
    }
}

static boolean write_config(uint8_t config)
{
    return send_command(COMMAND_WRITE_CONFIG) && send_data(config);
}

static void mouse_callback(registers_struct_type * registers)
{
    UNUSED(registers);

    // A byte of the keyboard is left to IRQ 1
    if ((port_byte_in(CONTROLLER_STATUS) & (STATUS_OUTPUT_FULL | STATUS_AUX_DATA)) ==
        (STATUS_OUTPUT_FULL | STATUS_AUX_DATA))
    {
        mouse_take_byte(port_byte_in(CONTROLLER_DATA));
    }
}

void mouse_take_byte(uint8_t byte)
{
    struct mouse_packet packet;

    if (present && mouse_ps2_byte(&decoder, byte, &packet) &&
        mouse_apply(&position, &packet, limit_width, limit_height))
    {
        sequence++;
    }
}

void mouse_init(void)
{
    uintptr_t equipment_address = BDA_EQUIPMENT;

    // Hide the fixed BIOS data area address from the optimizer, as in
    // init_keyboard()
    asm("" : "+r"(equipment_address));

    struct isa_equipment equipment;

    isa_decode_equipment(*(volatile uint16_t *) equipment_address, &equipment);

    if (!equipment.ps2_mouse)
    {
        return;
    }

    // Nothing comes from the keyboard or the mouse while they are set up
    if (!send_command(COMMAND_DISABLE_KEYS) || !send_command(COMMAND_DISABLE_AUX))
    {
        return;
    }

    flush_output();

    boolean started = FALSE;

    if (send_command(COMMAND_READ_CONFIG) && wait_output_full())
    {
        uint8_t config = port_byte_in(CONTROLLER_DATA);

        if (write_config((uint8_t) ((config | CONFIG_AUX_IRQ) & ~CONFIG_AUX_DISABLED)) &&
            send_command(COMMAND_ENABLE_AUX) && mouse_command(MOUSE_SET_DEFAULTS) &&
            mouse_command(MOUSE_ENABLE_REPORTS))
        {
            started = TRUE;
        }
        else
        {
            // No mouse answered: its port stays off
            send_command(COMMAND_DISABLE_AUX);
            write_config((uint8_t) ((config & ~CONFIG_AUX_IRQ) | CONFIG_AUX_DISABLED));
        }
    }

    flush_output();
    send_command(COMMAND_ENABLE_KEYS);

    if (started)
    {
        mouse_decoder_reset(&decoder);
        register_interrupt_handler(IRQ12, mouse_callback);
        present = TRUE;
    }
}

boolean mouse_present(void)
{
    return present;
}

// The interrupts are turned off while the state changes or is copied,
// and turned on again if they were on
static uint32_t interrupts_off(void)
{
    uint32_t flags;

    asm volatile("pushfl; popl %0; cli" : "=r"(flags) : : "memory");
    return flags;
}

static void interrupts_restore(uint32_t flags)
{
    asm volatile("pushl %0; popfl" : : "r"(flags) : "memory", "cc");
}

void mouse_set_limits(int32_t width, int32_t height)
{
    uint32_t flags = interrupts_off();

    limit_width = (width > 0 && height > 0) ? width : 0;
    limit_height = (width > 0 && height > 0) ? height : 0;
    position.x = limit_width / 2;
    position.y = limit_height / 2;
    sequence++;
    interrupts_restore(flags);
}

void mouse_get_state(struct mouse_state * state)
{
    uint32_t flags = interrupts_off();

    state->x = position.x;
    state->y = position.y;
    state->buttons = position.buttons;
    state->sequence = sequence;
    interrupts_restore(flags);
}
