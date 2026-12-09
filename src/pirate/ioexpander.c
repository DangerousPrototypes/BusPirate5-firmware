/**
 * @file ioexpander.c
 * @brief Hardware-independent control for the onboard I/O expander.
 * @details This layer owns the complete two-byte output-level and direction state.
 *          Byte 0 is the low byte of the logical 16-bit value, and byte 1 is the
 *          high byte. Backends receive the complete state after each update.
 */

#include <stdio.h>
#include "pico/stdlib.h"
#include "pirate.h"

/// @brief Backend operations selected at compile time for the target board.
struct ioexp_func_t {
    void (*init)(void);
    void (*output_enable)(bool enable);
    void (*clear_set)(uint8_t *level, uint8_t *direction);
    void (*interrupt_enable)(uint16_t mask);
    bool (*read_bit)(uint16_t bit);
};

#if BP_HW_IOEXP_SPI
    #include "pirate/shift.h"
    static const struct ioexp_func_t ioexp_func = {
        .init = shift_init,
        .output_enable = shift_output_enable,
        .clear_set = shift_write_wait,
        .interrupt_enable = 0x00,
        .read_bit = 0x00,
    };
#elif BP_HW_IOEXP_I2C
    #include "pirate/xl9555.h"
    static const struct ioexp_func_t ioexp_func = {
        .init = xl9555_init,
        .output_enable = xl9555_output_enable,
        .clear_set = xl9555_write_wait,
        .interrupt_enable = xl9555_interrupt_enable,
        .read_bit = xl9555_read_bit,
    };
#else
    #error "Platform not specified in ioexpander.c"
#endif


/// @brief Initialize the board-selected I/O expander backend.
/// @return None
void ioexp_init(void) {
    ioexp_func.init();
}

/// @brief Enable or disable the expander outputs.
/// @param enable true to enable outputs, false to disable or tri-state outputs
/// @return None
void ioexp_output_enable(bool enable) {
    ioexp_func.output_enable(enable);
}

/// @brief Expander direction state, with byte 0 low and byte 1 high.
static uint8_t ioexp_dir[2] = { 0xff, 0xff };

/// @brief Expander output-level state, with byte 0 low and byte 1 high.
static uint8_t ioexp_level[2] = { 0, 0 };

/// @brief Replace one direction register byte and update the expander.
/// @param reg register index; 0 selects the low byte and 1 selects the high byte
/// @param value direction byte, where 1 selects input and 0 selects output
/// @return None
void ioexp_write_register_dir(bool reg, uint8_t value) {
    ioexp_dir[reg] = value;
    ioexp_func.clear_set(ioexp_level, ioexp_dir);
}

/// @brief Replace one output-level register byte and update the expander.
/// @param reg register index; 0 selects the low byte and 1 selects the high byte
/// @param value output-level byte to write
/// @return None
void ioexp_write_register_level(bool reg, uint8_t value) {
    ioexp_level[reg] = value;
    ioexp_func.clear_set(ioexp_level, ioexp_dir);
}

/// @brief Update expander input and output direction masks.
/// @param input bit mask of signals to configure as inputs
/// @param output bit mask of signals to configure as outputs
/// @note Input is dominant when the same bit appears in both masks.
/// @return None
void ioexp_in_out(uint16_t input, uint16_t output) {
    ioexp_dir[0] &= ~((uint8_t)output);
    ioexp_dir[1] &= ~((uint8_t)(output >> 8));
    ioexp_dir[0] |= (uint8_t)input;
    ioexp_dir[1] |= (uint8_t)(input >> 8);
    ioexp_func.clear_set(ioexp_level, ioexp_dir);
}

/// @brief Clear and then set logical expander output bits.
/// @param clear_bits bit mask of outputs to clear
/// @param set_bits bit mask of outputs to set
/// @note Unspecified output bits retain their previous state.
/// @return None
void ioexp_clear_set(uint16_t clear_bits, uint16_t set_bits) {
    ioexp_level[0] &= ~((uint8_t)clear_bits);
    ioexp_level[1] &= ~((uint8_t)(clear_bits >> 8));
    ioexp_level[0] |= (uint8_t)set_bits;
    ioexp_level[1] |= (uint8_t)(set_bits >> 8);
    ioexp_func.clear_set(ioexp_level, ioexp_dir);
}

/// @brief Enable interrupts for the supplied expander input mask.
/// @param mask logical input bit mask to enable
/// @note Not implemented by output-only backends such as the SPI 74HC595.
/// @return None
void ioexp_interrupt_enable(uint16_t mask) {
    ioexp_func.interrupt_enable(mask);
}

/// @brief Read one logical expander input bit.
/// @param read_bit expander bit mask to read
/// @note Not implemented by output-only backends such as the SPI 74HC595.
/// @return true when the selected input bit is high; false otherwise
bool ioexp_read_bit(uint16_t read_bit) {
    return ioexp_func.read_bit(read_bit);
}
