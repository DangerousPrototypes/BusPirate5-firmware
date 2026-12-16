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

const uint8_t bio2bufiopin[8] = { 8, 9, 10, 11, 12, 13, 14, 15 };
const uint8_t bio2bufdirpin[8] = { 0, 1, 2, 3, 4, 5, 6, 7 };

static bool cdc_connected = true;
static bool swio_start_ok = true;
static bool swio_write_ok = true;
static bool swio_read_ok = true;
static uint32_t swio_read_value;
static uint32_t swio_write_address;
static uint32_t swio_write_value;
static uint32_t swio_read_address;
static unsigned target_power_calls;
static unsigned pullup_enable_calls;
static unsigned pullup_disable_calls;
static float target_power_voltage;
static bool setup_claimed;
static bool setup_released;
static uint8_t rx_data[32];
static uint32_t rx_read_index;
static uint32_t rx_write_index;
static uint8_t tx_data[32];
static uint32_t tx_write_index;

static bool tud_cdc_n_connected(int port) {
    assert(port == 1);
    return cdc_connected;
}

static bool bin_rx_fifo_try_get(uint8_t* value) {
    if (rx_read_index == rx_write_index) {
        return false;
    }
    *value = rx_data[rx_read_index++];
    return true;
}

static void bin_tx_fifo_put(uint8_t value) {
    tx_data[tx_write_index++] = value;
}

static uint32_t psu_enable(float voltage, float current, bool enable, uint32_t timeout) {
    (void)current;
    (void)enable;
    (void)timeout;
    target_power_calls++;
    target_power_voltage = voltage;
    return 0;
}

static void psu_disable(void) {
    target_power_calls++;
}

static void pullup_enable(void) {
    pullup_enable_calls++;
}

static void pullup_disable(void) {
    pullup_disable_calls++;
}

static void bio_input(uint8_t bio) {
    assert(bio == BIO0);
}

static void system_bio_update_purpose_and_label(
    bool enable, uint8_t bio, int func, const char* label) {
    assert(bio == BIO0);
    assert(func == BP_PIN_MODE);
    assert(enable ? (label != NULL) : (label == NULL));
    setup_claimed |= enable;
    setup_released |= !enable;
}

static bool ch32vswio_start(int pin, int dirpin) {
    assert(pin == bio2bufiopin[BIO0]);
    assert(dirpin == bio2bufdirpin[BIO0]);
    return swio_start_ok;
}

static void ch32vswio_cleanup(void) {
}

static bool ch32vswio_put_ex(uint32_t address, uint32_t value) {
    swio_write_address = address;
    swio_write_value = value;
    return swio_write_ok;
}

static bool ch32vswio_get_ex(uint32_t address, uint32_t* value) {
    swio_read_address = address;
    *value = swio_read_value;
    return swio_read_ok;
}

#include "ardulink_binmode_under_test.inc"

static void reset_fixture(void) {
    cdc_connected = true;
    swio_start_ok = true;
    swio_write_ok = true;
    swio_read_ok = true;
    swio_read_value = 0;
    swio_write_address = 0;
    swio_write_value = 0;
    swio_read_address = 0;
    target_power_calls = 0;
    pullup_enable_calls = 0;
    pullup_disable_calls = 0;
    target_power_voltage = 0.0f;
    setup_claimed = false;
    setup_released = false;
    rx_read_index = 0;
    rx_write_index = 0;
    tx_write_index = 0;
    memset(rx_data, 0, sizeof(rx_data));
    memset(tx_data, 0, sizeof(tx_data));
    arduino_ch32v003_setup();
}

static void receive(const uint8_t* data, uint32_t length) {
    for (uint32_t index = 0; index < length; index++) {
        rx_data[rx_write_index++] = data[index];
    }
}

static void service_all(void) {
    while (rx_read_index != rx_write_index) {
        arduino_ch32v003();
    }
}

static void test_startup_and_test_command(void) {
    reset_fixture();
    arduino_ch32v003();
    assert(tx_write_index == 1 && tx_data[0] == '!');
    receive((const uint8_t*)"?", 1);
    arduino_ch32v003();
    assert(tx_write_index == 2 && tx_data[1] == '+');
}

static void test_fragmented_write_and_little_endian_value(void) {
    reset_fixture();
    arduino_ch32v003();
    receive((const uint8_t*)"w", 1);
    arduino_ch32v003();
    uint8_t argument[] = { 0x17, 0x78, 0x56, 0x34, 0x12 };
    for (uint32_t index = 0; index < sizeof(argument); index++) {
        receive(&argument[index], 1);
        arduino_ch32v003();
    }
    assert(swio_write_address == 0x17);
    assert(swio_write_value == 0x12345678);
    assert(tx_data[1] == '+');
}

static void test_read_and_power_commands(void) {
    reset_fixture();
    arduino_ch32v003();
    swio_read_value = 0x89abcdef;
    receive((const uint8_t*)"r", 1);
    service_all();
    receive((const uint8_t*)"\x7f", 1);
    service_all();
    assert(swio_read_address == 0x7f);
    assert(tx_data[1] == 0xef && tx_data[2] == 0xcd);
    assert(tx_data[3] == 0xab && tx_data[4] == 0x89);

    receive((const uint8_t*)"pP", 2);
    service_all();
    assert(target_power_calls == 2);
    assert(pullup_enable_calls == 1);
    assert(pullup_disable_calls == 1);
    assert(target_power_voltage == 5.0f);
    assert(tx_data[5] == '+' && tx_data[6] == '+');
}

static void test_failures_and_cleanup(void) {
    reset_fixture();
    arduino_ch32v003();
    swio_start_ok = false;
    receive((const uint8_t*)"?", 1);
    arduino_ch32v003();
    assert(tx_write_index == 1);

    swio_read_ok = false;
    receive((const uint8_t*)"r\x04", 2);
    service_all();
    assert(tx_write_index == 1);

    arduino_ch32v003_cleanup();
    assert(setup_claimed && setup_released);
    assert(target_power_calls == 1);
    assert(pullup_disable_calls == 1);
}

static void test_disconnect_restarts_protocol(void) {
    reset_fixture();
    arduino_ch32v003();
    cdc_connected = false;
    arduino_ch32v003();
    cdc_connected = true;
    arduino_ch32v003();
    assert(tx_data[0] == '!' && tx_data[1] == '!');
}

int main(void) {
    test_startup_and_test_command();
    test_fragmented_write_and_little_endian_value();
    test_read_and_power_commands();
    test_failures_and_cleanup();
    test_disconnect_restarts_protocol();
    puts("PASS: CH32 Ardulink binmode protocol and fragmented PIO commands");
    return 0;
}
