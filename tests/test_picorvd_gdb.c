/*
 * Copyright (c) 2026 Bus Pirate (http://buspirate.com)
 * SPDX-License-Identifier: MIT
 */

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define BIO0 0
#define BP_PIN_MODE 1
#define CSR_DPC 0x7b1

typedef uint64_t absolute_time_t;
typedef struct {
    int swio_pin;
    int direction_pin;
} ch32_route_t;
typedef struct {
    uint32_t dummy[12];
} ch32_operation_t;

const uint8_t bio2bufiopin[8] = { 8, 9, 10, 11, 12, 13, 14, 15 };
const uint8_t bio2bufdirpin[8] = { 0, 1, 2, 3, 4, 5, 6, 7 };

static bool connected = true;
static uint8_t rx[128];
static uint8_t tx[128];
static uint32_t rx_read;
static uint32_t rx_write;
static uint32_t tx_write;
static uint32_t now_us;

static bool tud_cdc_n_connected(int port) {
    assert(port == 1);
    return connected;
}
static bool bin_rx_fifo_try_get(char* value) {
    if (rx_read == rx_write) return false;
    *value = (char)rx[rx_read++];
    return true;
}
static bool bin_tx_fifo_try_put(char value) {
    tx[tx_write++] = (uint8_t)value;
    return true;
}
static void system_bio_update_purpose_and_label(
    bool enable, uint8_t pin, int func, const char* label) {
    (void)enable; (void)pin; (void)func; (void)label;
}
static void bio_input(uint8_t pin) { (void)pin; }
static absolute_time_t make_timeout_time_us(uint32_t us) { return now_us + us; }
static bool time_reached(absolute_time_t time) { return now_us >= time; }
static bool ch32_debug_attach(const ch32_route_t* route, ch32_operation_t* operation) {
    (void)route; (void)operation; return true;
}
static bool ch32_debug_detach(ch32_operation_t* operation, bool reset) {
    (void)operation; (void)reset; return true;
}
static bool ch32_debug_halt(void) { return true; }
static bool ch32_debug_resume(void) { return true; }
static bool ch32_debug_step(ch32_operation_t* operation) { (void)operation; return true; }
static bool ch32_debug_reset(void) { return true; }
static bool ch32_debug_is_halted(void) { return true; }
static bool ch32_debug_read_register(uint32_t regno, uint32_t* value) {
    *value = regno == CSR_DPC ? 0x08000000u : regno;
    return true;
}
static bool ch32_debug_write_register(uint32_t regno, uint32_t value) {
    (void)regno; (void)value; return true;
}
static bool ch32_debug_read32(
    ch32_operation_t* operation, uint32_t address, uint32_t* value) {
    (void)operation; *value = 0x11223300u | (address & 0xffu); return true;
}
static bool ch32_debug_write32(
    ch32_operation_t* operation, uint32_t address, uint32_t value) {
    (void)operation; (void)address; (void)value; return true;
}
static bool ch32_debug_flash_begin(ch32_operation_t* operation) {
    (void)operation; return true;
}
static bool ch32_debug_flash_end(ch32_operation_t* operation) {
    (void)operation; return true;
}
static bool ch32_debug_flash_erase(
    ch32_operation_t* operation, uint32_t address, uint32_t length) {
    (void)operation; (void)address; (void)length; return true;
}
static bool ch32_debug_flash_program_page(
    ch32_operation_t* operation, uint32_t address,
    const uint8_t* data, uint32_t length) {
    (void)operation; (void)address; (void)data; (void)length; return true;
}

#include "picorvd_gdb_under_test.inc"

static void reset(void) {
    connected = true;
    rx_read = rx_write = tx_write = 0;
    now_us = 0;
    picorvd_gdb_setup();
    picorvd_gdb_service();
}

static void feed(const char* packet) {
    size_t length = strlen(packet);
    memcpy(&rx[rx_write], packet, length);
    rx_write += (uint32_t)length;
    picorvd_gdb_service();
}

static void feed_payload(const char* payload) {
    char packet[160];
    uint8_t checksum = 0;
    for (const char* cursor = payload; *cursor; cursor++) {
        checksum = (uint8_t)(checksum + (uint8_t)*cursor);
    }
    snprintf(packet, sizeof(packet), "$%s#%02X", payload, checksum);
    feed(packet);
}

static void test_stop_reason_and_bad_checksum(void) {
    reset();
    feed("$?#3f");
    assert(!memcmp(tx, "+$T05#B9", 8));
    assert(tx_write == 8);

    tx_write = 0;
    feed("+$?#00");
    assert(tx_write == 1 && tx[0] == '-');
}

static void test_query_and_ack(void) {
    reset();
    feed_payload("qSupported");
    assert(tx[0] == '+');
    assert(tx[1] == '$');
    assert(memchr(tx, '#', tx_write) != NULL);
}

static void test_flash_packets(void) {
    reset();
    feed_payload("vFlashErase:08000000,40");
    assert(tx[0] == '+');
    assert(memcmp(&tx[1], "$OK#", 4) == 0);
}

static void test_negative_ack_retransmits(void) {
    reset();
    feed("$?#3f");
    tx_write = 0;
    feed("-");
    assert(!memcmp(tx, "$T05#B9", 7));
}

int main(void) {
    test_stop_reason_and_bad_checksum();
    test_query_and_ack();
    test_flash_packets();
    test_negative_ack_retransmits();
    puts("PASS: PicoRVD GDB framing and core Apache02 command paths");
    return 0;
}
