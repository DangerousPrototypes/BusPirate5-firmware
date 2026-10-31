#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "pico/stdlib.h"
#include "pirate.h"
#include "pirate/hwuart_pio.h"
#include "pirate/bio.h"
#include "bpio_hduart.h"
#include "bpio_reader.h"
#include "bpio_transactions.h"

// Maximum bytes to read in async handler
#define BPIO_MAX_READ_SIZE 512

// HD UART transaction handler for BPIO
// Handles transmit and/or receive operations in response to DataRequest
uint32_t bpio_hwhduart_transaction(struct bpio_data_request_t *request, flatbuffers_uint8_vec_t data_write, uint8_t *data_read) {
    if (request->debug) printf("[HDUART] Performing transaction\r\n");

    // Transmit bytes if requested
    if (request->bytes_write > 0) {
        if (request->debug) printf("[HDUART] Writing %d bytes\r\n", request->bytes_write);
        for (uint32_t i = 0; i < request->bytes_write; i++) {
            hwuart_pio_write(flatbuffers_uint8_vec_at(data_write, i));
        }
    }

    // Receive bytes if requested
    if (request->bytes_read > 0) {
        if (request->debug) printf("[HDUART] Reading %d bytes\r\n", request->bytes_read);
        for (uint32_t i = 0; i < request->bytes_read; i++) {
            uint32_t timeout = 0xfffff; // ~1 second timeout
            uint32_t raw;
            uint8_t cooked;
            while (!hwuart_pio_read(&raw, &cooked)) {
                timeout--;
                if (!timeout) {
                    if (request->debug) printf("[HDUART] Read timeout at byte %d\r\n", i);
                    return true; // Error - timeout
                }
            }
            data_read[i] = cooked;
        }
    }

    return false; // Success
}

// HD UART async handler for BPIO
// Checks for unsolicited incoming PIO UART data and reads it into buffer
// Returns number of bytes read (0 if no data available)
uint32_t bpio_hwhduart_async_handler(uint8_t *data_read) {
    uint32_t raw;
    uint8_t cooked;

    // Check if PIO UART has data available
    if (!hwuart_pio_read(&raw, &cooked)) {
        return 0;
    }

    // Read first byte
    data_read[0] = cooked;
    uint32_t bytes_read = 1;

    // Drain all available data from PIO FIFO
    while (hwuart_pio_read(&raw, &cooked) && bytes_read < BPIO_MAX_READ_SIZE) {
        data_read[bytes_read++] = cooked;
    }

    return bytes_read;
}
