/*
 * Copyright (c) 2026 Bus Pirate (http://buspirate.com)
 */

#ifndef BP_LIB_CH32_PROGRAMMER_H
#define BP_LIB_CH32_PROGRAMMER_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    /**< RP GPIO connected to the BUSI/O data input/output pad. */
    int swio_pin;
    /**< RP GPIO controlling the BUSI/O buffer direction. */
    int direction_pin;
} ch32_route_t;

typedef struct {
    /**< Caller-owned reader context. */
    void* context;
    /**< Read a byte range from the image. */
    bool (*read)(void* context, uint32_t offset, uint8_t* buffer, uint32_t length);
    /**< Image length in bytes. */
    uint32_t size;
    /**< Absolute target flash load address. */
    uint32_t load_address;
} ch32_image_source_t;

typedef enum {
    CH32_RESULT_OK = 0,
    CH32_RESULT_OPEN_FAILED,
    CH32_RESULT_HALT_FAILED,
    CH32_RESULT_READ_FAILED,
    CH32_RESULT_UNLOCK_FAILED,
    CH32_RESULT_ERASE_FAILED,
    CH32_RESULT_PROGRAM_FAILED,
    CH32_RESULT_VERIFY_FAILED,
    CH32_RESULT_RESUME_FAILED,
} ch32_result_t;

typedef struct {
    /**< Operation result. */
    ch32_result_t status;
    /**< First target address associated with a failure. */
    uint32_t failed_address;
    /**< Expected verification value. */
    uint32_t expected;
    /**< Value read from the target. */
    uint32_t actual;
    /**< Target part ID returned by WCH_DM_PART. */
    uint32_t part;
    /**< Debug-module status captured during attach. */
    uint32_t dm_status;
} ch32_operation_t;

/**
 * @brief Probe, halt, and resume a CH32 target.
 * @param route SWIO electrical route.
 * @param[out] operation Probe and status details.
 */
ch32_result_t ch32_probe(const ch32_route_t* route, ch32_operation_t* operation);

/**
 * @brief Verify CH32 flash against an image.
 * @param route SWIO electrical route.
 * @param image Streaming firmware image.
 * @param[out] operation Verification details.
 */
ch32_result_t ch32_verify(
    const ch32_route_t* route, const ch32_image_source_t* image, ch32_operation_t* operation);

/**
 * @brief Erase, program, verify, reset, and resume a CH32 target.
 */
ch32_result_t ch32_program(
    const ch32_route_t* route, const ch32_image_source_t* image, ch32_operation_t* operation);

/**
 * @brief Erase the complete CH32 user flash.
 */
ch32_result_t ch32_erase(const ch32_route_t* route, ch32_operation_t* operation);

/**
 * @brief Return a stable human-readable description of a result code.
 */
const char* ch32_result_string(ch32_result_t status);

#endif
