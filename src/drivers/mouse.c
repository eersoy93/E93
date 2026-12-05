/* DESCRIPTION: E93 Mouse Driver Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "mouse.h"

#include "bus_mouse.h"
#include "isa_decode.h"
#include "serial.h"
#include "serial_mouse.h"
#include "../libc/function.h"
#include "../libc/string.h"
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

#define NAME_SIZE             64

static uint8_t kind = MOUSE_KIND_NONE;
static char name[NAME_SIZE] = "";

// The serial mouse of mouse=: its port (1-4, or 0 without the parameter)
// and its protocol
static uint8_t named_port = 0;
static uint8_t named_protocol = MOUSE_PROTOCOL_MICROSOFT;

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

    if (kind == MOUSE_KIND_PS2 && mouse_ps2_byte(&decoder, byte, &packet))
    {
        mouse_report(&packet);
    }
}

void mouse_report(const struct mouse_packet * packet)
{
    if (mouse_apply(&position, packet, limit_width, limit_height))
    {
        sequence++;
    }
}

void mouse_tick(void)
{
    bus_mouse_poll();
    serial_mouse_tick();
}

boolean mouse_set_parameter(const char * value)
{
    uint8_t port;
    uint8_t protocol;

    if (!mouse_parse_parameter(value, &port, &protocol))
    {
        return FALSE;
    }

    named_port = port;
    named_protocol = protocol;
    return TRUE;
}

void mouse_init(void)
{
    // The serial mouse of mouse= is the only one then
    if (named_port != 0)
    {
        return;
    }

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
        kind = MOUSE_KIND_PS2;
        strcat(name, "PS/2 mouse");
    }
}

// 'M' and 'MZ' are Microsoft's mice, 'M3' is Logitech's
static uint8_t serial_kind(uint8_t said)
{
    return (said == MOUSE_SERIAL_LOGITECH) ? MOUSE_KIND_SERIAL_LOGITECH : MOUSE_KIND_SERIAL_MICROSOFT;
}

// Such as "Logitech serial mouse on COM1"
static void name_serial(const char * maker)
{
    char number[12];

    int_to_ascii(serial_device_port() + 1, number);
    name[0] = '\0';
    strcat(name, (char *) maker);
    strcat(name, " serial mouse on COM");
    strcat(name, number);
}

// Such as "Microsoft InPort bus mouse at 23Ch, IRQ 5"
static void name_bus(const char * maker)
{
    char text[12];

    isa_format_hex(bus_mouse_base(), 3, text);
    name[0] = '\0';
    strcat(name, (char *) maker);
    strcat(name, " bus mouse at ");
    strcat(name, text);
    strcat(name, "h");

    if (bus_mouse_irq() != 0)
    {
        // An IRQ 9 is the jumper's IRQ 2
        int_to_ascii((bus_mouse_irq() == 9) ? 2 : bus_mouse_irq(), text);
        strcat(name, ", IRQ ");
        strcat(name, text);
    }
}

void mouse_init_ports(void)
{
    static const char * const serial_makers[] = {
        [MOUSE_KIND_SERIAL_MICROSOFT] = "Microsoft",
        [MOUSE_KIND_SERIAL_LOGITECH] = "Logitech",
        [MOUSE_KIND_SERIAL_SYSTEMS] = "Mouse Systems",
    };
    uint8_t found = MOUSE_KIND_NONE;
    uint8_t said = MOUSE_SERIAL_NONE;

    if (kind != MOUSE_KIND_NONE)
    {
        return;
    }

    if (named_port != 0)
    {
        if (serial_mouse_start((uint8_t) (named_port - 1), named_protocol, &said))
        {
            found = (named_protocol == MOUSE_PROTOCOL_MOUSE_SYSTEMS) ? MOUSE_KIND_SERIAL_SYSTEMS
                                                                      : serial_kind(said);
        }
    }
    else
    {
        static const uint8_t bus_kinds[] = {
            [BUS_MOUSE_NONE] = MOUSE_KIND_NONE,
            [BUS_MOUSE_LOGITECH] = MOUSE_KIND_BUS_LOGITECH,
            [BUS_MOUSE_INPORT] = MOUSE_KIND_BUS_INPORT,
            [BUS_MOUSE_SYSTEMS] = MOUSE_KIND_BUS_SYSTEMS,
        };

        found = bus_kinds[bus_mouse_find()];

        if (found == MOUSE_KIND_NONE)
        {
            said = serial_mouse_find();

            if (said != MOUSE_SERIAL_NONE)
            {
                found = serial_kind(said);
            }
        }
    }

    if (found == MOUSE_KIND_BUS_INPORT)
    {
        name_bus("Microsoft InPort");
    }
    else if (found == MOUSE_KIND_BUS_LOGITECH)
    {
        name_bus("Logitech or Microsoft");
    }
    else if (found == MOUSE_KIND_BUS_SYSTEMS)
    {
        name_bus("Mouse Systems");
    }
    else if (found != MOUSE_KIND_NONE)
    {
        name_serial(serial_makers[found]);
    }

    kind = found;
}

boolean mouse_present(void)
{
    return kind != MOUSE_KIND_NONE;
}

uint8_t mouse_kind(void)
{
    return kind;
}

const char * mouse_name(void)
{
    return name;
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
