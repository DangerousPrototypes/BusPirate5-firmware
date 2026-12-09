/**
 * @file shift.c
 * @brief 74HC595 shift register control implementation.
 * @details Controls 16-bit I/O expansion using two cascaded 74HC595 shift registers.
 *          Used on BP5 revisions with cascaded 74HC595s for hardware control:
 *          - Display backlight and reset
 *          - PSU current limit control and fuse reset
 *          - Analog multiplexer channel selection
 *          
 *          Data format: 2 bytes (16 bits) sent MSB first via SPI
 *          Latch timing: Pulse SHIFT_LATCH high to update outputs
 *          Speed: Temporarily selects BP_SPI_SHIFT_SPEED and restores the prior rate
 */

#include "pico/stdlib.h"
#include "hardware/spi.h"
#include "hardware/clocks.h"
#include "pirate.h"
#include "pirate/shift.h"

// spi_set_baudrate() searches for the clock divider on every call, about 80 us
// on the RP2040. The expander is updated frequently during pin voltage sweeps,
// so cache the shift-register divider registers and recompute them only when
// clk_peri changes.
typedef struct {
    uint baudrate;
    uint32_t freq_in; // clk_peri the registers were computed for, 0 = not yet
    uint32_t cpsr;
    uint32_t cr0_scr;
} spi_rate_t;

static spi_rate_t shift_rate = { .baudrate = BP_SPI_SHIFT_SPEED };

static void spi_apply_rate(spi_inst_t* spi, spi_rate_t* rate, uint32_t* previous_cpsr, uint32_t* previous_cr0_scr) {
    *previous_cpsr = spi_get_hw(spi)->cpsr;
    *previous_cr0_scr = spi_get_hw(spi)->cr0 & SPI_SSPCR0_SCR_BITS;

    uint32_t freq_in = clock_get_hz(clk_peri);
    if (rate->freq_in != freq_in) {
        spi_set_baudrate(spi, rate->baudrate);
        rate->cpsr = spi_get_hw(spi)->cpsr;
        rate->cr0_scr = spi_get_hw(spi)->cr0 & SPI_SSPCR0_SCR_BITS;
        rate->freq_in = freq_in;
        return;
    }
    // Same register sequence as spi_set_baudrate(), without the divider search.
    uint32_t enable_mask = spi_get_hw(spi)->cr1 & SPI_SSPCR1_SSE_BITS;
    hw_clear_bits(&spi_get_hw(spi)->cr1, SPI_SSPCR1_SSE_BITS);
    spi_get_hw(spi)->cpsr = rate->cpsr;
    hw_write_masked(&spi_get_hw(spi)->cr0, rate->cr0_scr, SPI_SSPCR0_SCR_BITS);
    hw_set_bits(&spi_get_hw(spi)->cr1, enable_mask);
}

static void spi_restore_rate(spi_inst_t* spi, uint32_t cpsr, uint32_t cr0_scr) {
    uint32_t enable_mask = spi_get_hw(spi)->cr1 & SPI_SSPCR1_SSE_BITS;
    hw_clear_bits(&spi_get_hw(spi)->cr1, SPI_SSPCR1_SSE_BITS);
    spi_get_hw(spi)->cpsr = cpsr;
    hw_write_masked(&spi_get_hw(spi)->cr0, cr0_scr, SPI_SSPCR0_SCR_BITS);
    hw_set_bits(&spi_get_hw(spi)->cr1, enable_mask);
}

void shift_init(void) {
    gpio_set_function(SHIFT_EN, GPIO_FUNC_SIO);
    gpio_put(SHIFT_EN, 1); // active low
    gpio_set_dir(SHIFT_EN, GPIO_OUT);

    gpio_set_function(SHIFT_LATCH, GPIO_FUNC_SIO);
    gpio_put(SHIFT_LATCH, 0);
    gpio_set_dir(SHIFT_LATCH, GPIO_OUT);
}

void shift_output_enable(bool enable) {
    if (enable) {
        gpio_put(SHIFT_EN, 0); // active low, enable shift register outputs
    } else {
        gpio_put(SHIFT_EN, 1); // high, disable shift register outputs
    }
    busy_wait_us(5);
}

void shift_write_wait(uint8_t* level, uint8_t* direction) {
    (void)direction;

    uint32_t previous_cpsr;
    uint32_t previous_cr0_scr;
    uint8_t spi_data[SHIFT_REG_COUNT] = { level[1], level[0] };

    spi_busy_wait(true);
    spi_apply_rate(BP_SPI_PORT, &shift_rate, &previous_cpsr, &previous_cr0_scr);
    spi_write_blocking(BP_SPI_PORT, spi_data, count_of(spi_data));
    gpio_put(SHIFT_LATCH, 1);
    busy_wait_us(1);
    gpio_put(SHIFT_LATCH, 0);
    spi_restore_rate(BP_SPI_PORT, previous_cpsr, previous_cr0_scr);
    spi_busy_wait(false);
}
