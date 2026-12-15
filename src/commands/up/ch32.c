/*
 * Copyright (c) 2026 Bus Pirate (http://buspirate.com)
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "pico/stdlib.h"

#include "pirate.h"
#include "command_struct.h"
#include "system_config.h"
#include "lib/bp_args/bp_cmd.h"
#include "lib/ch32/ch32_programmer.h"
#include "pirate/bio.h"
#include "ui/ui_help.h"
#include "usb_rx.h"

#include "commands/up/ch32.h"

static const uint8_t ch32v003_firmware[] = {
#include "ch32v003_firmware.inc"
};

enum up_firmware_action {
    UP_FIRMWARE_PROBE,
    UP_FIRMWARE_VERIFY,
    UP_FIRMWARE_UPDATE,
    UP_FIRMWARE_ERASE,
};

static const bp_command_action_t up_firmware_actions[] = {
    { UP_FIRMWARE_PROBE, "probe", T_HELP_UP_CH32_PROBE },
    { UP_FIRMWARE_VERIFY, "verify", T_HELP_UP_CH32_VERIFY },
    { UP_FIRMWARE_UPDATE, "update", T_HELP_UP_CH32_UPDATE },
    { UP_FIRMWARE_ERASE, "erase", T_HELP_UP_CH32_ERASE },
};

static const bp_command_opt_t up_firmware_opts[] = {
    { "yes", 'y', BP_ARG_NONE, NULL, T_HELP_UP_CH32_YES_FLAG },
    { 0 }
};

static const char* const up_firmware_usage[] = {
    "up [probe|verify|update|erase] [-y]",
    "Probe controller firmware:%s up probe",
    "Verify controller firmware:%s up verify",
    "Update controller firmware:%s up update",
    "Erase controller firmware:%s up erase",
};

const bp_command_def_t up_ch32_def = {
    .name = "up",
    .description = T_HELP_UP_CH32,
    .actions = up_firmware_actions,
    .action_count = count_of(up_firmware_actions),
    .opts = up_firmware_opts,
    .usage = up_firmware_usage,
    .usage_count = count_of(up_firmware_usage),
};

/**
 * @brief Read embedded UniProg controller firmware through the image interface.
 */
static bool embedded_read(void* context, uint32_t offset, uint8_t* buffer, uint32_t length) {
    const uint8_t* data = context;
    if (offset + length > sizeof(ch32v003_firmware)) {
        return false;
    }
    memcpy(buffer, data + offset, length);
    return true;
}

/**
 * @brief Prompt before a destructive UniProg controller operation.
 */
static bool up_confirm(uint32_t action) {
    char input;
    if (action == UP_FIRMWARE_ERASE) {
        printf("Erase the complete plank CH32V003 flash? [y/N] ");
    } else {
        printf("Update the plank CH32V003 firmware? [y/N] ");
    }
    while (!rx_fifo_try_get(&input)) {
        tight_loop_contents();
    }
    printf("%c\r\n", input);
    return (input == 'y') || (input == 'Y');
}

/**
 * @brief Print a detailed CH32 updater failure.
 * @return true on success, false on failure.
 */
static bool print_result(ch32_result_t result, const ch32_operation_t* operation) {
    if (result == CH32_RESULT_OK) {
        return true;
    }
    if ((result == CH32_RESULT_VERIFY_FAILED) && (operation->failed_address != UINT32_MAX)) {
        printf("  expected 0x%08lx, read 0x%08lx at 0x%08lx\r\n",
               (unsigned long)operation->expected,
               (unsigned long)operation->actual,
               (unsigned long)operation->failed_address);
    }
    printf("CH32 operation failed: %s\r\n", ch32_result_string(result));
    return false;
}

/**
 * @brief Handle UniProg onboard controller maintenance.
 */
void up_ch32_handler(struct command_result* res) {
    uint32_t action;
    if (bp_cmd_help_check(&up_ch32_def, res->help_flag)) {
        return;
    }
    if (!bp_cmd_get_action(&up_ch32_def, &action)) {
        bp_cmd_help_show(&up_ch32_def);
        return;
    }
    if (((action == UP_FIRMWARE_UPDATE) || (action == UP_FIRMWARE_ERASE)) &&
        !bp_cmd_find_flag(&up_ch32_def, 'y') && !up_confirm(action)) {
        printf("Operation cancelled\r\n");
        return;
    }

    ch32_route_t route = {
        .swio_pin = bio2bufiopin[BIO0],
        .direction_pin = bio2bufdirpin[BIO0],
    };
    ch32_image_source_t image = {
        .context = (void*)ch32v003_firmware,
        .read = embedded_read,
        .size = sizeof(ch32v003_firmware),
        .load_address = 0x08000000u,
    };
    ch32_operation_t operation = { 0 };
    ch32_result_t result;

    switch (action) {
        case UP_FIRMWARE_PROBE:
            result = ch32_probe(&route, &operation);
            if (result == CH32_RESULT_OK) {
                printf("CH32 part 0x%08lx, DM status 0x%08lx\r\n",
                       (unsigned long)operation.part,
                       (unsigned long)operation.dm_status);
                printf("CH32 core halt test passed\r\n");
            }
            break;
        case UP_FIRMWARE_VERIFY:
            result = ch32_verify(&route, &image, &operation);
            if (result == CH32_RESULT_OK) {
                printf("CH32 firmware matches embedded image (%lu bytes)\r\n",
                       (unsigned long)image.size);
            }
            break;
        case UP_FIRMWARE_UPDATE:
            result = ch32_program(&route, &image, &operation);
            if (result == CH32_RESULT_OK) {
                printf("CH32 update verified (%lu bytes)\r\n", (unsigned long)image.size);
            }
            break;
        case UP_FIRMWARE_ERASE:
            result = ch32_erase(&route, &operation);
            if (result == CH32_RESULT_OK) {
                printf("CH32 flash erased (16384 bytes)\r\n");
            }
            break;
        default:
            bp_cmd_help_show(&up_ch32_def);
            return;
    }

    if (!print_result(result, &operation)) {
        system_config.error = true;
    }
    bio_input(BIO0);
}
