/**
 * @file shift.h
 * @brief 74HC595 shift register control interface.
 * @details Controls two cascaded 74HC595 shift registers via SPI for I/O expansion.
 *          Provides 16 output pins for controlling hardware like backlight, reset,
 *          PSU enable, current control, and analog multiplexer selection.
 *          Used on BP5 revisions with cascaded SPI shift registers.
 */

/**
 * @brief Initialize shift register control pins (enable, latch).
 * @note Does not initialize SPI - that must be done separately.
 */
void shift_init(void);

/**
 * @brief Enable or disable shift register outputs.
 * @param enable  true to enable outputs, false to tri-state all outputs
 */
void shift_output_enable(bool enable);

/**
 * @brief Write the current expander level to the shift registers.
 * @param level      Two bytes ordered low register then high register
 * @param direction  Unused for output-only 74HC595 devices
 */
void shift_write_wait(uint8_t* level, uint8_t* direction);
