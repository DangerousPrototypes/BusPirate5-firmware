#include <stdio.h>
#include "pico/stdlib.h"
#include <stdint.h>
#include "pirate.h"
#include "swio.h"
#include "pirate/bio.h"
#include "swio.h"
#include "pirate/psu.h"
#include "pirate/pullup.h"
#include "system_config.h"

#include "usb_rx.h"
#include "usb_tx.h"
#include "tusb.h"
#include "lib/picorvd/picoswio.h"

void target_power(int x){
    if (x) {
        psu_enable(3.3f,0.0f,true, 100);
        pullup_enable();
    } else {
        pullup_disable();
        psu_disable();
    }
}

#define PROTOCOL_START     '!'
#define PROTOCOL_ACK       '+'
#define PROTOCOL_TEST      '?'
#define PROTOCOL_POWER_ON  'p'
#define PROTOCOL_POWER_OFF 'P'
#define PROTOCOL_WRITE_REG 'w'
#define PROTOCOL_READ_REG  'r'

const char arduino_ch32v003_name[] = "Ardulink CH32 programmer for ch32fun";

enum ch32_binmode_state {
    CH32_BINMODE_IDLE,
    CH32_BINMODE_WRITE_REG,
    CH32_BINMODE_WRITE_VALUE,
    CH32_BINMODE_READ_REG,
};

enum ch32_binmode_flag {
    CH32_BINMODE_STARTED = 1u << 0,
};

static uint32_t ch32_binmode_flags;
static enum ch32_binmode_state ch32_binmode_state;
static uint8_t ch32_binmode_register;
static uint32_t ch32_binmode_value;
static uint8_t ch32_binmode_value_bytes;

/**
 * @brief Initialize the Ardulink CH32 binary mode pin and parser state.
 */
void arduino_ch32v003_setup(void) {
    system_bio_update_purpose_and_label(true, BIO0, BP_PIN_MODE, "SWIO");
    bio_input(BIO0);
    ch32_binmode_state = CH32_BINMODE_IDLE;
    ch32_binmode_flags = 0;
}

/**
 * @brief Release SWIO and target power owned by the Ardulink binary mode.
 */
void arduino_ch32v003_cleanup(void) {
    ch32vswio_cleanup();
    target_power(0);
    bio_input(BIO0);
    system_bio_update_purpose_and_label(false, BIO0, BP_PIN_MODE, 0);
}

/**
 * @brief Service the Arduino CH32V003 SWIO/Ardulink byte protocol.
 */
void arduino_ch32v003(void) {
    if (!tud_cdc_n_connected(1)) {
        ch32_binmode_flags &= ~CH32_BINMODE_STARTED;
        ch32_binmode_state = CH32_BINMODE_IDLE;
        return;
    }
    if ((ch32_binmode_flags & CH32_BINMODE_STARTED) == 0) {
        bin_tx_fifo_put(PROTOCOL_START);
        ch32_binmode_flags |= CH32_BINMODE_STARTED;
    }

    uint8_t c;
    if (bin_rx_fifo_try_get(&c)) {
        if (ch32_binmode_state == CH32_BINMODE_WRITE_REG) {
            ch32_binmode_register = c;
            ch32_binmode_value = 0;
            ch32_binmode_value_bytes = 0;
            ch32_binmode_state = CH32_BINMODE_WRITE_VALUE;
            return;
        }
        if (ch32_binmode_state == CH32_BINMODE_WRITE_VALUE) {
            ch32_binmode_value |= (uint32_t)c << (8u * ch32_binmode_value_bytes);
            ch32_binmode_value_bytes++;
            if (ch32_binmode_value_bytes == 4) {
                if (ch32vswio_put_ex(ch32_binmode_register, ch32_binmode_value)) {
                    bin_tx_fifo_put(PROTOCOL_ACK);
                }
                ch32_binmode_state = CH32_BINMODE_IDLE;
            }
            return;
        }
        if (ch32_binmode_state == CH32_BINMODE_READ_REG) {
            uint32_t value;
            if (ch32vswio_get_ex(c, &value)) {
                for (uint8_t i = 0; i < 4; i++) {
                    bin_tx_fifo_put((uint8_t)(value >> (8u * i)));
                }
            }
            ch32_binmode_state = CH32_BINMODE_IDLE;
            return;
        }

        switch (c) {
            case PROTOCOL_TEST:
                if (ch32vswio_start(bio2bufiopin[BIO0], bio2bufdirpin[BIO0])) {
                    bin_tx_fifo_put(PROTOCOL_ACK);
                }
                break;
            case PROTOCOL_POWER_ON:
                target_power(1);
                bin_tx_fifo_put(PROTOCOL_ACK);
                break;
            case PROTOCOL_POWER_OFF:
                target_power(0);
                bin_tx_fifo_put(PROTOCOL_ACK);
                break;
            case PROTOCOL_WRITE_REG:
                ch32_binmode_state = CH32_BINMODE_WRITE_REG;
                break;
            case PROTOCOL_READ_REG:
                ch32_binmode_state = CH32_BINMODE_READ_REG;
                break;
        }
    }
}
