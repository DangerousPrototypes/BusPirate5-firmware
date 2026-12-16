/*
 * Copyright (c) 2024 Aleksey
 * SPDX-License-Identifier: MIT
 *
 * Mechanically adapted from Apache02/pico-rvd
 * 868b6de179208a21eee4f50a106747adea6edc60:
 *   src/chip_tools/GDBServer.cpp
 *   src/chip_tools/Packet2.h
 *
 * The GDB packet behavior and command handlers retain the upstream logic.
 * Bus Pirate-specific changes are limited to the cooperative CDC1 service,
 * target transport calls, bounded packets, and explicit failures.
 * Modified by: Bus Pirate project, 2026
 */

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "pico/stdlib.h"
#include "tusb.h"

#include "pirate.h"
#include "system_config.h"
#include "pirate/bio.h"
#include "usb_rx.h"
#include "usb_tx.h"
#include "lib/ch32/ch32_programmer.h"
#include "lib/picorvd/debug_defines.h"

#include "binmode/picorvd_gdb.h"

#define PICORVD_PACKET_MAX 512u
#define PICORVD_REPLY_MAX 512u
#define PICORVD_FLASH_BASE 0x08000000u
#define PICORVD_FLASH_SIZE 0x4000u
#define PICORVD_PAGE_SIZE 0x40u
#define PICORVD_HALT_POLL_US 100000u

const char picorvd_gdb_name[] = "PicoRVD GDB program/debug for CH32";

enum picorvd_rx_state {
    PICORVD_RX_IDLE,
    PICORVD_RX_PACKET,
    PICORVD_RX_ESCAPE,
    PICORVD_RX_CHECKSUM_HIGH,
    PICORVD_RX_CHECKSUM_LOW,
    PICORVD_RX_WAIT_ACK,
};

typedef struct {
    enum picorvd_rx_state rx_state;
    uint8_t packet[PICORVD_PACKET_MAX];
    uint16_t packet_length;
    uint8_t checksum;
    uint8_t received_checksum;
    uint8_t reply[PICORVD_REPLY_MAX];
    uint16_t reply_length;
    uint16_t reply_position;
    ch32_operation_t operation;
    uint8_t flash_page[PICORVD_PAGE_SIZE];
    uint32_t flash_page_address;
    uint16_t flash_page_valid;
    absolute_time_t next_halt_check;
    bool connected;
    bool session_detached;
    bool attached;
    bool running;
    bool flash_active;
} picorvd_gdb_state_t;

static picorvd_gdb_state_t gdb;

static int picorvd_from_hex(uint8_t value) {
    if ((value >= '0') && (value <= '9')) {
        return value - '0';
    }
    if ((value >= 'a') && (value <= 'f')) {
        return value - 'a' + 10;
    }
    if ((value >= 'A') && (value <= 'F')) {
        return value - 'A' + 10;
    }
    return -1;
}

static bool picorvd_take_hex(
    const uint8_t* text, uint32_t length, uint32_t* value) {
    if (!length || length > 8u) {
        return false;
    }
    uint32_t result = 0;
    for (uint32_t index = 0; index < length; index++) {
        int digit = picorvd_from_hex(text[index]);
        if (digit < 0) {
            return false;
        }
        result = (result << 4) | (uint32_t)digit;
    }
    *value = result;
    return true;
}

static bool picorvd_take_hex32_le(
    const uint8_t* text, uint32_t length, uint32_t* value) {
    if ((length != 8u) || !value) {
        return false;
    }
    *value = 0;
    for (uint32_t byte = 0; byte < 4; byte++) {
        int high = picorvd_from_hex(text[byte * 2]);
        int low = picorvd_from_hex(text[byte * 2 + 1]);
        if ((high < 0) || (low < 0)) {
            return false;
        }
        *value |= (uint32_t)((high << 4) | low) << (byte * 8u);
    }
    return true;
}

static uint32_t picorvd_find(
    const uint8_t* data, uint32_t length, uint8_t value) {
    for (uint32_t index = 0; index < length; index++) {
        if (data[index] == value) {
            return index;
        }
    }
    return UINT32_MAX;
}

static void picorvd_put_hex32_le(uint8_t* output, uint32_t value) {
    static const char digits[] = "0123456789abcdef";
    for (uint32_t index = 0; index < 4; index++) {
        uint8_t byte = (uint8_t)(value >> (index * 8u));
        output[index * 2] = (uint8_t)digits[byte >> 4];
        output[index * 2 + 1] = (uint8_t)digits[byte & 0x0fu];
    }
}

static void picorvd_set_reply(const uint8_t* payload, uint32_t length) {
    static const char digits[] = "0123456789ABCDEF";
    if (length > PICORVD_REPLY_MAX - 5u) {
        payload = (const uint8_t*)"E01";
        length = 3;
    }
    uint16_t position = 0;
    uint8_t checksum = 0;
    gdb.reply[position++] = '$';
    for (uint32_t index = 0; index < length; index++) {
        uint8_t byte = payload[index];
        if ((byte == '$') || (byte == '#') ||
            (byte == '}') || (byte == '*')) {
            gdb.reply[position++] = '}';
            byte ^= 0x20u;
        }
        gdb.reply[position++] = byte;
        checksum = (uint8_t)(checksum + byte);
    }
    gdb.reply[position++] = '#';
    gdb.reply[position++] = (uint8_t)digits[checksum >> 4];
    gdb.reply[position++] = (uint8_t)digits[checksum & 0x0fu];
    gdb.reply_length = position;
    gdb.reply_position = 0;
    gdb.rx_state = PICORVD_RX_WAIT_ACK;
}

static void picorvd_set_reply_text(const char* text) {
    picorvd_set_reply((const uint8_t*)text, (uint32_t)strlen(text));
}

static bool picorvd_send_reply(void) {
    while ((gdb.reply_position < gdb.reply_length) &&
           bin_tx_fifo_try_put((char)gdb.reply[gdb.reply_position])) {
        gdb.reply_position++;
    }
    if (gdb.reply_position != gdb.reply_length) {
        return false;
    }
    return true;
}

static bool picorvd_attach(void) {
    ch32_route_t route = {
        .swio_pin = bio2bufiopin[BIO0],
        .direction_pin = bio2bufdirpin[BIO0],
    };
    if (!gdb.attached &&
        !ch32_debug_attach(&route, &gdb.operation)) {
        return false;
    }
    gdb.attached = true;
    gdb.running = false;
    gdb.next_halt_check = make_timeout_time_us(PICORVD_HALT_POLL_US);
    return true;
}

static uint32_t picorvd_register(uint32_t gdb_register) {
    return gdb_register == 16u ? CSR_DPC : 0x1000u + gdb_register;
}

static uint32_t picorvd_map_address(uint32_t address) {
    return address < PICORVD_FLASH_SIZE
               ? PICORVD_FLASH_BASE + address
               : address;
}

static bool picorvd_flush_flash(void) {
    if (!gdb.flash_active || !gdb.flash_page_valid) {
        return true;
    }
    bool success = ch32_debug_flash_program_page(
        &gdb.operation,
        gdb.flash_page_address,
        gdb.flash_page,
        gdb.flash_page_valid);
    if (success) {
        gdb.flash_page_valid = 0;
        memset(gdb.flash_page, 0xff, sizeof(gdb.flash_page));
    }
    return success;
}

static bool picorvd_query(
    const uint8_t* packet, uint32_t length) {
    static const char memory_map[] =
        "l<memory-map>"
        "<memory type=\"flash\" start=\"0x00000000\" length=\"0x4000\">"
        "<property name=\"blocksize\">64</property></memory>"
        "<memory type=\"ram\" start=\"0x20000000\" length=\"0x800\"/>"
        "</memory-map>";
    if ((length >= 9) && !memcmp(packet, "qAttached", 9)) {
        picorvd_set_reply_text("1");
    } else if ((length == 2) && !memcmp(packet, "qC", 2)) {
        picorvd_set_reply_text("QC1");
    } else if ((length >= 12) && !memcmp(packet, "qfThreadInfo", 12)) {
        picorvd_set_reply_text("m1");
    } else if ((length >= 12) && !memcmp(packet, "qsThreadInfo", 12)) {
        picorvd_set_reply_text("l");
    } else if ((length >= 10) && !memcmp(packet, "qSupported", 10)) {
        picorvd_set_reply_text("PacketSize=200;qXfer:memory-map:read+");
    } else if ((length >= 22) &&
               !memcmp(packet, "qXfer:memory-map:read::", 22)) {
        picorvd_set_reply_text(memory_map);
    } else if ((length >= 16) &&
               !memcmp(packet, "qRcmd,7265736574", 16)) {
        if (!ch32_debug_reset()) {
            return false;
        }
        gdb.running = true;
        gdb.next_halt_check =
            make_timeout_time_us(PICORVD_HALT_POLL_US);
        picorvd_set_reply_text("OK");
    } else {
        picorvd_set_reply_text("");
    }
    return true;
}

static bool picorvd_memory_read(
    const uint8_t* packet, uint32_t length) {
    uint32_t comma = picorvd_find(packet, length, ',');
    uint32_t address;
    uint32_t count;
    if ((comma == UINT32_MAX) ||
        !picorvd_take_hex(packet + 1, comma - 1, &address) ||
        !picorvd_take_hex(
            packet + comma + 1, length - comma - 1, &count) ||
        (count > (PICORVD_REPLY_MAX - 4u) / 2u)) {
        return false;
    }
    uint8_t reply[PICORVD_PACKET_MAX];
    address = picorvd_map_address(address);
    static const char digits[] = "0123456789abcdef";
    for (uint32_t index = 0; index < count; index++) {
        uint32_t value;
        uint32_t current = address + index;
        if (!ch32_debug_read32(&gdb.operation, current & ~3u, &value)) {
            return false;
        }
        uint8_t byte = (uint8_t)(value >> (8u * (current & 3u)));
        reply[index * 2] = (uint8_t)digits[byte >> 4];
        reply[index * 2 + 1] = (uint8_t)digits[byte & 0x0fu];
    }
    picorvd_set_reply(reply, count * 2u);
    return true;
}

static bool picorvd_memory_write(
    const uint8_t* packet, uint32_t length) {
    uint32_t comma = picorvd_find(packet, length, ',');
    uint32_t colon = picorvd_find(packet, length, ':');
    uint32_t address;
    uint32_t count;
    if ((comma == UINT32_MAX) || (colon == UINT32_MAX) ||
        !picorvd_take_hex(packet + 1, comma - 1, &address) ||
        !picorvd_take_hex(packet + comma + 1, colon - comma - 1, &count) ||
        (count > (length - colon - 1u) / 2u) ||
        ((length - colon - 1u) % 2u) ||
        (count != (length - colon - 1u) / 2u)) {
        return false;
    }
    address = picorvd_map_address(address);
    for (uint32_t index = 0; index < count; index++) {
        int high = picorvd_from_hex(packet[colon + 1u + index * 2u]);
        int low = picorvd_from_hex(packet[colon + 2u + index * 2u]);
        if ((high < 0) || (low < 0)) {
            return false;
        }
        uint32_t current = address + index;
        uint32_t aligned = current & ~3u;
        uint32_t value;
        if (!ch32_debug_read32(&gdb.operation, aligned, &value)) {
            return false;
        }
        uint32_t shift = (current & 3u) * 8u;
        value &= ~(0xffu << shift);
        value |= (uint32_t)((high << 4) | low) << shift;
        if (!ch32_debug_write32(&gdb.operation, aligned, value)) {
            return false;
        }
    }
    picorvd_set_reply_text("OK");
    return true;
}

static bool picorvd_register_read(
    const uint8_t* packet, uint32_t length) {
    uint32_t number;
    if (!picorvd_take_hex(packet + 1, length - 1, &number) ||
        (number > 16)) {
        return false;
    }
    uint32_t value;
    if (!ch32_debug_read_register(picorvd_register(number), &value)) {
        return false;
    }
    uint8_t reply[8];
    picorvd_put_hex32_le(reply, value);
    picorvd_set_reply(reply, sizeof(reply));
    return true;
}

static bool picorvd_register_write(
    const uint8_t* packet, uint32_t length) {
    uint32_t equals = picorvd_find(packet, length, '=');
    uint32_t number;
    uint32_t value;
    if ((equals == UINT32_MAX) ||
        !picorvd_take_hex(packet + 1, equals - 1, &number) ||
        (number > 16) ||
        !picorvd_take_hex32_le(
            packet + equals + 1, length - equals - 1, &value) ||
        !ch32_debug_write_register(picorvd_register(number), value)) {
        return false;
    }
    picorvd_set_reply_text("OK");
    return true;
}

static bool picorvd_registers_write(
    const uint8_t* packet, uint32_t length) {
    if (length != (1u + 17u * 8u)) {
        return false;
    }
    const uint8_t* cursor = packet + 1;
    for (uint32_t register_index = 0;
         register_index < 17;
         register_index++) {
        uint32_t value = 0;
        for (uint32_t byte = 0; byte < 4; byte++) {
            int high = picorvd_from_hex(cursor[byte * 2]);
            int low = picorvd_from_hex(cursor[byte * 2 + 1]);
            if ((high < 0) || (low < 0)) {
                return false;
            }
            value |= (uint32_t)((high << 4) | low) << (byte * 8u);
        }
        if (!ch32_debug_write_register(
                picorvd_register(register_index), value)) {
            return false;
        }
        cursor += 8u;
    }
    picorvd_set_reply_text("OK");
    return true;
}

static bool picorvd_flash_erase(
    const uint8_t* packet, uint32_t length) {
    uint32_t comma = picorvd_find(packet, length, ',');
    uint32_t address;
    uint32_t byte_count;
    if ((comma == UINT32_MAX) ||
        !picorvd_take_hex(packet + 12, comma - 12, &address) ||
        !picorvd_take_hex(
            packet + comma + 1, length - comma - 1, &byte_count)) {
        return false;
    }
    address = picorvd_map_address(address);
    if (!gdb.flash_active &&
        !ch32_debug_flash_begin(&gdb.operation)) {
        return false;
    }
    gdb.flash_active = true;
    if (!ch32_debug_flash_erase(
            &gdb.operation, address, byte_count)) {
        return false;
    }
    picorvd_set_reply_text("OK");
    return true;
}

static bool picorvd_flash_write(
    const uint8_t* packet, uint32_t length) {
    uint32_t colon = picorvd_find(packet, length, ':');
    uint32_t address;
    if ((colon == UINT32_MAX) ||
        !picorvd_take_hex(packet + 12, colon - 12, &address)) {
        return false;
    }
    address = picorvd_map_address(address);
    const uint8_t* input = packet + colon + 1;
    uint32_t input_length = length - colon - 1;
    if (!gdb.flash_active &&
        !ch32_debug_flash_begin(&gdb.operation)) {
        return false;
    }
    gdb.flash_active = true;

    while (input_length) {
        uint32_t page = address & ~(PICORVD_PAGE_SIZE - 1u);
        if (gdb.flash_page_valid &&
            (gdb.flash_page_address != page) &&
            !picorvd_flush_flash()) {
            return false;
        }
        if (!gdb.flash_page_valid) {
            gdb.flash_page_address = page;
            memset(gdb.flash_page, 0xff, sizeof(gdb.flash_page));
        }
        uint32_t page_offset = address - page;
        uint32_t copy_length = PICORVD_PAGE_SIZE - page_offset;
        if (copy_length > input_length) {
            copy_length = input_length;
        }
        memcpy(&gdb.flash_page[page_offset], input, copy_length);
        uint16_t valid_end = (uint16_t)(page_offset + copy_length);
        if (valid_end > gdb.flash_page_valid) {
            gdb.flash_page_valid = valid_end;
        }
        address += copy_length;
        input += copy_length;
        input_length -= copy_length;
    }
    picorvd_set_reply_text("OK");
    return true;
}

static bool picorvd_dispatch(
    const uint8_t* packet, uint32_t length) {
    if (!length) {
        picorvd_set_reply_text("");
        return true;
    }
    switch (packet[0]) {
        case '?':
            picorvd_set_reply_text("T05");
            return true;
        case '!':
            picorvd_set_reply_text("OK");
            return true;
        case 'q':
            return picorvd_query(packet, length);
        case 'H':
        case 'D':
            if (gdb.flash_active) {
                if (!ch32_debug_flash_end(&gdb.operation)) {
                    return false;
                }
                gdb.flash_active = false;
            }
            if (gdb.attached &&
                !ch32_debug_detach(&gdb.operation, false)) {
                return false;
            }
            gdb.attached = false;
            gdb.running = false;
            gdb.session_detached = true;
            picorvd_set_reply_text("OK");
            return true;
        case 'g': {
            uint8_t values[17u * 8u];
            for (uint32_t index = 0; index < 17; index++) {
                uint32_t value;
                if (!ch32_debug_read_register(
                        picorvd_register(index), &value)) {
                    return false;
                }
                picorvd_put_hex32_le(&values[index * 8u], value);
            }
            picorvd_set_reply(values, sizeof(values));
            return true;
        }
        case 'G':
            return picorvd_registers_write(packet, length);
        case 'p':
            return picorvd_register_read(packet, length);
        case 'P':
            return picorvd_register_write(packet, length);
        case 'm':
            return picorvd_memory_read(packet, length);
        case 'M':
            return picorvd_memory_write(packet, length);
        case 'c':
            if ((length > 1)) {
                uint32_t address;
                if (!picorvd_take_hex(
                        packet + 1, length - 1, &address) ||
                    !ch32_debug_write_register(
                        CSR_DPC, address)) {
                    return false;
                }
            }
            if (!ch32_debug_resume()) {
                return false;
            }
            gdb.running = true;
            gdb.reply_length = 0;
            return true;
        case 's':
            if (!ch32_debug_step(&gdb.operation)) {
                return false;
            }
            picorvd_set_reply_text("T05");
            return true;
        case 'R':
            picorvd_set_reply_text("");
            return true;
        case 'k':
            gdb.reply_length = 0;
            return true;
        case 'v':
            if (!memcmp(packet, "vFlashErase:", 12)) {
                return picorvd_flash_erase(packet, length);
            }
            if (!memcmp(packet, "vFlashWrite:", 12)) {
                return picorvd_flash_write(packet, length);
            }
            if ((length >= 10) && !memcmp(packet, "vFlashDone", 10)) {
                if (!picorvd_flush_flash() ||
                    !ch32_debug_flash_end(&gdb.operation)) {
                    return false;
                }
                gdb.flash_active = false;
                picorvd_set_reply_text("OK");
                return true;
            }
            picorvd_set_reply_text("");
            return true;
        case 'z':
        case 'Z':
            picorvd_set_reply_text("E01");
            return true;
        default:
            picorvd_set_reply_text("");
            return true;
    }
}

void picorvd_gdb_setup(void) {
    memset(&gdb, 0, sizeof(gdb));
    gdb.rx_state = PICORVD_RX_IDLE;
    memset(gdb.flash_page, 0xff, sizeof(gdb.flash_page));
    system_bio_update_purpose_and_label(true, BIO0, BP_PIN_MODE, "SWIO");
    bio_input(BIO0);
}

void picorvd_gdb_cleanup(void) {
    if (gdb.flash_active) {
        (void)ch32_debug_flash_end(&gdb.operation);
    }
    if (gdb.attached) {
        (void)ch32_debug_detach(&gdb.operation, false);
    }
    bio_input(BIO0);
    system_bio_update_purpose_and_label(false, BIO0, BP_PIN_MODE, 0);
    memset(&gdb, 0, sizeof(gdb));
}

void picorvd_gdb_service(void) {
    bool connected = tud_cdc_n_connected(1);
    if (!connected) {
        if (gdb.connected && gdb.attached) {
            if (gdb.flash_active) {
                (void)ch32_debug_flash_end(&gdb.operation);
                gdb.flash_active = false;
            }
            (void)ch32_debug_detach(&gdb.operation, false);
            gdb.attached = false;
        }
        gdb.connected = false;
        gdb.session_detached = false;
        gdb.rx_state = PICORVD_RX_IDLE;
        gdb.reply_length = 0;
        return;
    }
    if (!gdb.connected) {
        gdb.connected = true;
        gdb.session_detached = false;
        gdb.rx_state = PICORVD_RX_IDLE;
        (void)picorvd_attach();
    }

    if (gdb.reply_length && !picorvd_send_reply()) {
        return;
    }
    if (!gdb.attached && !gdb.session_detached && !picorvd_attach()) {
        return;
    }
    if (gdb.running && time_reached(gdb.next_halt_check)) {
        if (ch32_debug_is_halted()) {
            gdb.running = false;
            picorvd_set_reply_text("T05");
        }
        gdb.next_halt_check =
            make_timeout_time_us(PICORVD_HALT_POLL_US);
    }

    char raw;
    uint32_t processed = 0;
    while ((processed++ < 64u) && bin_rx_fifo_try_get(&raw)) {
        uint8_t byte = (uint8_t)raw;
        if (gdb.rx_state == PICORVD_RX_WAIT_ACK) {
            if ((byte == '+') || (byte == '-')) {
                if (byte == '-') {
                    gdb.reply_position = 0;
                } else {
                    gdb.reply_length = 0;
                    gdb.reply_position = 0;
                    gdb.rx_state = PICORVD_RX_IDLE;
                }
            }
            continue;
        }
        if (gdb.running && (byte == 0x03)) {
            if (ch32_debug_halt()) {
                gdb.running = false;
                picorvd_set_reply_text("T05");
            }
            continue;
        }
        switch (gdb.rx_state) {
            case PICORVD_RX_IDLE:
                if (byte == '$') {
                    gdb.packet_length = 0;
                    gdb.checksum = 0;
                    gdb.rx_state = PICORVD_RX_PACKET;
                }
                break;
            case PICORVD_RX_PACKET:
                if (byte == '}') {
                    gdb.rx_state = PICORVD_RX_ESCAPE;
                } else if (byte == '#') {
                    gdb.rx_state = PICORVD_RX_CHECKSUM_HIGH;
                } else if (gdb.packet_length < sizeof(gdb.packet)) {
                    gdb.packet[gdb.packet_length++] = byte;
                    gdb.checksum = (uint8_t)(gdb.checksum + byte);
                } else {
                    gdb.rx_state = PICORVD_RX_IDLE;
                }
                break;
            case PICORVD_RX_ESCAPE:
                byte ^= 0x20u;
                if (gdb.packet_length < sizeof(gdb.packet)) {
                    gdb.packet[gdb.packet_length++] = byte;
                    gdb.checksum = (uint8_t)(gdb.checksum + byte);
                    gdb.rx_state = PICORVD_RX_PACKET;
                } else {
                    gdb.rx_state = PICORVD_RX_IDLE;
                }
                break;
            case PICORVD_RX_CHECKSUM_HIGH: {
                int high = picorvd_from_hex(byte);
                if (high < 0) {
                    (void)bin_tx_fifo_try_put('-');
                    gdb.rx_state = PICORVD_RX_IDLE;
                } else {
                    gdb.received_checksum = (uint8_t)(high << 4);
                    gdb.rx_state = PICORVD_RX_CHECKSUM_LOW;
                }
                break;
            }
            case PICORVD_RX_CHECKSUM_LOW: {
                int low = picorvd_from_hex(byte);
                if ((low < 0) ||
                    ((gdb.received_checksum | (uint8_t)low) !=
                     gdb.checksum)) {
                    (void)bin_tx_fifo_try_put('-');
                    gdb.rx_state = PICORVD_RX_IDLE;
                } else {
                    (void)bin_tx_fifo_try_put('+');
                    if (!picorvd_dispatch(
                            gdb.packet, gdb.packet_length)) {
                        picorvd_set_reply_text("E01");
                    }
                    if (!gdb.reply_length) {
                        gdb.rx_state = PICORVD_RX_IDLE;
                    } else {
                        gdb.rx_state = PICORVD_RX_WAIT_ACK;
                    }
                }
                break;
            }
            case PICORVD_RX_WAIT_ACK:
                break;
        }
    }
    (void)picorvd_send_reply();
}
