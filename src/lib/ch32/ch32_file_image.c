/*
 * Copyright (c) 2026 Bus Pirate (http://buspirate.com)
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "fatfs/ff.h"
#include "lib/ch32/ch32_file_image.h"

/**
 * @brief Convert one hexadecimal character into a nibble.
 */
static bool ch32_hex_nibble(char value, uint8_t* nibble) {
    if ((value >= '0') && (value <= '9')) {
        *nibble = (uint8_t)(value - '0');
        return true;
    }
    if ((value >= 'A') && (value <= 'F')) {
        *nibble = (uint8_t)(value - 'A' + 10);
        return true;
    }
    if ((value >= 'a') && (value <= 'f')) {
        *nibble = (uint8_t)(value - 'a' + 10);
        return true;
    }
    return false;
}

/**
 * @brief Read and decode one byte from an Intel HEX stream.
 */
static bool ch32_hex_stream_byte(FIL* file, uint8_t* value) {
    uint8_t high;
    uint8_t low;
    char text[2];
    UINT bytes_read;
    if ((f_read(file, &text[0], 1, &bytes_read) != FR_OK) || !bytes_read ||
        (f_read(file, &text[1], 1, &bytes_read) != FR_OK) || !bytes_read ||
        !ch32_hex_nibble(text[0], &high) || !ch32_hex_nibble(text[1], &low)) {
        return false;
    }
    *value = (uint8_t)((high << 4) | low);
    return true;
}

/**
 * @brief Parse an Intel HEX file while optionally filling a requested range.
 *
 * The file is rescanned for each requested chunk, keeping RAM use bounded.
 */
static bool ch32_hex_read_record(
    const ch32_file_image_context_t* context,
    uint32_t requested_address,
    uint8_t* buffer,
    uint32_t length,
    uint32_t base_address,
    uint32_t* covered,
    uint32_t* minimum_address,
    uint32_t* maximum_address) {
    FIL file;
    if (f_open(&file, context->filename, FA_READ) != FR_OK) {
        return false;
    }

    uint32_t segment_base = 0;
    bool absolute_address = false;
    bool found_eof = false;
    bool result = true;
    *covered = 0;
    *minimum_address = UINT32_MAX;
    *maximum_address = 0;

    while (result && !found_eof && !f_eof(&file)) {
        char marker;
        UINT bytes_read;
        do {
            if ((f_read(&file, &marker, 1, &bytes_read) != FR_OK) || !bytes_read) {
                result = false;
                break;
            }
        } while ((marker == '\r') || (marker == '\n'));
        if (!result || (marker != ':')) {
            result = false;
            break;
        }

        uint8_t data_length;
        uint8_t address_high;
        uint8_t address_low;
        uint8_t record_type;
        uint8_t checksum = 0;
        if (!ch32_hex_stream_byte(&file, &data_length) ||
            !ch32_hex_stream_byte(&file, &address_high) ||
            !ch32_hex_stream_byte(&file, &address_low) ||
            !ch32_hex_stream_byte(&file, &record_type)) {
            result = false;
            break;
        }

        uint8_t record[256];
        for (uint32_t i = 0; i < data_length + 1u; i++) {
            if (!ch32_hex_stream_byte(&file, &record[i])) {
                result = false;
                break;
            }
        }
        if (!result) {
            break;
        }
        checksum = (uint8_t)(data_length + address_high + address_low + record_type);
        for (uint32_t i = 0; i < data_length + 1u; i++) {
            checksum = (uint8_t)(checksum + record[i]);
        }
        if (checksum != 0) {
            result = false;
            break;
        }

        uint32_t address = ((uint32_t)address_high << 8) | address_low;
        switch (record_type) {
            case 0x00:
                address += absolute_address ? segment_base : base_address;
                if (data_length) {
                    if (address < *minimum_address) {
                        *minimum_address = address;
                    }
                    if ((address + data_length) > *maximum_address) {
                        *maximum_address = address + data_length;
                    }
                }
                for (uint32_t i = 0; i < data_length; i++) {
                    uint32_t byte_address = address + i;
                    if ((byte_address >= requested_address) &&
                        (byte_address < requested_address + length) &&
                        (byte_address >= base_address)) {
                        buffer[byte_address - requested_address] = record[i];
                        (*covered)++;
                    }
                }
                break;
            case 0x01:
                if (data_length != 0) {
                    result = false;
                }
                found_eof = true;
                break;
            case 0x02:
                if (data_length != 2) {
                    result = false;
                } else {
                    segment_base = (((uint32_t)record[0] << 8) | record[1]) << 4;
                    absolute_address = true;
                }
                break;
            case 0x03:
            case 0x05:
                break;
            case 0x04:
                if (data_length != 2) {
                    result = false;
                } else {
                    segment_base = (((uint32_t)record[0] << 8) | record[1]) << 16;
                    absolute_address = true;
                }
                break;
            default:
                result = false;
                break;
        }
    }

    if (f_close(&file) != FR_OK) {
        result = false;
    }
    return result && found_eof;
}

/**
 * @brief Continue a validated Intel HEX stream into one requested range.
 *
 * The operation context stores only scalar parser state and a file offset;
 * each call reopens the file at the previous cursor position.
 */
static bool ch32_hex_read_range(
    ch32_file_image_context_t* context,
    uint32_t requested_address,
    uint8_t* buffer,
    uint32_t length) {
    if (requested_address == context->base_address) {
        context->hex_file_offset = 0;
        context->hex_segment_base = 0;
        context->hex_record_address = 0;
        context->hex_record_index = 0;
        context->hex_record_length = 0;
        context->hex_record_checksum = 0;
        context->hex_absolute_address = false;
        context->hex_in_record = false;
        context->hex_eof = false;
    }
    FIL file;
    if (context->hex_eof ||
        f_open(&file, context->filename, FA_READ) != FR_OK ||
        f_lseek(&file, context->hex_file_offset) != FR_OK) {
        return false;
    }

    bool success = true;
    uint32_t copied = 0;
    while (copied < length && success && !context->hex_eof) {
        if (!context->hex_in_record) {
            char marker;
            UINT bytes_read;
            do {
                if ((f_read(&file, &marker, 1, &bytes_read) != FR_OK) ||
                    !bytes_read) {
                    success = false;
                    break;
                }
            } while ((marker == '\r') || (marker == '\n'));
            if (!success || (marker != ':')) {
                success = false;
                break;
            }

            uint8_t data_length;
            uint8_t address_high;
            uint8_t address_low;
            uint8_t record_type;
            if (!ch32_hex_stream_byte(&file, &data_length) ||
                !ch32_hex_stream_byte(&file, &address_high) ||
                !ch32_hex_stream_byte(&file, &address_low) ||
                !ch32_hex_stream_byte(&file, &record_type)) {
                success = false;
                break;
            }

            context->hex_record_address =
                ((uint32_t)address_high << 8) | address_low;
            context->hex_record_index = 0;
            context->hex_record_length = data_length;
            context->hex_record_checksum =
                (uint8_t)(data_length + address_high + address_low + record_type);
            if (record_type == 0x02 || record_type == 0x04) {
                uint8_t high;
                uint8_t low;
                uint8_t checksum;
                if ((data_length != 2) ||
                    !ch32_hex_stream_byte(&file, &high) ||
                    !ch32_hex_stream_byte(&file, &low) ||
                    !ch32_hex_stream_byte(&file, &checksum)) {
                    success = false;
                    break;
                }
                context->hex_record_checksum =
                    (uint8_t)(context->hex_record_checksum + high + low + checksum);
                if (context->hex_record_checksum != 0) {
                    success = false;
                    break;
                }
                context->hex_segment_base =
                    ((uint32_t)high << 8 | low) << (record_type == 0x02 ? 4 : 16);
                context->hex_absolute_address = true;
                continue;
            }
            if (record_type == 0x01) {
                uint8_t checksum;
                if (data_length != 0 ||
                    !ch32_hex_stream_byte(&file, &checksum) ||
                    checksum != 0xffu) {
                    success = false;
                    break;
                }
                context->hex_eof = true;
                continue;
            }
            if ((record_type != 0x00) &&
                (record_type != 0x03) &&
                (record_type != 0x05)) {
                success = false;
                break;
            }
            if (record_type != 0x00) {
                for (uint32_t i = 0; i < data_length + 1u; i++) {
                    uint8_t value;
                    if (!ch32_hex_stream_byte(&file, &value)) {
                        success = false;
                        break;
                    }
                    context->hex_record_checksum =
                        (uint8_t)(context->hex_record_checksum + value);
                }
                if (!success || (context->hex_record_checksum != 0)) {
                    success = false;
                    break;
                }
                continue;
            }

            context->hex_record_address +=
                context->hex_absolute_address
                    ? context->hex_segment_base
                    : context->base_address;
            if (context->hex_record_address < requested_address) {
                uint32_t skip =
                    requested_address - context->hex_record_address;
                if (skip > context->hex_record_length) {
                    skip = context->hex_record_length;
                }
                for (uint32_t i = 0; i < skip; i++) {
                    uint8_t ignored;
                    if (!ch32_hex_stream_byte(&file, &ignored)) {
                        success = false;
                        break;
                    }
                    context->hex_record_checksum =
                        (uint8_t)(context->hex_record_checksum + ignored);
                }
                context->hex_record_address += skip;
                context->hex_record_index += skip;
            }
            context->hex_in_record = true;
        }

        while (context->hex_in_record &&
               (context->hex_record_index < context->hex_record_length) &&
               (copied < length) &&
               success) {
            if (context->hex_record_address >
                (requested_address + copied)) {
                uint32_t gap =
                    context->hex_record_address - (requested_address + copied);
                uint32_t advance = length - copied;
                if (gap < advance) {
                    advance = gap;
                }
                copied += advance;
                if (copied == length) {
                    break;
                }
            }
            uint8_t value;
            if (!ch32_hex_stream_byte(&file, &value)) {
                success = false;
                break;
            }
            context->hex_record_checksum =
                (uint8_t)(context->hex_record_checksum + value);
            if (context->hex_record_address ==
                requested_address + copied) {
                buffer[copied++] = value;
            }
            context->hex_record_address++;
            context->hex_record_index++;
        }

        if (context->hex_in_record &&
            (context->hex_record_index == context->hex_record_length)) {
            uint8_t checksum;
            if (!ch32_hex_stream_byte(&file, &checksum) ||
                ((context->hex_record_checksum + checksum) & 0xffu)) {
                success = false;
                break;
            }
            context->hex_in_record = false;
        }
    }

    context->hex_file_offset = (uint32_t)f_tell(&file);
    if (f_close(&file) != FR_OK) {
        success = false;
    }
    return success;
}


/**
 * @brief Read a bounded range from a raw binary or Intel HEX image.
 */
static bool ch32_file_read(void* context, uint32_t offset, uint8_t* buffer, uint32_t length) {
    ch32_file_image_context_t* file_image = context;
    if (file_image->intel_hex) {
        memset(buffer, 0xff, length);
        return ch32_hex_read_range(
            file_image, file_image->base_address + offset, buffer, length);
    }

    FIL file;
    UINT bytes_read;
    if (f_open(&file, file_image->filename, FA_READ) != FR_OK ||
        f_lseek(&file, offset) != FR_OK ||
        f_read(&file, buffer, length, &bytes_read) != FR_OK ||
        f_close(&file) != FR_OK) {
        return false;
    }
    return bytes_read == length;
}

/**
 * @brief Open and validate an image from internal storage.
 *
 * Raw binaries always use base_address. Intel HEX uses encoded absolute
 * addresses when present, otherwise base_address is applied to file offsets.
 */
bool ch32_file_image_open(
    ch32_file_image_context_t* context,
    const char* filename,
    uint32_t base_address,
    ch32_image_source_t* image) {
    FILINFO info;
    if (strlen(filename) >= sizeof(context->filename) ||
        f_stat(filename, &info) != FR_OK ||
        info.fsize == 0) {
        return false;
    }

    strncpy(context->filename, filename, sizeof(context->filename));
    context->filename[sizeof(context->filename) - 1] = '\0';
    const char* extension = strrchr(filename, '.');
    context->intel_hex = extension && (strlen(extension) == 4) &&
                         ((extension[1] | 0x20) == 'h') &&
                         ((extension[2] | 0x20) == 'e') &&
                         ((extension[3] | 0x20) == 'x');
    if (context->intel_hex) {
        uint32_t covered;
        uint32_t minimum_address;
        uint32_t maximum_address;
        uint8_t ignored = 0;
        if (!ch32_hex_read_record(
                context,
                0,
                &ignored,
                0,
                base_address,
                &covered,
                &minimum_address,
                &maximum_address) ||
            (minimum_address == UINT32_MAX)) {
            return false;
        }
        if ((minimum_address < 0x08000000u) ||
            (maximum_address < minimum_address) ||
            (maximum_address > 0x08004000u)) {
            return false;
        }
        context->base_address = minimum_address;
        context->hex_file_offset = 0;
        context->hex_segment_base = 0;
        context->hex_record_address = 0;
        context->hex_record_index = 0;
        context->hex_record_length = 0;
        context->hex_record_checksum = 0;
        context->hex_absolute_address = false;
        context->hex_in_record = false;
        context->hex_eof = false;
        image->size = maximum_address - minimum_address;
        image->load_address = minimum_address;
    } else {
        context->base_address = base_address;
        image->size = (uint32_t)info.fsize;
        image->load_address = base_address;
    }
    image->context = context;
    image->read = ch32_file_read;
    return true;
}
