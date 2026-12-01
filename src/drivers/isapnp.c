/* DESCRIPTION: E93 ISA Plug and Play Source File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#include "isapnp.h"

#include <stddef.h>

// How an isolation ended
#define ISOLATION_NONE          0   // No card took part
#define ISOLATION_OK            1   // A card with a good checksum is left
#define ISOLATION_BAD_CHECKSUM  2   // The bits read do not have a good checksum

// The tags of the resource data. A small tag is one byte: bit 7 clear,
// the type in bits 6-3 and the length in bits 2-0. A large tag has bit 7
// set, the type in bits 6-0 and a 16-bit length in the next two bytes.
#define TAG_LARGE               0x80
#define SMALL_PNP_VERSION       0x1
#define SMALL_LOGICAL_DEVICE    0x2
#define SMALL_COMPATIBLE_ID     0x3
#define SMALL_END               0xF
#define LARGE_ANSI_NAME         0x02

uint8_t isapnp_lfsr_step(uint8_t lfsr, uint8_t bit)
{
    uint8_t feedback = (uint8_t) ((lfsr ^ (lfsr >> 1) ^ bit) & 0x01);

    return (uint8_t) ((lfsr >> 1) | (feedback << 7));
}

void isapnp_initiation_key(uint8_t key[ISAPNP_KEY_LENGTH])
{
    key[0] = ISAPNP_LFSR_SEED;

    for (uint8_t i = 1; i < ISAPNP_KEY_LENGTH; i++)
    {
        key[i] = isapnp_lfsr_step(key[i - 1], 0);
    }
}

uint8_t isapnp_checksum(const uint8_t serial_id[8])
{
    uint8_t lfsr = ISAPNP_LFSR_SEED;

    for (uint8_t bit = 0; bit < 64; bit++)
    {
        lfsr = isapnp_lfsr_step(lfsr, (uint8_t) ((serial_id[bit / 8] >> (bit % 8)) & 0x01));
    }

    return lfsr;
}

// A letter of a compressed EISA ID: 1 is 'A', 26 is 'Z'
static char id_letter(uint8_t value)
{
    return (value >= 1 && value <= 26) ? (char) ('A' + value - 1) : '?';
}

void isapnp_decode_id(const uint8_t id[4], char text[ISAPNP_ID_SIZE])
{
    static const char hex_digits[] = "0123456789ABCDEF";

    // Bit 7 of the first byte is 0; then three 5-bit letters
    text[0] = id_letter((uint8_t) ((id[0] >> 2) & 0x1F));
    text[1] = id_letter((uint8_t) (((id[0] & 0x03) << 3) | (id[1] >> 5)));
    text[2] = id_letter((uint8_t) (id[1] & 0x1F));
    text[3] = hex_digits[id[2] >> 4];
    text[4] = hex_digits[id[2] & 0x0F];
    text[5] = hex_digits[id[3] >> 4];
    text[6] = hex_digits[id[3] & 0x0F];
    text[7] = '\0';
}

// Copies an identifier string, which need not end with a NUL, without
// characters that cannot be printed and without the spaces at its end
static void copy_name(char name[ISAPNP_NAME_SIZE], const uint8_t * data, uint32_t length)
{
    uint32_t count = 0;

    for (uint32_t i = 0; i < length && data[i] != '\0' && count < ISAPNP_NAME_SIZE - 1; i++)
    {
        name[count++] = (data[i] >= 0x20 && data[i] <= 0x7E) ? (char) data[i] : '?';
    }

    while (count > 0 && name[count - 1] == ' ')
    {
        count--;
    }

    name[count] = '\0';
}

static void clear_device(struct isapnp_device * device)
{
    device->id[0] = '\0';
    device->compatible_id[0] = '\0';
    device->name[0] = '\0';
    device->active = FALSE;

    for (uint8_t i = 0; i < ISAPNP_IO_COUNT; i++)
    {
        device->io[i] = 0;
    }

    for (uint8_t i = 0; i < ISAPNP_IRQ_COUNT; i++)
    {
        device->irq[i] = 0;
    }

    for (uint8_t i = 0; i < ISAPNP_DMA_COUNT; i++)
    {
        device->dma[i] = ISAPNP_NO_DMA;
    }
}

void isapnp_parse_resources(const uint8_t * data, uint32_t length, struct isapnp_card * card)
{
    struct isapnp_device * device = NULL;
    boolean in_devices = FALSE;     // A logical device ID was seen: names belong to devices
    uint32_t position = 0;

    card->name[0] = '\0';
    card->pnp_version = 0;
    card->device_count = 0;

    while (position < length)
    {
        uint8_t tag = data[position];
        uint8_t type;
        uint32_t body;
        uint32_t size;

        if (tag & TAG_LARGE)
        {
            if (length - position < 3)
            {
                card->resource_problems |= ISAPNP_RESOURCE_BAD_LENGTH;
                return;
            }

            type = tag & 0x7F;
            size = (uint32_t) data[position + 1] | ((uint32_t) data[position + 2] << 8);
            body = position + 3;
        }
        else
        {
            type = (tag >> 3) & 0x0F;
            size = tag & 0x07;
            body = position + 1;
        }

        if (size > length - body)
        {
            card->resource_problems |= ISAPNP_RESOURCE_BAD_LENGTH;
            return;
        }

        const uint8_t * field = data + body;

        if (tag & TAG_LARGE)
        {
            if (type == LARGE_ANSI_NAME)
            {
                if (!in_devices)
                {
                    copy_name(card->name, field, size);
                }
                else if (device != NULL)
                {
                    copy_name(device->name, field, size);
                }
            }
        }
        else if (type == SMALL_PNP_VERSION && size >= 1)
        {
            card->pnp_version = field[0];
        }
        else if (type == SMALL_LOGICAL_DEVICE && size >= 4)
        {
            in_devices = TRUE;

            if (card->device_count < ISAPNP_MAX_DEVICES)
            {
                device = &card->devices[card->device_count++];
                clear_device(device);
                isapnp_decode_id(field, device->id);
            }
            else
            {
                // Its names and IDs are not kept
                device = NULL;
                card->resource_problems |= ISAPNP_RESOURCE_TOO_MANY;
            }
        }
        else if (type == SMALL_COMPATIBLE_ID && size >= 4)
        {
            if (device != NULL && device->compatible_id[0] == '\0')
            {
                isapnp_decode_id(field, device->compatible_id);
            }
        }
        else if (type == SMALL_END)
        {
            // All bytes up to the checksum add up to 0; a checksum of 0
            // means that the card has none
            if (size >= 1 && field[0] != 0)
            {
                uint8_t sum = 0;

                for (uint32_t i = 0; i <= body; i++)
                {
                    sum = (uint8_t) (sum + data[i]);
                }

                if (sum != 0)
                {
                    card->resource_problems |= ISAPNP_RESOURCE_BAD_CHECKSUM;
                }
            }
            return;
        }

        position = body + size;
    }

    card->resource_problems |= ISAPNP_RESOURCE_NO_END;
}

uint8_t isapnp_choose_read_ports(const struct isa_port_range * used, uint32_t used_count, uint16_t * ports,
                                 uint8_t max)
{
    uint8_t count = 0;

    for (uint16_t port = ISAPNP_READ_PORT_FIRST; port <= ISAPNP_READ_PORT_LAST && count < max; port += 4)
    {
        if (count > 0 && port < ports[count - 1] + ISAPNP_READ_PORT_SPACING)
        {
            continue;
        }

        // The cards answer at the whole block of 4 ports
        if (isa_range_in_list((uint16_t) (port & ~3u), port, used, used_count))
        {
            continue;
        }

        ports[count++] = port;
    }

    return count;
}

static void write_register(struct isapnp_bus * bus, uint8_t reg, uint8_t value)
{
    bus->out(bus->context, ISAPNP_ADDRESS_PORT, reg);
    bus->out(bus->context, ISAPNP_WRITE_DATA_PORT, value);
}

static uint8_t read_register(struct isapnp_bus * bus, uint16_t read_port, uint8_t reg)
{
    bus->out(bus->context, ISAPNP_ADDRESS_PORT, reg);
    return bus->in(bus->context, read_port);
}

// Sends the initiation key, which takes the cards from Wait for Key to
// Sleep. Two writes of 0 first put the LFSR of the cards at its start.
static void send_initiation_key(struct isapnp_bus * bus)
{
    uint8_t key[ISAPNP_KEY_LENGTH];

    isapnp_initiation_key(key);
    bus->out(bus->context, ISAPNP_ADDRESS_PORT, 0x00);
    bus->out(bus->context, ISAPNP_ADDRESS_PORT, 0x00);

    for (uint8_t i = 0; i < ISAPNP_KEY_LENGTH; i++)
    {
        bus->out(bus->context, ISAPNP_ADDRESS_PORT, key[i]);
    }
}

// Returns TRUE if nothing drives the port: a read of a port that no
// device has gives 0xFF on the ISA bus
static boolean port_is_free(struct isapnp_bus * bus, uint16_t port)
{
    for (uint8_t i = 0; i < 4; i++)
    {
        if (bus->in(bus->context, port) != 0xFF)
        {
            return FALSE;
        }
    }

    return TRUE;
}

// Runs one serial isolation with the cards in the Isolation state. Each
// bit is a pair of reads: a card whose bit is 1 drives 0x55 and then
// 0xAA, and the cards whose bit is 0 go back to Sleep when they see that.
static uint8_t isolate_card(struct isapnp_bus * bus, uint16_t read_port, uint8_t serial_id[ISAPNP_SERIAL_ID_LENGTH])
{
    boolean card_seen = FALSE;
    boolean noise = FALSE;          // Reads that are neither a pair nor an empty bus
    uint8_t lfsr = ISAPNP_LFSR_SEED;

    for (uint8_t i = 0; i < ISAPNP_SERIAL_ID_LENGTH; i++)
    {
        serial_id[i] = 0;
    }

    bus->out(bus->context, ISAPNP_ADDRESS_PORT, ISAPNP_REG_ISOLATION);
    bus->delay_us(bus->context, ISAPNP_ISOLATION_DELAY);

    for (uint8_t bit = 0; bit < 8 * ISAPNP_SERIAL_ID_LENGTH; bit++)
    {
        uint8_t first = bus->in(bus->context, read_port);
        uint8_t second = bus->in(bus->context, read_port);
        uint8_t one = (first == 0x55 && second == 0xAA) ? 1 : 0;

        if (one)
        {
            card_seen = TRUE;
            serial_id[bit / 8] |= (uint8_t) (1 << (bit % 8));
        }
        else if (first != 0xFF || second != 0xFF)
        {
            noise = TRUE;
        }

        if (bit < 64)
        {
            lfsr = isapnp_lfsr_step(lfsr, one);
        }

        bus->delay_us(bus->context, ISAPNP_PAIR_DELAY);
    }

    if (!card_seen)
    {
        return noise ? ISOLATION_BAD_CHECKSUM : ISOLATION_NONE;
    }

    return (serial_id[8] == lfsr) ? ISOLATION_OK : ISOLATION_BAD_CHECKSUM;
}

// Reads the next byte of the serial identifier or the resource data, when
// the status register says that it is ready
static boolean read_resource_byte(struct isapnp_bus * bus, uint16_t read_port, uint8_t * value)
{
    for (uint16_t i = 0; i < ISAPNP_STATUS_TRIES; i++)
    {
        if (read_register(bus, read_port, ISAPNP_REG_STATUS) & 0x01)
        {
            *value = read_register(bus, read_port, ISAPNP_REG_RESOURCE_DATA);
            return TRUE;
        }

        bus->delay_us(bus->context, ISAPNP_STATUS_DELAY);
    }

    return FALSE;
}

// Reads the resource data of the card in the Config state, tag by tag up
// to the end tag. Returns the bytes read.
static uint32_t read_resources(struct isapnp_bus * bus, uint16_t read_port, uint8_t * buffer, uint32_t size,
                               struct isapnp_card * card)
{
    uint32_t length = 0;
    uint8_t byte = 0;

    // Wake[CSN] has put the card back at the start of its serial identifier
    for (uint8_t i = 0; i < ISAPNP_SERIAL_ID_LENGTH; i++)
    {
        if (!read_resource_byte(bus, read_port, &byte))
        {
            card->resource_problems |= ISAPNP_RESOURCE_TIMEOUT;
            return 0;
        }

        if (byte != card->serial_id[i])
        {
            card->resource_problems |= ISAPNP_RESOURCE_ID_MISMATCH;
        }
    }

    while (1)
    {
        uint32_t tag_start = length;
        uint32_t body_size;

        if (length >= size)
        {
            card->resource_problems |= ISAPNP_RESOURCE_TOO_LONG;
            return length;
        }

        if (!read_resource_byte(bus, read_port, &buffer[length]))
        {
            card->resource_problems |= ISAPNP_RESOURCE_TIMEOUT;
            return length;
        }

        uint8_t tag = buffer[length++];

        if (tag & TAG_LARGE)
        {
            for (uint8_t i = 0; i < 2; i++)
            {
                if (length >= size)
                {
                    card->resource_problems |= ISAPNP_RESOURCE_TOO_LONG;
                    return length;
                }

                if (!read_resource_byte(bus, read_port, &buffer[length]))
                {
                    card->resource_problems |= ISAPNP_RESOURCE_TIMEOUT;
                    return length;
                }

                length++;
            }

            body_size = (uint32_t) buffer[tag_start + 1] | ((uint32_t) buffer[tag_start + 2] << 8);
        }
        else
        {
            body_size = tag & 0x07;
        }

        for (uint32_t i = 0; i < body_size; i++)
        {
            if (length >= size)
            {
                card->resource_problems |= ISAPNP_RESOURCE_TOO_LONG;
                return length;
            }

            if (!read_resource_byte(bus, read_port, &buffer[length]))
            {
                card->resource_problems |= ISAPNP_RESOURCE_TIMEOUT;
                return length;
            }

            length++;
        }

        if (!(tag & TAG_LARGE) && ((tag >> 3) & 0x0F) == SMALL_END)
        {
            return length;
        }
    }
}

// Reads the configuration registers of the logical devices of the card in
// the Config state. Selecting a logical device changes nothing in it.
static void read_configuration(struct isapnp_bus * bus, uint16_t read_port, struct isapnp_card * card)
{
    for (uint8_t number = 0; number < card->device_count; number++)
    {
        struct isapnp_device * device = &card->devices[number];

        write_register(bus, ISAPNP_REG_LOGICAL_DEVICE, number);
        device->active = (read_register(bus, read_port, ISAPNP_REG_ACTIVATE) & 0x01) != 0;

        for (uint8_t i = 0; i < ISAPNP_IO_COUNT; i++)
        {
            uint8_t high = read_register(bus, read_port, (uint8_t) (ISAPNP_REG_IO_BASE + 2 * i));
            uint8_t low = read_register(bus, read_port, (uint8_t) (ISAPNP_REG_IO_BASE + 2 * i + 1));

            device->io[i] = (uint16_t) ((high << 8) | low);
        }

        for (uint8_t i = 0; i < ISAPNP_IRQ_COUNT; i++)
        {
            device->irq[i] = read_register(bus, read_port, (uint8_t) (ISAPNP_REG_IRQ + 2 * i)) & 0x0F;
        }

        for (uint8_t i = 0; i < ISAPNP_DMA_COUNT; i++)
        {
            device->dma[i] = read_register(bus, read_port, (uint8_t) (ISAPNP_REG_DMA + i)) & 0x07;
        }
    }
}

// Isolates the cards at the read port and gives them CSNs. Returns the
// result of the last isolation.
static uint8_t isolate_cards(struct isapnp_bus * bus, uint16_t read_port, struct isapnp_result * result)
{
    uint8_t serial_id[ISAPNP_SERIAL_ID_LENGTH];

    send_initiation_key(bus);

    // Every card to CSN 0; the cards with CSN 0 then go to Isolation
    write_register(bus, ISAPNP_REG_CONFIG_CONTROL, ISAPNP_CONTROL_RESET_CSN);
    write_register(bus, ISAPNP_REG_WAKE, 0);
    write_register(bus, ISAPNP_REG_SET_READ_PORT, (uint8_t) (read_port >> 2));

    while (1)
    {
        uint8_t outcome = isolate_card(bus, read_port, serial_id);

        if (outcome != ISOLATION_OK)
        {
            return outcome;
        }

        if (result->card_count == ISAPNP_MAX_CARDS)
        {
            // A card that is left out; it keeps CSN 0
            result->more_cards = TRUE;
            return ISOLATION_OK;
        }

        struct isapnp_card * card = &result->cards[result->card_count];

        card->csn = (uint8_t) (result->card_count + 1);
        result->card_count++;

        for (uint8_t i = 0; i < ISAPNP_SERIAL_ID_LENGTH; i++)
        {
            card->serial_id[i] = serial_id[i];
        }

        isapnp_decode_id(serial_id, card->vendor_id);
        card->serial_number = (uint32_t) serial_id[4] | ((uint32_t) serial_id[5] << 8)
                              | ((uint32_t) serial_id[6] << 16) | ((uint32_t) serial_id[7] << 24);

        // The card goes to Config with its CSN. Wake[0] then sends it to
        // Sleep and the cards that are still at CSN 0 to Isolation.
        write_register(bus, ISAPNP_REG_CSN, card->csn);
        write_register(bus, ISAPNP_REG_WAKE, 0);
    }
}

void isapnp_scan(struct isapnp_bus * bus, const struct isa_port_range * used, uint32_t used_count,
                 uint8_t * buffer, uint32_t size, struct isapnp_result * result)
{
    uint16_t ports[ISAPNP_MAX_READ_PORTS];
    uint8_t port_count = isapnp_choose_read_ports(used, used_count, ports, ISAPNP_MAX_READ_PORTS);

    result->status = ISAPNP_STATUS_NO_CARDS;
    result->read_port = 0;
    result->ports_tried = 0;
    result->ports_skipped = 0;
    result->checksum_errors = 0;
    result->more_cards = FALSE;
    result->card_count = 0;

    for (uint8_t i = 0; i < port_count; i++)
    {
        // The cards are in Wait for Key here, so they do not drive the port
        if (!port_is_free(bus, ports[i]))
        {
            result->ports_skipped++;
            continue;
        }

        result->read_port = ports[i];
        result->ports_tried++;

        uint8_t outcome = isolate_cards(bus, ports[i], result);

        if (outcome == ISOLATION_BAD_CHECKSUM)
        {
            result->checksum_errors++;
        }

        if (outcome != ISOLATION_BAD_CHECKSUM || result->card_count > 0)
        {
            break;
        }

        // Something else may answer at this port: start again at the next
        write_register(bus, ISAPNP_REG_CONFIG_CONTROL, ISAPNP_CONTROL_WAIT_FOR_KEY);
    }

    for (uint8_t i = 0; i < result->card_count; i++)
    {
        struct isapnp_card * card = &result->cards[i];

        card->resource_problems = 0;

        // Only this card goes to Config; the others go to Sleep
        write_register(bus, ISAPNP_REG_WAKE, card->csn);
        card->resource_length = read_resources(bus, result->read_port, buffer, size, card);
        isapnp_parse_resources(buffer, card->resource_length, card);
        read_configuration(bus, result->read_port, card);
    }

    if (result->ports_tried > 0)
    {
        write_register(bus, ISAPNP_REG_CONFIG_CONTROL, ISAPNP_CONTROL_WAIT_FOR_KEY);
    }

    if (result->card_count > 0)
    {
        result->status = ISAPNP_STATUS_CARDS;
    }
    else if (result->ports_tried == 0)
    {
        result->status = ISAPNP_STATUS_NO_READ_PORT;
    }
    else if (result->checksum_errors > 0)
    {
        result->status = ISAPNP_STATUS_BAD_CHECKSUM;
    }
}

void isapnp_activate(struct isapnp_bus * bus, uint8_t csn, uint8_t number, const struct isapnp_device * settings)
{
    // The key takes the cards to Sleep, and Wake[CSN] this one to Config
    send_initiation_key(bus);
    write_register(bus, ISAPNP_REG_WAKE, csn);
    write_register(bus, ISAPNP_REG_LOGICAL_DEVICE, number);
    write_register(bus, ISAPNP_REG_ACTIVATE, 0x00);

    for (uint8_t i = 0; i < ISAPNP_IO_COUNT; i++)
    {
        write_register(bus, (uint8_t) (ISAPNP_REG_IO_BASE + 2 * i), (uint8_t) (settings->io[i] >> 8));
        write_register(bus, (uint8_t) (ISAPNP_REG_IO_BASE + 2 * i + 1), (uint8_t) (settings->io[i] & 0xFF));
    }

    for (uint8_t i = 0; i < ISAPNP_IRQ_COUNT; i++)
    {
        uint8_t irq = settings->irq[i] & 0x0F;

        write_register(bus, (uint8_t) (ISAPNP_REG_IRQ + 2 * i), irq);
        write_register(bus, (uint8_t) (ISAPNP_REG_IRQ + 2 * i + 1), (irq != 0) ? ISAPNP_IRQ_TYPE_EDGE_HIGH : 0x00);
    }

    for (uint8_t i = 0; i < ISAPNP_DMA_COUNT; i++)
    {
        write_register(bus, (uint8_t) (ISAPNP_REG_DMA + i), settings->dma[i] & 0x07);
    }

    write_register(bus, ISAPNP_REG_ACTIVATE, 0x01);
    write_register(bus, ISAPNP_REG_CONFIG_CONTROL, ISAPNP_CONTROL_WAIT_FOR_KEY);
}
