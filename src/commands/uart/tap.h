/**
 * @file tap.h
 * @brief UART tap command interface.
 * @details Forwards data between the UART mode port and a second UART,
 *          and shows the traffic in both directions.
 */

/**
 * @brief UART tap: forward and show traffic between two UARTs.
 * @param res  Command result structure
 */
void uart_tap_handler(struct command_result* res);

extern const struct bp_command_def uart_tap_def;
