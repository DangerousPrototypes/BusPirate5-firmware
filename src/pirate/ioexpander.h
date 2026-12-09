/**
 * @file ioexpander.h
 * @brief Hardware-independent onboard I/O expander interface.
 * @details The implementation owns the complete two-byte output-level and
 *          direction state. Public 16-bit masks use bit 0 as the least
 *          significant output and bit 15 as the most significant output.
 */

/// @brief Initialize the board-selected I/O expander backend.
/// @return None
void ioexp_init(void);

/// @brief Enable or disable the expander outputs.
/// @param enable true to enable outputs, false to disable or tri-state outputs
/// @return None
void ioexp_output_enable(bool enable);

/// @brief Clear and then set logical expander output bits.
/// @param clear_bits bit mask of outputs to clear
/// @param set_bits bit mask of outputs to set
/// @return None
void ioexp_clear_set(uint16_t clear_bits, uint16_t set_bits);

/// @brief Update expander input and output direction masks.
/// @param input bit mask of signals to configure as inputs
/// @param output bit mask of signals to configure as outputs
/// @return None
void ioexp_in_out(uint16_t input, uint16_t output);

/// @brief Enable interrupts for the supplied expander input mask.
/// @param mask logical input bit mask to enable
/// @return None
void ioexp_interrupt_enable(uint16_t mask);

/// @brief Read one logical expander input bit.
/// @param read_bit expander bit mask to read
/// @return true when the selected input bit is high; false otherwise
bool ioexp_read_bit(uint16_t read_bit);

/// @brief Replace one direction register byte and update the expander.
/// @param reg register index; 0 selects the low byte and 1 selects the high byte
/// @param value direction byte, where 1 selects input and 0 selects output
/// @return None
void ioexp_write_register_dir(bool reg, uint8_t value);

/// @brief Replace one output-level register byte and update the expander.
/// @param reg register index; 0 selects the low byte and 1 selects the high byte
/// @param value output-level byte to write
/// @return None
void ioexp_write_register_level(bool reg, uint8_t value);