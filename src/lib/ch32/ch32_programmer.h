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

typedef enum {
    CH32_PROGRESS_ERASE,
    CH32_PROGRESS_PROGRAM,
    CH32_PROGRESS_VERIFY,
    CH32_PROGRESS_DUMP,
} ch32_progress_phase_t;

/**
 * @brief Receive coarse CH32 operation progress.
 *
 * @param context Caller-owned UI context.
 * @param phase Current operation phase.
 * @param complete Work units completed.
 * @param total Total work units.
 */
typedef void (*ch32_progress_callback_t)(
    void* context, ch32_progress_phase_t phase, uint32_t complete, uint32_t total);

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
    /**< Optional progress callback. */
    ch32_progress_callback_t progress;
    /**< Caller-owned progress callback context. */
    void* progress_context;
    /**< Last progress phase sent to the callback. */
    ch32_progress_phase_t progress_phase;
    /**< Last two-percent bucket sent to the callback. */
    uint32_t progress_bucket;
    /**< Use the proven halfword path instead of 64-byte fast mode. */
    bool slow_fallback;
    /**< Last RV32 instruction installed in PROGBUF0. */
    uint32_t progbuf_instruction;
    /**< Number of 32-bit words available in the program buffer. */
    uint8_t progbuf_size;
    /**< Last PROGBUF0 instruction is valid. */
    bool progbuf_valid;
    /**< Cached CH32 FLASH_CTLR value. */
    uint32_t flash_control;
    /**< Cached CH32 FLASH_CTLR value is valid. */
    bool flash_control_valid;
    /**< Saved RISC-V x8 scratch register. */
    uint32_t saved_x8;
    /**< Saved RISC-V x9 scratch register. */
    uint32_t saved_x9;
    /**< Scratch registers were saved and must be restored. */
    bool registers_saved;
    /**< Total SWIO register reads for the completed operation. */
    uint32_t swio_reads;
    /**< Total SWIO register writes for the completed operation. */
    uint32_t swio_writes;
    /**< Total operation duration in microseconds. */
    uint32_t elapsed_us;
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
 * @brief Stream a range of target flash through a writer callback.
 *
 * @param route SWIO electrical route.
 * @param start_address First target address to read.
 * @param length Number of bytes to read.
 * @param context Caller-owned writer context.
 * @param write Callback receiving each 4/32/64-byte-aligned chunk.
 * @param[out] operation Read and progress details.
 */
ch32_result_t ch32_dump(
    const ch32_route_t* route,
    uint32_t start_address,
    uint32_t length,
    void* context,
    bool (*write)(void* context, const uint8_t* data, uint32_t length),
    ch32_operation_t* operation);

/**
 * @brief Return a stable human-readable description of a result code.
 */
const char* ch32_result_string(ch32_result_t status);

/**
 * @brief Attach to a halted CH32 target for a persistent debug session.
 */
bool ch32_debug_attach(const ch32_route_t* route, ch32_operation_t* operation);

/**
 * @brief Detach a persistent debug session.
 */
bool ch32_debug_detach(ch32_operation_t* operation, bool reset);

bool ch32_debug_halt(void);
bool ch32_debug_resume(void);
bool ch32_debug_step(ch32_operation_t* operation);
bool ch32_debug_reset(void);
bool ch32_debug_is_halted(void);
bool ch32_debug_read_register(uint32_t regno, uint32_t* value);
bool ch32_debug_write_register(uint32_t regno, uint32_t value);
bool ch32_debug_read32(
    ch32_operation_t* operation, uint32_t address, uint32_t* value);
bool ch32_debug_write32(
    ch32_operation_t* operation, uint32_t address, uint32_t value);
bool ch32_debug_flash_begin(ch32_operation_t* operation);
bool ch32_debug_flash_erase(
    ch32_operation_t* operation, uint32_t address, uint32_t length);
bool ch32_debug_flash_program_page(
    ch32_operation_t* operation,
    uint32_t address,
    const uint8_t* data,
    uint32_t length);
bool ch32_debug_flash_end(ch32_operation_t* operation);

#endif
