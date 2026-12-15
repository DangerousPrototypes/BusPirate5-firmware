/*
 * Copyright (c) 2026 Bus Pirate (http://buspirate.com)
 */

#ifndef BP_LIB_CH32_FILE_IMAGE_H
#define BP_LIB_CH32_FILE_IMAGE_H

#include <stdbool.h>
#include <stdint.h>

#include "lib/ch32/ch32_programmer.h"

typedef struct {
    char filename[13];
    bool intel_hex;
    uint32_t base_address;
} ch32_file_image_context_t;

/**
 * @brief Inspect a raw binary or Intel HEX image on internal storage.
 *
 * @param context Caller-owned file/image state.
 * @param filename 8.3 storage filename.
 * @param base_address Load address for raw binary images.
 * @param[out] image Streaming image descriptor.
 * @return true when the file is valid and ready to read.
 */
bool ch32_file_image_open(
    ch32_file_image_context_t* context,
    const char* filename,
    uint32_t base_address,
    ch32_image_source_t* image);

#endif
