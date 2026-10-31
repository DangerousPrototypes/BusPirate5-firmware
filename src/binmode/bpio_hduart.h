/**
 * @file bpio_hduart.h
 * @brief BPIO half-duplex UART protocol transaction handler.
 * @details Provides binary protocol half-duplex UART transaction and async handling.
 */

#ifndef BPIO_HDUART_H
#define BPIO_HDUART_H

#include <stdint.h>
#include <stdbool.h>
#include "bpio_reader.h"

// Forward declaration of the request structure (defined in bpio_transactions.h)
struct bpio_data_request_t;

/**
 * @brief Half-duplex UART configure for BPIO.
 * @param bpio_mode_config  Configuration structure
 * @return                  true on success, false on failure
 */
bool bpio_hwhduart_configure(bpio_mode_configuration_t *bpio_mode_config);

/**
 * @brief Half-duplex UART transaction handler for BPIO.
 * @param request     Transaction request structure
 * @param data_write  Data to transmit
 * @param data_read   Buffer for received data
 * @return            0 on success, nonzero on error
 */
uint32_t bpio_hwhduart_transaction(struct bpio_data_request_t *request, flatbuffers_uint8_vec_t data_write, uint8_t *data_read);

/**
 * @brief Half-duplex UART async handler for BPIO (unsolicited incoming data).
 * @param data_read  Buffer for received data
 * @return           Number of bytes received
 */
uint32_t bpio_hwhduart_async_handler(uint8_t *data_read);

#endif // BPIO_HDUART_H
