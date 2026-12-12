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
#include "lib/picorvd/debug_defines.h"
#include "lib/picorvd/picoswio.h"
#include "pirate/bio.h"
#include "ui/ui_help.h"
#include "usb_rx.h"

#include "commands/up/ch32.h"

static const uint8_t ch32v003_firmware[] = {
#include "ch32v003_firmware.inc"
};

#define CH32_DMI_TIMEOUT_MS 100
#define CH32_FLASH_TIMEOUT_MS 1000
#define CH32_FLASH_BASE 0x08000000u
#define CH32_FLASH_SIZE 0x4000u
#define CH32_FLASH_ERASE_PAGE 0x400u
#define CH32_FLASH_R_BASE 0x40022000u
#define CH32_FLASH_KEYR (CH32_FLASH_R_BASE + 0x04u)
#define CH32_FLASH_STATR (CH32_FLASH_R_BASE + 0x0Cu)
#define CH32_FLASH_CTLR (CH32_FLASH_R_BASE + 0x10u)
#define CH32_FLASH_ADDR (CH32_FLASH_R_BASE + 0x14u)
#define CH32_FLASH_MODEKEYR (CH32_FLASH_R_BASE + 0x24u)

#define CH32_FLASH_KEY1 0x45670123u
#define CH32_FLASH_KEY2 0xCDEF89ABu
#define CH32_FLASH_STATR_BSY 0x00000001u
#define CH32_FLASH_STATR_WRPRTERR 0x00000010u
#define CH32_FLASH_CTLR_PG 0x00000001u
#define CH32_FLASH_CTLR_PER 0x00000002u
#define CH32_FLASH_CTLR_STRT 0x00000040u
#define CH32_FLASH_CTLR_LOCK 0x00000080u
#define CH32_FLASH_CTLR_FLOCK 0x00008000u
#define WCH_DM_PART 0x7Fu

#define CH32_ABSTRACT_AARSIZE_32BIT 2u
#define CH32_ABSTRACT_ACCESS_REGISTER (CH32_ABSTRACT_AARSIZE_32BIT << 20)
#define CH32_ABSTRACT_TRANSFER (1u << 17)
#define CH32_ABSTRACT_WRITE (1u << 16)
#define CH32_ABSTRACT_POSTEXEC (1u << 18)
#define CH32_REG_X8 (0x1000u + 8u)
#define CH32_REG_X9 (0x1000u + 9u)
#define CH32_RV32_EBREAK 0x00100073u
#define CH32_RV32_LW_X8_0_X9 0x0004A403u
#define CH32_RV32_SW_X8_0_X9 0x0084A023u
#define CH32_RV32_SH_X8_0_X9 0x00849023u

enum up_ch32_action {
    UP_CH32_PROBE,
    UP_CH32_VERIFY,
    UP_CH32_UPDATE,
    UP_CH32_ERASE,
};

static const bp_command_action_t up_ch32_actions[] = {
    { UP_CH32_PROBE, "probe", T_HELP_UP_CH32_PROBE },
    { UP_CH32_VERIFY, "verify", T_HELP_UP_CH32_VERIFY },
    { UP_CH32_UPDATE, "update", T_HELP_UP_CH32_UPDATE },
    { UP_CH32_ERASE, "erase", T_HELP_UP_CH32_ERASE },
};

static const bp_command_opt_t up_ch32_opts[] = {
    { "yes", 'y', BP_ARG_NONE, NULL, T_HELP_UP_CH32_YES_FLAG },
    { 0 }
};

static const char* const up_ch32_usage[] = {
    "ch32 [probe|verify|update|erase] [-y]",
    "Probe CH32 SWIO:%s ch32 probe",
    "Verify the installed firmware:%s ch32 verify",
    "Program without a confirmation prompt:%s ch32 update -y",
    "Erase without a confirmation prompt:%s ch32 erase -y",
};

const bp_command_def_t up_ch32_def = {
    .name = "ch32",
    .description = T_HELP_UP_CH32,
    .actions = up_ch32_actions,
    .action_count = count_of(up_ch32_actions),
    .opts = up_ch32_opts,
    .usage = up_ch32_usage,
    .usage_count = count_of(up_ch32_usage),
};

static bool ch32_read_dm(uint32_t address, uint32_t* value) {
    return ch32vswio_get_ex(address, value);
}

static bool ch32_write_dm(uint32_t address, uint32_t value) {
    return ch32vswio_put_ex(address, value);
}

static bool ch32_abstract_wait(void) {
    absolute_time_t deadline = make_timeout_time_ms(CH32_DMI_TIMEOUT_MS);

    while (!time_reached(deadline)) {
        uint32_t status;
        if (!ch32_read_dm(DM_ABSTRACTCS, &status)) {
            return false;
        }
        if ((status & DM_ABSTRACTCS_BUSY) == 0) {
            return (status & DM_ABSTRACTCS_CMDERR) == 0;
        }
    }

    return false;
}

static bool ch32_abstract_command(uint32_t command) {
    if (!ch32_write_dm(DM_ABSTRACTCS, DM_ABSTRACTCS_CMDERR) ||
        !ch32_abstract_wait() ||
        !ch32_write_dm(DM_COMMAND, command)) {
        return false;
    }
    return ch32_abstract_wait();
}

static bool ch32_register_read(uint32_t regno, uint32_t* value) {
    const uint32_t command =
        CH32_ABSTRACT_ACCESS_REGISTER | CH32_ABSTRACT_TRANSFER | (regno & 0xffffu);

    if (!ch32_abstract_command(command)) {
        return false;
    }
    return ch32_read_dm(DM_DATA0, value);
}

static bool ch32_register_write(uint32_t regno, uint32_t value) {
    const uint32_t command =
        CH32_ABSTRACT_ACCESS_REGISTER | CH32_ABSTRACT_TRANSFER | CH32_ABSTRACT_WRITE |
        (regno & 0xffffu);

    return ch32_write_dm(DM_DATA0, value) &&
           ch32_abstract_command(command);
}

static bool ch32_memory_program_execute(uint32_t instruction) {
    uint32_t abstractcs;
    if (!ch32_read_dm(DM_ABSTRACTCS, &abstractcs) ||
        ((abstractcs >> DM_ABSTRACTCS_PROGBUFSIZE_OFFSET) & 0x1fu) < 2u) {
        return false;
    }

    return ch32_write_dm(DM_PROGBUF0, instruction) &&
           ch32_write_dm(DM_PROGBUF1, CH32_RV32_EBREAK) &&
           ch32_abstract_command(CH32_ABSTRACT_ACCESS_REGISTER | CH32_ABSTRACT_POSTEXEC);
}

static bool ch32_memory_read32(uint32_t address, uint32_t* value) {
    return ch32_register_write(CH32_REG_X9, address) &&
           ch32_memory_program_execute(CH32_RV32_LW_X8_0_X9) &&
           ch32_register_read(CH32_REG_X8, value);
}

static bool ch32_memory_write32(uint32_t address, uint32_t value) {
    return ch32_register_write(CH32_REG_X9, address) &&
           ch32_register_write(CH32_REG_X8, value) &&
           ch32_memory_program_execute(CH32_RV32_SW_X8_0_X9);
}

static bool ch32_memory_write16(uint32_t address, uint16_t value) {
    return ch32_register_write(CH32_REG_X9, address) &&
           ch32_register_write(CH32_REG_X8, value) &&
           ch32_memory_program_execute(CH32_RV32_SH_X8_0_X9);
}

static bool ch32_wait_halted(void) {
    absolute_time_t deadline = make_timeout_time_ms(CH32_DMI_TIMEOUT_MS);

    while (!time_reached(deadline)) {
        uint32_t status;
        if (!ch32_read_dm(DM_DMSTATUS, &status)) {
            return false;
        }
        if ((status & DM_DMSTATUS_ALLHALTED) != 0) {
            return true;
        }
        busy_wait_us(100);
    }

    return false;
}

static bool ch32_halt(void) {
    return ch32_write_dm(DM_DMCONTROL, DM_DMCONTROL_DMACTIVE | DM_DMCONTROL_HALTREQ) &&
           ch32_wait_halted();
}

static bool ch32_resume(void) {
    if (!ch32_write_dm(DM_DMCONTROL, DM_DMCONTROL_DMACTIVE | DM_DMCONTROL_RESUMEREQ)) {
        return false;
    }

    absolute_time_t deadline = make_timeout_time_ms(CH32_DMI_TIMEOUT_MS);
    while (!time_reached(deadline)) {
        uint32_t status;
        if (!ch32_read_dm(DM_DMSTATUS, &status)) {
            return false;
        }
        if ((status & DM_DMSTATUS_ANYHALTED) == 0) {
            return true;
        }
        busy_wait_us(100);
    }

    return false;
}

static bool ch32_reset_and_resume(void) {
    if (!ch32_write_dm(DM_DMCONTROL, DM_DMCONTROL_DMACTIVE | DM_DMCONTROL_NDMRESET)) {
        return false;
    }
    busy_wait_ms(2);
    return ch32_resume();
}

static bool ch32_open(uint32_t* part, uint32_t* status) {
    if (!ch32vswio_start(bio2bufiopin[BIO0], bio2bufdirpin[BIO0])) {
        printf("CH32 SWIO initialization timed out\r\n");
        return false;
    }
    if (!ch32_read_dm(WCH_DM_PART, part) || !ch32_read_dm(DM_DMSTATUS, status)) {
        printf("CH32 debug-module read failed\r\n");
        return false;
    }
    if ((*part == 0) || (*part == UINT32_MAX) || (*status == 0) || (*status == UINT32_MAX) ||
        ((*status & DM_DMSTATUS_VERSION) == DM_DMSTATUS_VERSION_NONE)) {
        printf("No CH32 target detected\r\n");
        return false;
    }
    return true;
}

static void ch32_close(void) {
    ch32vswio_cleanup();
    gpio_set_function(bio2bufiopin[BIO0], GPIO_FUNC_SIO);
    gpio_set_function(bio2bufdirpin[BIO0], GPIO_FUNC_SIO);
    bio_input(BIO0);
}

static bool ch32_flash_wait(void) {
    absolute_time_t deadline = make_timeout_time_ms(CH32_FLASH_TIMEOUT_MS);

    while (!time_reached(deadline)) {
        uint32_t status;
        if (!ch32_memory_read32(CH32_FLASH_STATR, &status)) {
            return false;
        }
        if ((status & CH32_FLASH_STATR_WRPRTERR) != 0) {
            return false;
        }
        if ((status & CH32_FLASH_STATR_BSY) == 0) {
            return true;
        }
        tight_loop_contents();
    }

    return false;
}

static bool ch32_flash_set_control(uint32_t bits) {
    uint32_t control;
    return ch32_memory_read32(CH32_FLASH_CTLR, &control) &&
           ch32_memory_write32(CH32_FLASH_CTLR, control | bits);
}

static bool ch32_flash_clear_control(uint32_t bits) {
    uint32_t control;
    return ch32_memory_read32(CH32_FLASH_CTLR, &control) &&
           ch32_memory_write32(CH32_FLASH_CTLR, control & ~bits);
}

static bool ch32_flash_unlock(void) {
    return ch32_memory_write32(CH32_FLASH_KEYR, CH32_FLASH_KEY1) &&
           ch32_memory_write32(CH32_FLASH_KEYR, CH32_FLASH_KEY2);
}

static bool ch32_flash_lock(void) {
    bool operation_complete = ch32_flash_wait();
    uint32_t control;
    bool locked = ch32_memory_write32(CH32_FLASH_STATR, CH32_FLASH_STATR_WRPRTERR) &&
                  ch32_memory_read32(CH32_FLASH_CTLR, &control) &&
                  ch32_memory_write32(
                      CH32_FLASH_CTLR,
                      (control & ~(CH32_FLASH_CTLR_STRT |
                                   CH32_FLASH_CTLR_PG |
                                   CH32_FLASH_CTLR_PER)) |
                          CH32_FLASH_CTLR_FLOCK |
                          CH32_FLASH_CTLR_LOCK);
    return operation_complete && locked;
}

static bool ch32_flash_erase_page(uint32_t address) {
    return ch32_flash_wait() &&
           ch32_flash_set_control(CH32_FLASH_CTLR_PER) &&
           ch32_memory_write32(CH32_FLASH_ADDR, address) &&
           ch32_flash_set_control(CH32_FLASH_CTLR_STRT) &&
           ch32_flash_wait() &&
           ch32_flash_clear_control(CH32_FLASH_CTLR_PER);
}

static bool ch32_flash_program_word(uint32_t address, uint32_t value) {
    return ch32_flash_wait() &&
           ch32_flash_set_control(CH32_FLASH_CTLR_PG) &&
           ch32_memory_write16(address, (uint16_t)value) &&
           ch32_flash_wait() &&
           ch32_memory_write16(address + 2u, (uint16_t)(value >> 16)) &&
           ch32_flash_wait() &&
           ch32_flash_clear_control(CH32_FLASH_CTLR_PG);
}

static bool ch32_verify_locked(
    const uint8_t* firmware, uint32_t length, uint32_t* mismatch, bool report_mismatch) {
    *mismatch = UINT32_MAX;

    for (uint32_t offset = 0; offset < length; offset += sizeof(uint32_t)) {
        uint32_t value;
        if (!ch32_memory_read32(CH32_FLASH_BASE + offset, &value)) {
            return false;
        }

        uint32_t page_length = length - offset;
        if (page_length > sizeof(uint32_t)) {
            page_length = sizeof(uint32_t);
        }
        for (uint32_t byte = 0; byte < page_length; byte++) {
            if ((uint8_t)(value >> (8u * byte)) != firmware[offset + byte]) {
                *mismatch = offset + byte;
                if (report_mismatch) {
                    uint32_t expected = firmware[offset];
                    expected |= (uint32_t)firmware[offset + 1] << 8;
                    expected |= (uint32_t)firmware[offset + 2] << 16;
                    expected |= (uint32_t)firmware[offset + 3] << 24;
                    printf("  expected 0x%08lx, read 0x%08lx at 0x%08lx\r\n",
                           (unsigned long)expected,
                           (unsigned long)value,
                           (unsigned long)(CH32_FLASH_BASE + offset));
                }
                return true;
            }
        }
    }

    return true;
}

static bool ch32_confirm_destructive_action(uint32_t action) {
    char input;

    if (action == UP_CH32_ERASE) {
        printf("Erase the complete CH32V003 flash? [y/N] ");
    } else {
        printf("Erase and update CH32V003 firmware to the embedded image? [y/N] ");
    }
    while (!rx_fifo_try_get(&input)) {
        tight_loop_contents();
    }
    printf("%c\r\n", input);
    return (input == 'y') || (input == 'Y');
}

static bool ch32_update_locked(void) {
    const uint32_t length = sizeof(ch32v003_firmware);
    const uint32_t erased_length =
        (length + CH32_FLASH_ERASE_PAGE - 1u) & ~(CH32_FLASH_ERASE_PAGE - 1u);

    if ((length > CH32_FLASH_SIZE) || ((CH32_FLASH_BASE + length) > (CH32_FLASH_BASE + CH32_FLASH_SIZE))) {
        printf("Embedded CH32 image is too large\r\n");
        return false;
    }
    if (!ch32_flash_unlock()) {
        printf("Unable to unlock CH32 flash\r\n");
        return false;
    }

    printf("Erasing %lu bytes...", (unsigned long)erased_length);
    for (uint32_t address = CH32_FLASH_BASE;
         address < CH32_FLASH_BASE + erased_length;
         address += CH32_FLASH_ERASE_PAGE) {
        if (!ch32_flash_erase_page(address)) {
            printf(" failed at 0x%08lx\r\n", (unsigned long)address);
            (void)ch32_flash_lock();
            return false;
        }
    }
    printf(" done\r\nProgramming...");

    const uint32_t program_length = (length + 3u) & ~3u;
    for (uint32_t offset = 0; offset < program_length; offset += sizeof(uint32_t)) {
        uint32_t value = 0xFFFFFFFFu;
        uint32_t copy_length = length - offset;
        if (copy_length > sizeof(value)) {
            copy_length = sizeof(value);
        }
        memcpy(&value, ch32v003_firmware + offset, copy_length);

        if (!ch32_flash_program_word(CH32_FLASH_BASE + offset, value)) {
            printf(" failed at 0x%08lx\r\n", (unsigned long)(CH32_FLASH_BASE + offset));
            (void)ch32_flash_lock();
            return false;
        }
    }

    printf(" done\r\n");
    return ch32_flash_lock();
}

static bool ch32_erase_locked(void) {
    if (!ch32_flash_unlock()) {
        printf("Unable to unlock CH32 flash\r\n");
        return false;
    }

    printf("Erasing %lu bytes...", (unsigned long)CH32_FLASH_SIZE);
    for (uint32_t address = CH32_FLASH_BASE;
         address < CH32_FLASH_BASE + CH32_FLASH_SIZE;
         address += CH32_FLASH_ERASE_PAGE) {
        if (!ch32_flash_erase_page(address)) {
            printf(" failed at 0x%08lx\r\n", (unsigned long)address);
            (void)ch32_flash_lock();
            return false;
        }
    }

    printf(" done\r\n");
    return ch32_flash_lock();
}

void up_ch32_handler(struct command_result* res) {
    uint32_t action;
    uint32_t part;
    uint32_t status;
    bool halted = false;
    bool success = false;

    if (bp_cmd_help_check(&up_ch32_def, res->help_flag)) {
        return;
    }
    if (!ui_help_check_vout_vref()) {
        return;
    }
    if (!bp_cmd_get_action(&up_ch32_def, &action)) {
        bp_cmd_help_show(&up_ch32_def);
        return;
    }

    if (((action == UP_CH32_UPDATE) || (action == UP_CH32_ERASE)) &&
        !bp_cmd_find_flag(&up_ch32_def, 'y') &&
        !ch32_confirm_destructive_action(action)) {
        printf("Operation cancelled\r\n");
        return;
    }

    if (!ch32_open(&part, &status)) {
        goto cleanup;
    }
    printf("CH32 part 0x%08lx, DM status 0x%08lx\r\n",
           (unsigned long)part,
           (unsigned long)status);

    if (action == UP_CH32_PROBE) {
        success = ch32_halt();
        halted = success;
        if (success) {
            printf("CH32 core halt test passed\r\n");
            success = ch32_resume();
            halted = !success;
        } else {
            printf("CH32 core did not enter debug mode\r\n");
        }
        goto cleanup;
    }

    if (!ch32_halt()) {
        printf("Unable to halt CH32 core\r\n");
        goto cleanup;
    }
    halted = true;

    if (action == UP_CH32_ERASE) {
        if (!ch32_erase_locked()) {
            printf("CH32 erase failed; target remains halted\r\n");
            goto cleanup_locked;
        }
        printf("CH32 flash erased (%lu bytes)\r\n", (unsigned long)CH32_FLASH_SIZE);
        halted = !ch32_reset_and_resume();
        success = !halted;
        goto cleanup;
    }

    uint32_t mismatch;
    if (!ch32_verify_locked(
            ch32v003_firmware,
            sizeof(ch32v003_firmware),
            &mismatch,
            action == UP_CH32_VERIFY)) {
        printf("CH32 flash read failed\r\n");
        goto cleanup;
    }
    if (mismatch == UINT32_MAX) {
        printf("CH32 firmware matches embedded image (%lu bytes)\r\n",
               (unsigned long)sizeof(ch32v003_firmware));
        success = true;
        goto cleanup;
    }

    if (action == UP_CH32_VERIFY) {
        printf("CH32 firmware differs at offset 0x%08lx\r\n", (unsigned long)mismatch);
        success = false;
        goto cleanup;
    }
    printf("CH32 firmware update required\r\n");

    if (!ch32_update_locked()) {
        printf("CH32 update failed; target remains halted\r\n");
        goto cleanup_locked;
    }
    if (!ch32_verify_locked(
            ch32v003_firmware, sizeof(ch32v003_firmware), &mismatch, true) ||
        (mismatch != UINT32_MAX)) {
        printf("CH32 verification failed after programming\r\n");
        goto cleanup_locked;
    }
    printf("CH32 update verified (%lu bytes)\r\n", (unsigned long)sizeof(ch32v003_firmware));

    halted = !ch32_reset_and_resume();
    success = !halted;

cleanup:
    if (halted && !ch32_resume()) {
        printf("Unable to resume CH32; reconnect with 'ch32 probe'\r\n");
        success = false;
    }
cleanup_locked:
    ch32_close();
    if (!success) {
        system_config.error = true;
    }
}
