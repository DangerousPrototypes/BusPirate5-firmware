/*
 * Copyright (c) 2026 Bus Pirate (http://buspirate.com)
 */

#include <stdint.h>
#include <stdio.h>

#include "pico/stdlib.h"

#include "pirate.h"
#include "command_struct.h"
#include "fatfs/ff.h"
#include "system_config.h"
#include "lib/bp_args/bp_cmd.h"
#include "lib/ch32/ch32_file_image.h"
#include "lib/ch32/ch32_programmer.h"
#include "pirate/bio.h"
#include "pirate/file.h"
#include "ui/ui_help.h"
#include "ui/ui_progress_indicator.h"

#include "commands/global/ch32.h"

enum ch32_action {
    CH32_ACTION_PROBE,
    CH32_ACTION_VERIFY,
    CH32_ACTION_PROGRAM,
    CH32_ACTION_ERASE,
    CH32_ACTION_DUMP,
};

static const bp_command_action_t ch32_actions[] = {
    { CH32_ACTION_PROBE, "probe", T_HELP_CH32_PROBE },
    { CH32_ACTION_VERIFY, "verify", T_HELP_CH32_VERIFY },
    { CH32_ACTION_PROGRAM, "program", T_HELP_CH32_PROGRAM },
    { CH32_ACTION_ERASE, "erase", T_HELP_CH32_ERASE },
    { CH32_ACTION_DUMP, "dump", T_HELP_CH32_DUMP },
};

static const bp_command_opt_t ch32_opts[] = {
    { "file", 'f', BP_ARG_REQUIRED, "file", T_HELP_CH32_FILE_FLAG },
    { "pin", 'p', BP_ARG_REQUIRED, "BIO", T_HELP_CH32_PIN_FLAG },
    { "base", 'b', BP_ARG_REQUIRED, "addr", T_HELP_CH32_BASE_FLAG },
    { "yes", 'y', BP_ARG_NONE, NULL, T_HELP_CH32_YES_FLAG },
    { "slow", 's', BP_ARG_NONE, NULL, T_HELP_CH32_SLOW_FLAG },
    { 0 }
};

static const char* const ch32_usage[] = {
    "ch32 [probe|verify|program|erase|dump] [-p <0-7>] [-f <file>] [-b <addr>] [-y] [-s]",
    "Probe:%s ch32 probe -p 0",
    "Program binary:%s ch32 program -f firmware.bin -p 0",
    "Program Intel HEX:%s ch32 program -f firmware.hex -p 0",
    "Verify file:%s ch32 verify -f firmware.bin -p 0",
    "Dump flash:%s ch32 dump -f dump.bin -p 0",
};

const bp_command_def_t ch32_def = {
    .name = "ch32",
    .description = T_HELP_CH32,
    .actions = ch32_actions,
    .action_count = count_of(ch32_actions),
    .opts = ch32_opts,
    .usage = ch32_usage,
    .usage_count = count_of(ch32_usage),
};

/**
 * @brief Claim an unoccupied BIO pin for a one-shot CH32 operation.
 */
static bool ch32_claim_bio(uint8_t bio) {
    if (bio >= BIO_MAX_PINS) {
        printf("BIO pin must be 0-7\r\n");
        return false;
    }
    if (system_config.pin_func[bio + 1] != BP_PIN_IO) {
        printf("BIO%d is already in use\r\n", bio);
        return false;
    }
    system_bio_update_purpose_and_label(true, bio, BP_PIN_MODE, "SWIO");
    return true;
}

/**
 * @brief Restore and release a BIO pin claimed by the CH32 command.
 */
static void ch32_release_bio(uint8_t bio) {
    bio_input(bio);
    system_bio_update_purpose_and_label(false, bio, BP_PIN_MODE, 0);
}

/**
 * @brief Print an operation-specific failure report.
 */
static void ch32_print_result(const ch32_operation_t* operation, ch32_result_t result) {
    if (result == CH32_RESULT_OK) {
        return;
    }
    if ((result == CH32_RESULT_VERIFY_FAILED) && (operation->failed_address != UINT32_MAX)) {
        printf("Expected 0x%08lx, read 0x%08lx at 0x%08lx\r\n",
               (unsigned long)operation->expected,
               (unsigned long)operation->actual,
               (unsigned long)operation->failed_address);
    }
    printf("CH32 operation failed: %s\r\n", ch32_result_string(result));
}

typedef struct {
    ch32_progress_phase_t phase;
    uint32_t bucket;
    bool line_open;
} ch32_progress_state_t;

/**
 * @brief Render shared CH32 erase/program/verify progress.
 */
static void ch32_progress(
    void* context, ch32_progress_phase_t phase, uint32_t complete, uint32_t total) {
    ch32_progress_state_t* state = context;
    uint32_t bucket = (complete == total)
                          ? UINT32_MAX
                          : ((complete * 100u) / total) / 2u;
    if ((state->phase == phase) && (state->bucket == bucket)) {
        return;
    }
    if (state->phase != phase) {
        if (state->line_open) {
            printf("\r\n");
        }
        switch (phase) {
            case CH32_PROGRESS_ERASE:
                printf("Erase\r\n");
                break;
            case CH32_PROGRESS_PROGRAM:
                printf("Program\r\n");
                break;
            case CH32_PROGRESS_VERIFY:
                printf("Verify\r\n");
                break;
            case CH32_PROGRESS_DUMP:
                printf("Dump\r\n");
                break;
        }
        state->phase = phase;
        state->line_open = true;
    }
    state->bucket = bucket;
    print_progress(complete, total);
    if (complete == total) {
        printf("\r\n");
        state->line_open = false;
    }
}

typedef struct {
    FIL file;
    bool valid;
} ch32_dump_file_t;

/**
 * @brief Write one streamed CH32 dump chunk to a file.
 */
static bool ch32_dump_write(void* context, const uint8_t* data, uint32_t length) {
    ch32_dump_file_t* output = context;
    UINT bytes_written;
    return f_write(&output->file, data, length, &bytes_written) == FR_OK &&
           bytes_written == length;
}

/**
 * @brief Handle the global CH32 probe/program/verify/erase command.
 */
void ch32_handler(struct command_result* res) {
    uint32_t action;
    uint32_t pin = 0;
    uint32_t base = 0x08000000u;
    char filename[13];
    bool file_required = false;
    ch32_dump_file_t dump_file = { .valid = false };

    if (bp_cmd_help_check(&ch32_def, res->help_flag)) {
        return;
    }
    if (!bp_cmd_get_action(&ch32_def, &action)) {
        bp_cmd_help_show(&ch32_def);
        return;
    }
    if (bp_cmd_get_uint32(&ch32_def, 'p', &pin) == false) {
        pin = 0;
    }
    (void)bp_cmd_get_uint32(&ch32_def, 'b', &base);
    file_required = (action == CH32_ACTION_PROGRAM) ||
                    (action == CH32_ACTION_VERIFY) ||
                    (action == CH32_ACTION_DUMP);
    if (file_required && !bp_file_get_name_flag(&ch32_def, 'f', filename, sizeof(filename))) {
        return;
    }
    if (((action == CH32_ACTION_PROGRAM) || (action == CH32_ACTION_ERASE)) &&
        !bp_cmd_find_flag(&ch32_def, 'y') &&
        !bp_cmd_confirm(&ch32_def, "This action modifies CH32 flash. Continue?")) {
        return;
    }

    if (pin >= BIO_MAX_PINS || !ch32_claim_bio((uint8_t)pin)) {
        if (pin >= BIO_MAX_PINS) {
            printf("BIO pin must be 0-7\r\n");
        }
        system_config.error = true;
        return;
    }

    ch32_route_t route = {
        .swio_pin = bio2bufiopin[pin],
        .direction_pin = bio2bufdirpin[pin],
    };
    ch32_operation_t operation = { 0 };
    ch32_progress_state_t progress_state = {
        .phase = (ch32_progress_phase_t)UINT32_MAX,
        .bucket = UINT32_MAX,
    };
    ch32_file_image_context_t file_context = { 0 };
    ch32_image_source_t image = { 0 };
    ch32_result_t result = CH32_RESULT_OK;
    operation.progress = ch32_progress;
    operation.progress_context = &progress_state;
    operation.slow_fallback = bp_cmd_find_flag(&ch32_def, 's');

    if ((action == CH32_ACTION_DUMP) &&
        (f_open(&dump_file.file, filename, FA_WRITE | FA_CREATE_NEW) != FR_OK)) {
        printf("Unable to create dump file %s\r\n", filename);
        system_config.error = true;
        goto cleanup;
    }
    dump_file.valid = action == CH32_ACTION_DUMP;

    if ((action != CH32_ACTION_DUMP) &&
        file_required &&
        !ch32_file_image_open(&file_context, filename, base, &image)) {
        printf("Unable to load image file %s\r\n", filename);
        system_config.error = true;
        goto cleanup;
    }

    switch (action) {
        case CH32_ACTION_PROBE:
            result = ch32_probe(&route, &operation);
            if (result == CH32_RESULT_OK) {
                printf("CH32 part 0x%08lx, DM status 0x%08lx\r\n",
                       (unsigned long)operation.part,
                       (unsigned long)operation.dm_status);
            }
            break;
        case CH32_ACTION_VERIFY:
            result = ch32_verify(&route, &image, &operation);
            if (result == CH32_RESULT_OK) {
                printf("CH32 firmware matches %s (%lu bytes)\r\n",
                       filename,
                       (unsigned long)image.size);
            }
            break;
        case CH32_ACTION_PROGRAM:
            result = ch32_program(&route, &image, &operation);
            if (result == CH32_RESULT_OK) {
                printf("CH32 programmed and verified (%lu bytes)\r\n",
                       (unsigned long)image.size);
            }
            break;
        case CH32_ACTION_ERASE:
            result = ch32_erase(&route, &operation);
            if (result == CH32_RESULT_OK) {
                printf("CH32 flash erased (16384 bytes)\r\n");
            }
            break;
        case CH32_ACTION_DUMP:
            result = ch32_dump(
                &route,
                base,
                0x4000u,
                &dump_file,
                ch32_dump_write,
                &operation);
            if (result == CH32_RESULT_OK) {
                printf("CH32 flash dumped to %s (16384 bytes)\r\n", filename);
            }
            break;
        default:
            bp_cmd_help_show(&ch32_def);
            goto cleanup;
    }

    if ((result != CH32_RESULT_OK) && progress_state.line_open) {
        printf("\r\n");
        progress_state.line_open = false;
    }
    ch32_print_result(&operation, result);
    if (result != CH32_RESULT_OK) {
        system_config.error = true;
    }

cleanup:
    if (dump_file.valid && (f_close(&dump_file.file) != FR_OK)) {
        printf("Error closing dump file %s\r\n", filename);
        system_config.error = true;
    }
    ch32_release_bio((uint8_t)pin);
}
