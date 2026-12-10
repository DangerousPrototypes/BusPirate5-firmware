/**
 * @file tap.c
 * @brief UART tap: forward data between two UARTs and show the traffic.
 * @details The UART mode port (M_UART_PORT, TX IO4 / RX IO5) and a second
 *          hardware UART on IO0 (TX) / IO1 (RX) are connected back to back.
 *          Every byte received on one side is sent out on the other side
 *          and shown in the terminal with its direction:
 *            '>'  received on IO5, sent on IO0
 *            '<'  received on IO1, sent on IO4
 *          The second UART uses the same baud rate and frame format as the
 *          UART mode. Forwarding always has priority over the display: bytes
 *          are only shown while the USB transmit FIFO has room, so a slow
 *          terminal never stalls the data path.
 *          Matches the dual RS232 plank: IO4-7 = DCE socket, IO0-3 = DTE plug.
 */

#include <stdio.h>
#include "pico/stdlib.h"
#include <stdint.h>
#include "hardware/uart.h"
#include "hardware/clocks.h"
#include "pirate.h"
#include "pirate/bio.h"
#include "system_config.h"
#include "command_struct.h"
#include "ui/ui_term.h"
#include "ui/ui_help.h"
#include "lib/bp_args/bp_cmd.h"
#include "bytecode.h"
#include "mode/hwuart.h"
#include "pirate/button.h"
#include "usb_rx.h"
#include "usb_tx.h"
#include "ui/ui_toolbar.h"

#define TAP_UART uart1
#define TAP_TX BIO0
#define TAP_RX BIO1

#define TAP_LOG_LEN 256u      // display backlog entries, power of two
#define TAP_FROM_TAP 0x100u   // log entry flag: byte was received on IO1
#define TAP_SHOW_MIN_FREE 64u // USB FIFO room needed to show one entry
#define TAP_HEX_PER_LINE 16u

static const char* const usage[] = { "tap\t[-x(hex)] [-t(oolbar)] [-h(elp)]",
                                     "Forward IO5->IO0 and IO1->IO4, show ASCII:%s tap",
                                     "Show traffic as HEX:%s tap -x",
                                     "Exit:%s press any key or the Bus Pirate button" };

static const bp_command_opt_t tap_opts[] = {
    { "hex", 'x', BP_ARG_NONE, NULL, T_HELP_UART_TAP_HEX },
    { "toolbar", 't', BP_ARG_NONE, NULL, T_HELP_UART_TAP_TOOLBAR },
    { 0 }
};

const bp_command_def_t uart_tap_def = {
    .name = "tap",
    .description = T_HELP_UART_TAP,
    .actions = NULL,
    .action_count = 0,
    .opts = tap_opts,
    .usage = usage,
    .usage_count = count_of(usage),
};

static const char tap_pin_labels[][5] = { "TX2>", "RX2<" };

// bytes waiting to be shown; forwarding never waits for this
typedef struct {
    uint16_t entry[TAP_LOG_LEN];
    uint32_t head; // free running
    uint32_t tail; // free running
    uint32_t not_shown;
} tap_log_t;

// display state
typedef struct {
    bool hex;
    int dir;          // direction of the current line, -1 = none yet
    bool line_done;   // next byte starts a new line
    uint32_t in_line; // bytes on the current line (hex)
} tap_view_t;

static void tap_log_add(tap_log_t* log, uint16_t e) {
    if (log->head - log->tail >= TAP_LOG_LEN) {
        log->not_shown++;
        return;
    }
    log->entry[log->head % TAP_LOG_LEN] = e;
    log->head++;
}

static bool tap_log_get(tap_log_t* log, uint16_t* e) {
    if (log->head == log->tail) {
        return false;
    }
    *e = log->entry[log->tail % TAP_LOG_LEN];
    log->tail++;
    return true;
}

static void tap_show(tap_view_t* v, uint16_t e) {
    int dir = (e & TAP_FROM_TAP) ? 1 : 0;
    uint8_t c = (uint8_t)e;

    if (dir != v->dir || v->line_done || (v->hex && v->in_line >= TAP_HEX_PER_LINE)) {
        printf(
            "\r\n%s%c%s ", dir ? ui_term_color_notice() : ui_term_color_info(), dir ? '<' : '>', ui_term_color_reset());
        v->dir = dir;
        v->line_done = false;
        v->in_line = 0;
    }

    if (v->hex) {
        printf("%02X ", c);
        v->in_line++;
        return;
    }

    switch (c) {
        case '\r':
            printf("\\r");
            break;
        case '\n':
            printf("\\n");
            v->line_done = true;
            break;
        case '\t':
            printf("\\t");
            break;
        case '\\':
            printf("\\\\");
            break;
        default:
            if (c >= 0x20 && c < 0x7f) {
                printf("%c", c);
            } else {
                printf("\\x%02X", c);
            }
            break;
    }
}

// set up the tap UART with exactly the baud divisors and frame format of the mode UART
static uint32_t tap_uart_init(void) {
    uart_init(TAP_UART, 115200); // reset and enable, divisors are replaced below
    uart_hw_t* dst = uart_get_hw(TAP_UART);
    uart_hw_t* src = uart_get_hw(M_UART_PORT);
    hw_clear_bits(&dst->cr, UART_UARTCR_UARTEN_BITS);
    dst->ibrd = src->ibrd;
    dst->fbrd = src->fbrd;
    dst->lcr_h = src->lcr_h; // also latches the divisors
    hw_set_bits(&dst->cr, UART_UARTCR_UARTEN_BITS);
    // baud = 4 * clk_peri / (64 * ibrd + fbrd)
    return (uint32_t)((4ull * clock_get_hz(clk_peri)) / (64u * dst->ibrd + dst->fbrd));
}

void uart_tap_handler(struct command_result* res) {
    if (bp_cmd_help_check(&uart_tap_def, res->help_flag)) {
        return;
    }
    if (!ui_help_check_vout_vref()) {
        return;
    }
    if (system_config.pin_labels[TAP_TX + 1] != 0 || system_config.pin_labels[TAP_RX + 1] != 0) {
        printf("%s%s%s\r\n", ui_term_color_error(), GET_T(T_UART_TAP_PIN_IN_USE), ui_term_color_reset());
        res->error = true;
        return;
    }

    tap_view_t view = { .hex = bp_cmd_find_flag(&uart_tap_def, 'x'), .dir = -1 };
    tap_log_t log = { 0 };

    bool toolbar_paused = !bp_cmd_find_flag(&uart_tap_def, 't');
    if (toolbar_paused) {
        toolbar_pause_updates();
    }

    uint32_t baud = tap_uart_init();
    // hand the pins to the UART before the TX buffer drives the line,
    // otherwise the line is low for a moment and the far side sees a 0x00
    bio_set_function(TAP_TX, GPIO_FUNC_UART);
    bio_set_function(TAP_RX, GPIO_FUNC_UART);
    bio_buf_input(TAP_RX);
    bio_buf_output(TAP_TX);
    system_bio_update_purpose_and_label(true, TAP_TX, BP_PIN_MODE, tap_pin_labels[0]);
    system_bio_update_purpose_and_label(true, TAP_RX, BP_PIN_MODE, tap_pin_labels[1]);

    printf("%s%s: %u %s%s\r\n",
           ui_term_color_notice(),
           GET_T(T_UART_ACTUAL_SPEED_BAUD),
           baud,
           GET_T(T_UART_BAUD),
           ui_term_color_reset());
    printf("%s%s%s\r\n", ui_term_color_notice(), GET_T(T_HELP_UART_TAP_EXIT), ui_term_color_reset());

    // drop glitch bytes from the pin setup, and stale bytes that arrived
    // before the tap started (e.g. after switching VOUT on)
    busy_wait_ms(10);
    while (uart_is_readable(TAP_UART)) {
        (void)uart_getc(TAP_UART);
    }
    while (uart_is_readable(M_UART_PORT)) {
        (void)uart_getc(M_UART_PORT);
    }

    bio_put(M_UART_RTS, 0); // ready to receive, as in bridge
    while (true) {
        // Never block: move at most one byte per direction and pass, and only
        // when the other side has room. A blocking write here starves the
        // other direction and the exit check, e.g. when the sender is slightly
        // faster than our TX or when CTS holds the mode UART back.
        if (uart_is_readable(M_UART_PORT) && uart_is_writable(TAP_UART)) {
            uint8_t c = (uint8_t)uart_getc(M_UART_PORT);
            uart_putc_raw(TAP_UART, (char)c);
            tap_log_add(&log, c);
        }
        if (uart_is_readable(TAP_UART) && uart_is_writable(M_UART_PORT)) {
            uint8_t c = (uint8_t)uart_getc(TAP_UART);
            uart_putc_raw(M_UART_PORT, (char)c);
            tap_log_add(&log, TAP_FROM_TAP | c);
        }

        uint16_t e;
        if (tx_fifo_free() >= TAP_SHOW_MIN_FREE && tap_log_get(&log, &e)) {
            tap_show(&view, e);
        }

        char key;
        if (rx_fifo_try_get(&key) || button_get(0)) {
            break;
        }
    }
    bio_put(M_UART_RTS, 1);

    uart_deinit(TAP_UART);
    bio_set_function(TAP_TX, GPIO_FUNC_SIO);
    bio_set_function(TAP_RX, GPIO_FUNC_SIO);
    bio_input(TAP_TX);
    bio_input(TAP_RX);
    system_bio_update_purpose_and_label(false, TAP_TX, BP_PIN_MODE, 0);
    system_bio_update_purpose_and_label(false, TAP_RX, BP_PIN_MODE, 0);

    // show what is still queued
    uint16_t e;
    while (tap_log_get(&log, &e)) {
        tap_show(&view, e);
    }
    printf("\r\n");
    if (log.not_shown) {
        printf("%s%u %s%s\r\n",
               ui_term_color_warning(),
               log.not_shown,
               GET_T(T_UART_TAP_NOT_SHOWN),
               ui_term_color_reset());
    }

    if (toolbar_paused) {
        toolbar_resume_updates();
    }
}
