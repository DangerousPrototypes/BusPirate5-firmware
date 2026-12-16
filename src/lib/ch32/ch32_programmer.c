/*
 * Copyright (c) 2026 Bus Pirate (http://buspirate.com)
 */

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "pico/stdlib.h"

#include "lib/ch32/ch32_programmer.h"
#include "lib/picorvd/debug_defines.h"
#include "lib/picorvd/picoswio.h"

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
#define CH32_FLASH_CTLR_PAGE_PG 0x00010000u
#define CH32_FLASH_CTLR_PAGE_ER 0x00020000u
#define CH32_FLASH_CTLR_BUF_LOAD 0x00040000u
#define CH32_FLASH_CTLR_BUF_RST 0x00080000u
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
#define CH32_RV32_ADDI_X9_X9_4 0x00448493u
#define CH32_RV32_SW_X8_0_X9 0x0084A023u
#define CH32_RV32_SH_X8_0_X9 0x00849023u

static bool ch32_image_read(
    const ch32_image_source_t* image, uint32_t offset, uint8_t* buffer, uint32_t length);

/**
 * @brief Read a CH32 debug-module register.
 */
static bool ch32_read_dm(uint32_t address, uint32_t* value) {
    return ch32vswio_get_ex(address, value);
}

/**
 * @brief Write a CH32 debug-module register.
 */
static bool ch32_write_dm(uint32_t address, uint32_t value) {
    return ch32vswio_put_ex(address, value);
}

/**
 * @brief Wait for the RISC-V abstract command interface to become idle.
 */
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

/**
 * @brief Execute one abstract command and wait for completion.
 */
static bool ch32_abstract_command(uint32_t command) {
    if (!ch32_write_dm(DM_ABSTRACTCS, DM_ABSTRACTCS_CMDERR) ||
        !ch32_abstract_wait() ||
        !ch32_write_dm(DM_COMMAND, command)) {
        return false;
    }
    return ch32_abstract_wait();
}

/**
 * @brief Read a 32-bit RISC-V GPR through the abstract command interface.
 */
static bool ch32_register_read(uint32_t regno, uint32_t* value) {
    uint32_t command =
        CH32_ABSTRACT_ACCESS_REGISTER | CH32_ABSTRACT_TRANSFER | (regno & 0xffffu);
    return ch32_abstract_command(command) && ch32_read_dm(DM_DATA0, value);
}

/**
 * @brief Write a 32-bit RISC-V GPR through the abstract command interface.
 */
static bool ch32_register_write(uint32_t regno, uint32_t value) {
    uint32_t command = CH32_ABSTRACT_ACCESS_REGISTER | CH32_ABSTRACT_TRANSFER |
                       CH32_ABSTRACT_WRITE | (regno & 0xffffu);
    return ch32_write_dm(DM_DATA0, value) && ch32_abstract_command(command);
}

/**
 * @brief Execute one RV32 memory instruction in the debug program buffer.
 */
static bool ch32_memory_program_execute(ch32_operation_t* operation, uint32_t instruction) {
    if (operation->progbuf_size < 2u) {
        return false;
    }
    if (operation->progbuf_valid && (operation->progbuf_instruction == instruction)) {
        return ch32_abstract_command(
            CH32_ABSTRACT_ACCESS_REGISTER | CH32_ABSTRACT_POSTEXEC);
    }
    if (!ch32_write_dm(DM_PROGBUF0, instruction) ||
        !ch32_write_dm(DM_PROGBUF1, CH32_RV32_EBREAK)) {
        operation->progbuf_valid = false;
        return false;
    }
    operation->progbuf_instruction = instruction;
    operation->progbuf_valid = true;
    return ch32_abstract_command(CH32_ABSTRACT_ACCESS_REGISTER | CH32_ABSTRACT_POSTEXEC);
}

/**
 * @brief Read aligned 32-bit target memory.
 */
static bool ch32_memory_read32(
    ch32_operation_t* operation, uint32_t address, uint32_t* value) {
    return ch32_register_write(CH32_REG_X9, address) &&
           ch32_memory_program_execute(operation, CH32_RV32_LW_X8_0_X9) &&
           ch32_register_read(CH32_REG_X8, value);
}

/**
 * @brief Write aligned 32-bit target memory.
 */
static bool ch32_memory_write32(
    ch32_operation_t* operation, uint32_t address, uint32_t value) {
    return ch32_register_write(CH32_REG_X9, address) &&
           ch32_register_write(CH32_REG_X8, value) &&
           ch32_memory_program_execute(operation, CH32_RV32_SW_X8_0_X9);
}

/**
 * @brief Write a 16-bit target flash/program buffer value.
 */
static bool ch32_memory_write16(
    ch32_operation_t* operation, uint32_t address, uint16_t value) {
    return ch32_register_write(CH32_REG_X9, address) &&
           ch32_register_write(CH32_REG_X8, value) &&
           ch32_memory_program_execute(operation, CH32_RV32_SH_X8_0_X9);
}

/**
 * @brief Read a block of words from a 2-byte-aligned address.
 */
static bool ch32_memory_read_block32_unaligned(
    ch32_operation_t* operation,
    uint32_t address,
    uint32_t* values,
    uint32_t count) {
    uint32_t shift = (address & 3u) * 8u;
    uint32_t aligned = address & ~3u;
    for (uint32_t index = 0; index < count; index++) {
        uint32_t low;
        uint32_t high = 0;
        if (!ch32_memory_read32(operation, aligned, &low) ||
            (shift && !ch32_memory_read32(
                          operation, aligned + 4u, &high))) {
            return false;
        }
        values[index] = (low >> shift) | (high << (32u - shift));
        aligned += 4u;
    }
    return true;
}

/**
 * @brief Read a contiguous aligned block while the target increments x9.
 *
 * The three-word program remains resident for all words in the block.
 */
static bool ch32_memory_read_block32_direct(
    ch32_operation_t* operation,
    uint32_t address,
    uint32_t* values,
    uint32_t count) {
    if (!count) {
        return true;
    }
    if (address & 3u) {
        return ch32_memory_read_block32_unaligned(
            operation, address, values, count);
    }
    if (operation->progbuf_size < 3u) {
        return false;
    }
    if (!operation->progbuf_valid ||
        (operation->progbuf_instruction != UINT32_MAX)) {
        if (!ch32_write_dm(DM_PROGBUF0, CH32_RV32_LW_X8_0_X9) ||
            !ch32_write_dm(DM_PROGBUF1, CH32_RV32_ADDI_X9_X9_4) ||
            !ch32_write_dm(DM_PROGBUF2, CH32_RV32_EBREAK)) {
            operation->progbuf_valid = false;
            return false;
        }
        operation->progbuf_instruction = UINT32_MAX;
        operation->progbuf_valid = true;
    }
    if (!ch32_register_write(CH32_REG_X9, address)) {
        return false;
    }
    for (uint32_t index = 0; index < count; index++) {
        if (!ch32_abstract_command(
                CH32_ABSTRACT_ACCESS_REGISTER | CH32_ABSTRACT_POSTEXEC) ||
            !ch32_register_read(CH32_REG_X8, &values[index])) {
            return false;
        }
    }
    return true;
}

/**
 * @brief Try ABSTRACTA​UTO block reads, falling back to direct block reads.
 */
static bool ch32_memory_read_block32(
    ch32_operation_t* operation,
    uint32_t address,
    uint32_t* values,
    uint32_t count) {
    if (!count) {
        return true;
    }
    if (address & 3u) {
        return ch32_memory_read_block32_unaligned(
            operation, address, values, count);
    }
    if (operation->progbuf_size < 3u) {
        return false;
    }
    bool autoexec_enabled = false;
    if ((!operation->progbuf_valid ||
         (operation->progbuf_instruction != UINT32_MAX)) &&
        (!ch32_write_dm(DM_PROGBUF0, CH32_RV32_LW_X8_0_X9) ||
         !ch32_write_dm(DM_PROGBUF1, CH32_RV32_ADDI_X9_X9_4) ||
         !ch32_write_dm(DM_PROGBUF2, CH32_RV32_EBREAK))) {
        goto fallback;
    }
    operation->progbuf_instruction = UINT32_MAX;
    operation->progbuf_valid = true;
    if (!ch32_register_write(CH32_REG_X9, address) ||
        !ch32_abstract_command(
            CH32_ABSTRACT_ACCESS_REGISTER | CH32_ABSTRACT_POSTEXEC)) {
        goto fallback;
    }

    uint32_t command =
        CH32_ABSTRACT_ACCESS_REGISTER |
        CH32_ABSTRACT_POSTEXEC |
        CH32_ABSTRACT_TRANSFER |
        CH32_REG_X8;
    if (!ch32_write_dm(DM_ABSTRACTCS, DM_ABSTRACTCS_CMDERR) ||
        !ch32_abstract_wait() ||
        !ch32_write_dm(DM_COMMAND, command) ||
        !ch32_abstract_wait() ||
        !ch32_write_dm(DM_ABSTRACTAUTO, 1u)) {
        goto fallback;
    }
    autoexec_enabled = true;
    for (uint32_t index = 0; index < count; index++) {
        if (!ch32_read_dm(DM_DATA0, &values[index])) {
            goto fallback;
        }
    }
    if (!ch32_write_dm(DM_ABSTRACTAUTO, 0)) {
        autoexec_enabled = false;
        goto fallback;
    }
    return true;

fallback:
    if (autoexec_enabled) {
        (void)ch32_write_dm(DM_ABSTRACTAUTO, 0);
    }
    (void)ch32_write_dm(DM_ABSTRACTCS, DM_ABSTRACTCS_CMDERR);
    operation->progbuf_valid = false;
    return ch32_memory_read_block32_direct(operation, address, values, count);
}

/**
 * @brief Poll the debug status until all selected harts are halted.
 */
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

/**
 * @brief Request a halt and wait for debug mode.
 */
static bool ch32_halt(void) {
    return ch32_write_dm(DM_DMCONTROL, DM_DMCONTROL_DMACTIVE | DM_DMCONTROL_HALTREQ) &&
           ch32_wait_halted();
}

/**
 * @brief Resume the target and wait until it leaves debug mode.
 */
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

/**
 * @brief Assert the debug-module reset request and resume the target.
 */
static bool ch32_reset_and_resume(void) {
    return ch32_write_dm(DM_DMCONTROL, DM_DMCONTROL_DMACTIVE | DM_DMCONTROL_NDMRESET) &&
           (busy_wait_ms(2), ch32_resume());
}

/**
 * @brief Attach SWIO and validate target identification/status.
 */
static bool ch32_open(const ch32_route_t* route, ch32_operation_t* operation) {
    operation->failed_address = UINT32_MAX;
    operation->progress_phase = (ch32_progress_phase_t)UINT32_MAX;
    operation->progress_bucket = UINT32_MAX;
    operation->expected = 0;
    operation->actual = 0;
    operation->progbuf_instruction = 0;
    operation->progbuf_size = 0;
    operation->progbuf_valid = false;
    operation->flash_control = 0;
    operation->flash_control_valid = false;
    operation->saved_x8 = 0;
    operation->saved_x9 = 0;
    operation->registers_saved = false;
    operation->swio_reads = 0;
    operation->swio_writes = 0;
    operation->elapsed_us = to_us_since_boot(get_absolute_time());
    if (!ch32vswio_start(route->swio_pin, route->direction_pin) ||
        !ch32_read_dm(WCH_DM_PART, &operation->part) ||
        !ch32_read_dm(DM_DMSTATUS, &operation->dm_status)) {
        ch32vswio_cleanup();
        return false;
    }

    uint32_t abstractcs;
    if (!ch32_read_dm(DM_ABSTRACTCS, &abstractcs)) {
        ch32vswio_cleanup();
        return false;
    }
    operation->progbuf_size =
        (uint8_t)((abstractcs >> DM_ABSTRACTCS_PROGBUFSIZE_OFFSET) & 0x1fu);
    if ((operation->part == 0) || (operation->part == UINT32_MAX) ||
        (operation->dm_status == 0) || (operation->dm_status == UINT32_MAX) ||
        ((operation->dm_status & DM_DMSTATUS_VERSION) == DM_DMSTATUS_VERSION_NONE)) {
        ch32vswio_cleanup();
        return false;
    }
    return true;
}

/**
 * @brief Preserve the RISC-V scratch registers used by debug programs.
 */
static bool ch32_save_registers(ch32_operation_t* operation) {
    if (!ch32_register_read(CH32_REG_X8, &operation->saved_x8) ||
        !ch32_register_read(CH32_REG_X9, &operation->saved_x9)) {
        return false;
    }
    operation->registers_saved = true;
    return true;
}

/**
 * @brief Wait for the target flash controller to finish an operation.
 */
static bool ch32_flash_wait(ch32_operation_t* operation) {
    absolute_time_t deadline = make_timeout_time_ms(CH32_FLASH_TIMEOUT_MS);
    while (!time_reached(deadline)) {
        uint32_t status;
        if (!ch32_memory_read32(operation, CH32_FLASH_STATR, &status)) {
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

/**
 * @brief Set one or more flash control bits.
 */
static bool ch32_flash_set_control(ch32_operation_t* operation, uint32_t bits) {
    if (!operation->flash_control_valid) {
        if (!ch32_memory_read32(
                operation, CH32_FLASH_CTLR, &operation->flash_control)) {
            return false;
        }
        operation->flash_control_valid = true;
    }
    uint32_t control = operation->flash_control | bits;
    if (!ch32_memory_write32(operation, CH32_FLASH_CTLR, control)) {
        operation->flash_control_valid = false;
        return false;
    }
    operation->flash_control =
        control & ~(CH32_FLASH_CTLR_STRT |
                    CH32_FLASH_CTLR_BUF_LOAD |
                    CH32_FLASH_CTLR_BUF_RST);
    return true;
}

/**
 * @brief Clear one or more flash control bits.
 */
static bool ch32_flash_clear_control(ch32_operation_t* operation, uint32_t bits) {
    if (!operation->flash_control_valid) {
        if (!ch32_memory_read32(
                operation, CH32_FLASH_CTLR, &operation->flash_control)) {
            return false;
        }
        operation->flash_control_valid = true;
    }
    uint32_t control = operation->flash_control & ~bits;
    if (!ch32_memory_write32(operation, CH32_FLASH_CTLR, control)) {
        operation->flash_control_valid = false;
        return false;
    }
    operation->flash_control = control;
    return true;
}

/**
 * @brief Unlock standard CH32 flash programming operations.
 */
static bool ch32_flash_unlock(ch32_operation_t* operation) {
    return ch32_memory_write32(operation, CH32_FLASH_KEYR, CH32_FLASH_KEY1) &&
           ch32_memory_write32(operation, CH32_FLASH_KEYR, CH32_FLASH_KEY2);
}

/**
 * @brief Unlock WCH's experimental 64-byte fast flash mode.
 */
static bool ch32_flash_unlock_fast(ch32_operation_t* operation) {
    return ch32_flash_unlock(operation) &&
           ch32_memory_write32(operation, CH32_FLASH_MODEKEYR, CH32_FLASH_KEY1) &&
           ch32_memory_write32(operation, CH32_FLASH_MODEKEYR, CH32_FLASH_KEY2);
}

/**
 * @brief Clear errors and lock the flash controller.
 */
static bool ch32_flash_lock(ch32_operation_t* operation, bool fast) {
    bool operation_complete = ch32_flash_wait(operation);
    if (!ch32_memory_write32(
            operation, CH32_FLASH_STATR, CH32_FLASH_STATR_WRPRTERR) ||
        !operation->flash_control_valid) {
        return false;
    }
    uint32_t control = operation->flash_control &
                       ~(CH32_FLASH_CTLR_STRT |
                         CH32_FLASH_CTLR_PG |
                         CH32_FLASH_CTLR_PER |
                         CH32_FLASH_CTLR_PAGE_PG |
                         CH32_FLASH_CTLR_PAGE_ER |
                         CH32_FLASH_CTLR_BUF_LOAD |
                         CH32_FLASH_CTLR_BUF_RST);

    if (fast) {
        control |= CH32_FLASH_CTLR_FLOCK;
        if (!ch32_memory_write32(operation, CH32_FLASH_CTLR, control)) {
            operation->flash_control_valid = false;
            return false;
        }
        operation->flash_control = control;
    }
    control |= CH32_FLASH_CTLR_LOCK;
    if (!operation_complete ||
        !ch32_memory_write32(operation, CH32_FLASH_CTLR, control)) {
        operation->flash_control_valid = false;
        return false;
    }
    operation->flash_control = control;
    return true;
}

/**
 * @brief Normalize flash control state before beginning a new operation.
 */
static bool ch32_flash_prepare(ch32_operation_t* operation, bool fast) {
    if (!ch32_flash_unlock_fast(operation) ||
        !ch32_memory_write32(
            operation, CH32_FLASH_STATR, CH32_FLASH_STATR_WRPRTERR) ||
        !ch32_memory_read32(operation, CH32_FLASH_CTLR, &operation->flash_control)) {
        return false;
    }
    operation->flash_control_valid = true;
    uint32_t control = operation->flash_control;
    control &= ~(CH32_FLASH_CTLR_STRT |
                 CH32_FLASH_CTLR_PG |
                 CH32_FLASH_CTLR_PER |
                 CH32_FLASH_CTLR_PAGE_PG |
                 CH32_FLASH_CTLR_PAGE_ER |
                 CH32_FLASH_CTLR_BUF_LOAD |
                 CH32_FLASH_CTLR_BUF_RST);
    if (!fast) {
        control |= CH32_FLASH_CTLR_FLOCK;
    }
    if (!ch32_memory_write32(operation, CH32_FLASH_CTLR, control)) {
        operation->flash_control_valid = false;
        return false;
    }
    operation->flash_control = control;
    return true;
}

/**
 * @brief Erase one 1 KB CH32 flash page.
 */
static bool ch32_flash_erase_page(ch32_operation_t* operation, uint32_t address) {
    return ch32_flash_wait(operation) &&
           ch32_flash_set_control(operation, CH32_FLASH_CTLR_PER) &&
           ch32_memory_write32(operation, CH32_FLASH_ADDR, address) &&
           ch32_flash_set_control(operation, CH32_FLASH_CTLR_STRT) &&
           ch32_flash_wait(operation) &&
           ch32_flash_clear_control(operation, CH32_FLASH_CTLR_PER);
}

/**
 * @brief Program one 16-bit CH32 flash value.
 */
static bool ch32_flash_program_halfword(
    ch32_operation_t* operation, uint32_t address, uint16_t value) {
    return ch32_flash_wait(operation) &&
           ch32_flash_set_control(operation, CH32_FLASH_CTLR_PG) &&
           ch32_memory_write16(operation, address, value) &&
           ch32_flash_wait(operation) &&
           ch32_flash_clear_control(operation, CH32_FLASH_CTLR_PG);
}

/**
 * @brief Erase one WCH 64-byte fast-programming page.
 */
static bool ch32_flash_erase_fast_page(
    ch32_operation_t* operation, uint32_t address) {
    return ch32_flash_wait(operation) &&
           ch32_flash_set_control(operation, CH32_FLASH_CTLR_PAGE_ER) &&
           ch32_memory_write32(operation, CH32_FLASH_ADDR, address) &&
           ch32_flash_set_control(operation, CH32_FLASH_CTLR_STRT) &&
           ch32_flash_wait(operation) &&
           ch32_flash_clear_control(operation, CH32_FLASH_CTLR_PAGE_ER);
}

/**
 * @brief Program one 64-byte page using WCH's fast page buffer.
 */
static bool ch32_flash_program_fast_page(
    const ch32_image_source_t* image,
    ch32_operation_t* operation,
    uint32_t offset,
    uint32_t page_size) {
    uint8_t data[64];
    memset(data, 0xff, sizeof(data));
    uint32_t length = page_size;
    if (!ch32_image_read(image, offset, data, length) ||
        !ch32_flash_wait(operation) ||
        !ch32_flash_set_control(operation, CH32_FLASH_CTLR_PAGE_PG) ||
        !ch32_flash_set_control(operation, CH32_FLASH_CTLR_BUF_RST) ||
        !ch32_flash_wait(operation)) {
        return false;
    }

    for (uint32_t index = 0; index < sizeof(data); index += sizeof(uint32_t)) {
        uint32_t value = data[index] | ((uint32_t)data[index + 1] << 8) |
                         ((uint32_t)data[index + 2] << 16) |
                         ((uint32_t)data[index + 3] << 24);
        if (!ch32_memory_write32(
                operation, image->load_address + offset + index, value) ||
            !ch32_flash_set_control(operation, CH32_FLASH_CTLR_BUF_LOAD) ||
            !ch32_flash_wait(operation)) {
            return false;
        }
    }

    return ch32_memory_write32(
               operation, CH32_FLASH_ADDR, image->load_address + offset) &&
           ch32_flash_set_control(operation, CH32_FLASH_CTLR_STRT) &&
           ch32_flash_wait(operation) &&
           ch32_flash_clear_control(operation, CH32_FLASH_CTLR_PAGE_PG);
}

/**
 * @brief Finish a target operation, optionally reset, resume, and detach SWIO.
 */
static ch32_result_t ch32_finish(
    ch32_operation_t* operation, bool halted, bool reset, ch32_result_t status) {
    bool restored = true;
    if (halted && !reset && operation->registers_saved) {
        restored =
            ch32_register_write(CH32_REG_X8, operation->saved_x8) &&
            ch32_register_write(CH32_REG_X9, operation->saved_x9);
    }
    bool resumed =
        restored &&
        (!halted || (reset ? ch32_reset_and_resume() : ch32_resume()));
    ch32vswio_stats_t stats;
    ch32vswio_get_stats(&stats);
    operation->swio_reads = stats.reads;
    operation->swio_writes = stats.writes;
    operation->elapsed_us = to_us_since_boot(get_absolute_time()) - operation->elapsed_us;
    ch32vswio_cleanup();
    return resumed ? status : CH32_RESULT_RESUME_FAILED;
}

/**
 * @brief Read a bounded range through an abstract image source.
 */
static bool ch32_image_read(
    const ch32_image_source_t* image, uint32_t offset, uint8_t* buffer, uint32_t length) {
    return image->read(image->context, offset, buffer, length);
}

static void ch32_report_progress(
    ch32_operation_t* operation,
    ch32_progress_phase_t phase,
    uint32_t complete,
    uint32_t total);

/**
 * @brief Report one progress update when a callback was supplied.
 */
static void ch32_report_progress(
    ch32_operation_t* operation,
    ch32_progress_phase_t phase,
    uint32_t complete,
    uint32_t total) {
    uint32_t bucket = (complete == total)
                          ? UINT32_MAX
                          : ((complete * 100u) / total) / 2u;
    if (operation->progress &&
        ((operation->progress_phase != phase) ||
         (operation->progress_bucket != bucket))) {
        operation->progress_phase = phase;
        operation->progress_bucket = bucket;
        operation->progress(operation->progress_context, phase, complete, total);
    }
}

/**
 * @brief Verify an already attached and halted target.
 */
static ch32_result_t ch32_verify_open(
    const ch32_image_source_t* image, ch32_operation_t* operation) {
    uint8_t expected[64];
    for (uint32_t offset = 0; offset < image->size;) {
        uint32_t chunk_length = image->size - offset;
        if (chunk_length > sizeof(expected)) {
            chunk_length = sizeof(expected);
        }
        if (!ch32_image_read(image, offset, expected, chunk_length)) {
            operation->failed_address = image->load_address + offset;
            return CH32_RESULT_READ_FAILED;
        }

        uint32_t actual_words[16];
        uint32_t word_count = (chunk_length + 3u) / 4u;
        if (!ch32_memory_read_block32(
                operation,
                image->load_address + offset,
                actual_words,
                word_count)) {
            operation->failed_address = image->load_address + offset;
            return CH32_RESULT_READ_FAILED;
        }
        for (uint32_t chunk_offset = 0;
             chunk_offset < chunk_length;
             chunk_offset += sizeof(uint32_t)) {
            uint32_t word = 0xffffffffu;
            uint32_t word_length = chunk_length - chunk_offset;
            if (word_length > sizeof(word)) {
                word_length = sizeof(word);
            }
            uint8_t* expected_word = &expected[chunk_offset];
            memcpy(&word, expected_word, word_length);

            uint32_t actual =
                actual_words[chunk_offset / sizeof(uint32_t)];
            uint32_t target_address =
                image->load_address + offset + chunk_offset;
            operation->expected = word;
            operation->actual = actual;
            if ((actual & ((word_length == sizeof(actual))
                              ? UINT32_MAX
                              : ((1u << (8u * word_length)) - 1u))) != word) {
                operation->failed_address = target_address;
                for (uint32_t byte = 0; byte < word_length; byte++) {
                    if ((uint8_t)(actual >> (8u * byte)) !=
                        (uint8_t)(word >> (8u * byte))) {
                        operation->failed_address += byte;
                        break;
                    }
                }
                return CH32_RESULT_VERIFY_FAILED;
            }
        }
        offset += chunk_length;
        ch32_report_progress(
            operation, CH32_PROGRESS_VERIFY, offset, image->size);
    }
    return CH32_RESULT_OK;
}

/**
 * @brief Probe, halt, and resume a CH32 target.
 * @return Result of the complete operation.
 */
ch32_result_t ch32_probe(const ch32_route_t* route, ch32_operation_t* operation) {
    if (!ch32_open(route, operation)) {
        return CH32_RESULT_OPEN_FAILED;
    }
    if (!ch32_halt()) {
        return ch32_finish(operation, false, false, CH32_RESULT_HALT_FAILED);
    }
    return ch32_finish(operation, true, false, CH32_RESULT_OK);
}

/**
 * @brief Verify target flash against an image without modifying it.
 * @return Result of the complete operation.
 */
ch32_result_t ch32_verify(
    const ch32_route_t* route, const ch32_image_source_t* image, ch32_operation_t* operation) {
    if (!ch32_open(route, operation)) {
        return CH32_RESULT_OPEN_FAILED;
    }
    if (!ch32_halt()) {
        return ch32_finish(operation, false, false, CH32_RESULT_HALT_FAILED);
    }
    if (!ch32_save_registers(operation)) {
        return ch32_finish(operation, true, false, CH32_RESULT_HALT_FAILED);
    }
    return ch32_finish(operation, true, false, ch32_verify_open(image, operation));
}

/**
 * @brief Erase the complete CH32 user flash.
 * @return Result of the complete operation.
 */
ch32_result_t ch32_erase(const ch32_route_t* route, ch32_operation_t* operation) {
    if (!ch32_open(route, operation)) {
        return CH32_RESULT_OPEN_FAILED;
    }
    if (!ch32_halt()) {
        return ch32_finish(operation, false, false, CH32_RESULT_HALT_FAILED);
    }
    uint32_t erase_size =
        operation->slow_fallback ? CH32_FLASH_ERASE_PAGE : 0x40u;
    if (!ch32_flash_prepare(operation, !operation->slow_fallback)) {
        return ch32_finish(operation, true, true, CH32_RESULT_UNLOCK_FAILED);
    }
    for (uint32_t address = CH32_FLASH_BASE;
         address < CH32_FLASH_BASE + CH32_FLASH_SIZE;
         address += erase_size) {
        if (!(operation->slow_fallback
                  ? ch32_flash_erase_page(operation, address)
                  : ch32_flash_erase_fast_page(operation, address))) {
            operation->failed_address = address;
            (void)ch32_flash_lock(operation, !operation->slow_fallback);
            return ch32_finish(operation, true, true, CH32_RESULT_ERASE_FAILED);
        }
        ch32_report_progress(
            operation,
            CH32_PROGRESS_ERASE,
            address + erase_size - CH32_FLASH_BASE,
            CH32_FLASH_SIZE);
    }
    if (!ch32_flash_lock(operation, !operation->slow_fallback)) {
        return ch32_finish(operation, true, true, CH32_RESULT_ERASE_FAILED);
    }
    return ch32_finish(operation, true, true, CH32_RESULT_OK);
}

ch32_result_t ch32_dump(
    const ch32_route_t* route,
    uint32_t start_address,
    uint32_t length,
    void* context,
    bool (*write)(void* context, const uint8_t* data, uint32_t length),
    ch32_operation_t* operation) {
    if ((length == 0) || (start_address < CH32_FLASH_BASE) ||
        (start_address > CH32_FLASH_BASE + CH32_FLASH_SIZE) ||
        (length > CH32_FLASH_BASE + CH32_FLASH_SIZE - start_address) ||
        ((start_address & 3u) != 0) ||
        !write) {
        return CH32_RESULT_READ_FAILED;
    }
    if (!ch32_open(route, operation)) {
        return CH32_RESULT_OPEN_FAILED;
    }
    if (!ch32_halt()) {
        return ch32_finish(operation, false, false, CH32_RESULT_HALT_FAILED);
    }
    if (!ch32_save_registers(operation)) {
        return ch32_finish(operation, true, false, CH32_RESULT_HALT_FAILED);
    }

    uint8_t data[64];
    uint32_t offset = 0;
    while (offset < length) {
        uint32_t chunk_length = length - offset;
        if (chunk_length > sizeof(data)) {
            chunk_length = sizeof(data);
        }
        uint32_t words = (chunk_length + 3u) / 4u;
        uint32_t values[16];
        if (!ch32_memory_read_block32(
                operation, start_address + offset, values, words)) {
            operation->failed_address = start_address + offset;
            return ch32_finish(
                operation, true, false, CH32_RESULT_READ_FAILED);
        }
        for (uint32_t i = 0; i < words; i++) {
            memcpy(
                &data[i * sizeof(values[i])],
                &values[i],
                sizeof(values[i]));
        }
        if (!write(context, data, chunk_length)) {
            operation->failed_address = start_address + offset;
            return ch32_finish(operation, true, false, CH32_RESULT_READ_FAILED);
        }
        offset += chunk_length;
        ch32_report_progress(
            operation, CH32_PROGRESS_DUMP, offset, length);
    }
    return ch32_finish(operation, true, false, CH32_RESULT_OK);
}

/**
 * @brief Erase, program, verify, reset, and resume target flash.
 * @return Result of the complete operation.
 */
ch32_result_t ch32_program(
    const ch32_route_t* route, const ch32_image_source_t* image, ch32_operation_t* operation) {
    uint32_t program_size = (image->size + 1u) & ~1u;
    if ((image->size == 0) || ((image->load_address & 1u) != 0) ||
        (!operation->slow_fallback && ((image->load_address & 0x3fu) != 0)) ||
        (image->load_address < CH32_FLASH_BASE) ||
        (image->load_address > CH32_FLASH_BASE + CH32_FLASH_SIZE) ||
        (program_size > (CH32_FLASH_BASE + CH32_FLASH_SIZE - image->load_address))) {
        return CH32_RESULT_PROGRAM_FAILED;
    }
    if (!ch32_open(route, operation)) {
        return CH32_RESULT_OPEN_FAILED;
    }
    if (!ch32_halt()) {
        return ch32_finish(operation, false, false, CH32_RESULT_HALT_FAILED);
    }
    if (operation->slow_fallback) {
        if (!ch32_flash_prepare(operation, false)) {
            return ch32_finish(operation, true, true, CH32_RESULT_UNLOCK_FAILED);
        }
        uint32_t slow_first_page =
            image->load_address & ~(CH32_FLASH_ERASE_PAGE - 1u);
        uint32_t slow_end =
            (image->load_address + image->size + CH32_FLASH_ERASE_PAGE - 1u) &
            ~(CH32_FLASH_ERASE_PAGE - 1u);
        for (uint32_t address = slow_first_page;
             address < slow_end;
             address += CH32_FLASH_ERASE_PAGE) {
            if (!ch32_flash_erase_page(operation, address)) {
                operation->failed_address = address;
                (void)ch32_flash_lock(operation, false);
                return ch32_finish(operation, true, true, CH32_RESULT_ERASE_FAILED);
            }
            ch32_report_progress(
                operation,
                CH32_PROGRESS_ERASE,
                address + CH32_FLASH_ERASE_PAGE - slow_first_page,
                slow_end - slow_first_page);
        }
        uint8_t data[2];
        for (uint32_t offset = 0; offset < image->size; offset += sizeof(data)) {
            memset(data, 0xff, sizeof(data));
            uint32_t length = image->size - offset;
            if (length > sizeof(data)) {
                length = sizeof(data);
            }
            if (!ch32_image_read(image, offset, data, length)) {
                operation->failed_address = image->load_address + offset;
                (void)ch32_flash_lock(operation, false);
                return ch32_finish(operation, true, true, CH32_RESULT_READ_FAILED);
            }
            uint16_t value = data[0] | ((uint16_t)data[1] << 8);
            if (!ch32_flash_program_halfword(
                    operation, image->load_address + offset, value)) {
                operation->failed_address = image->load_address + offset;
                (void)ch32_flash_lock(operation, false);
                return ch32_finish(operation, true, true, CH32_RESULT_PROGRAM_FAILED);
            }
            ch32_report_progress(
                operation, CH32_PROGRESS_PROGRAM, offset + length, image->size);
        }
        if (!ch32_flash_lock(operation, false)) {
            return ch32_finish(operation, true, true, CH32_RESULT_PROGRAM_FAILED);
        }
        return ch32_finish(operation, true, true, ch32_verify_open(image, operation));
    }
    if (!ch32_flash_prepare(operation, true)) {
        return ch32_finish(operation, true, true, CH32_RESULT_UNLOCK_FAILED);
    }

    uint32_t erase_size = 0x40u;
    uint32_t first_page = image->load_address & ~(erase_size - 1u);
    uint32_t end =
        (image->load_address + program_size + erase_size - 1u) & ~(erase_size - 1u);
    for (uint32_t address = first_page; address < end; address += erase_size) {
        if (!ch32_flash_erase_fast_page(operation, address)) {
            operation->failed_address = address;
            (void)ch32_flash_lock(operation, true);
            return ch32_finish(operation, true, true, CH32_RESULT_ERASE_FAILED);
        }
        ch32_report_progress(
            operation,
            CH32_PROGRESS_ERASE,
            address + erase_size - first_page,
            end - first_page);
    }

    for (uint32_t offset = 0; offset < image->size; offset += 0x40u) {
        uint32_t length = image->size - offset;
        if (length > 0x40u) {
            length = 0x40u;
        }
        if (!ch32_flash_program_fast_page(image, operation, offset, length)) {
            operation->failed_address = image->load_address + offset;
            (void)ch32_flash_lock(operation, true);
            return ch32_finish(operation, true, true, CH32_RESULT_PROGRAM_FAILED);
        }
        ch32_report_progress(
            operation, CH32_PROGRESS_PROGRAM, offset + length, image->size);
    }

    if (!ch32_flash_lock(operation, true)) {
        return ch32_finish(operation, true, true, CH32_RESULT_PROGRAM_FAILED);
    }
    ch32_result_t verified = ch32_verify_open(image, operation);
    return ch32_finish(operation, true, true, verified);
}

/**
 * @brief Convert a programmer result into a human-readable string.
 */
const char* ch32_result_string(ch32_result_t status) {
    switch (status) {
        case CH32_RESULT_OK: return "success";
        case CH32_RESULT_OPEN_FAILED: return "target probe failed";
        case CH32_RESULT_HALT_FAILED: return "unable to halt target";
        case CH32_RESULT_READ_FAILED: return "image or target read failed";
        case CH32_RESULT_UNLOCK_FAILED: return "unable to unlock flash";
        case CH32_RESULT_ERASE_FAILED: return "flash erase failed";
        case CH32_RESULT_PROGRAM_FAILED: return "flash programming failed";
        case CH32_RESULT_VERIFY_FAILED: return "verification failed";
        case CH32_RESULT_RESUME_FAILED: return "unable to resume target";
    }
    return "unknown error";
}

bool ch32_debug_attach(const ch32_route_t* route, ch32_operation_t* operation) {
    if (!ch32_open(route, operation)) {
        return false;
    }
    if (!ch32_halt()) {
        ch32vswio_cleanup();
        return false;
    }
    return true;
}

bool ch32_debug_detach(ch32_operation_t* operation, bool reset) {
    bool success = true;
    if (!reset && operation->registers_saved) {
        success =
            ch32_register_write(CH32_REG_X8, operation->saved_x8) &&
            ch32_register_write(CH32_REG_X9, operation->saved_x9);
        operation->registers_saved = false;
    }
    success =
        success &&
        (reset ? ch32_reset_and_resume() : ch32_resume());
    ch32vswio_cleanup();
    operation->registers_saved = false;
    return success;
}

bool ch32_debug_halt(void) {
    return ch32_halt();
}

bool ch32_debug_resume(void) {
    return ch32_resume();
}

bool ch32_debug_step(ch32_operation_t* operation) {
    uint32_t dcsr;
    if (!ch32_register_read(CSR_DCSR, &dcsr) ||
        !ch32_register_write(CSR_DCSR, dcsr | CSR_DCSR_STEP)) {
        operation->status = CH32_RESULT_RESUME_FAILED;
        return false;
    }
    bool success = ch32_resume() && ch32_wait_halted();
    if (!ch32_register_write(CSR_DCSR, dcsr & ~CSR_DCSR_STEP)) {
        success = false;
    }
    if (!success) {
        operation->status = CH32_RESULT_RESUME_FAILED;
    }
    return success;
}

bool ch32_debug_reset(void) {
    return ch32_reset_and_resume();
}

bool ch32_debug_is_halted(void) {
    uint32_t status;
    return ch32_read_dm(DM_DMSTATUS, &status) &&
           ((status & DM_DMSTATUS_ANYHALTED) != 0);
}

bool ch32_debug_read_register(uint32_t regno, uint32_t* value) {
    return ch32_register_read(regno, value);
}

bool ch32_debug_write_register(uint32_t regno, uint32_t value) {
    return ch32_register_write(regno, value);
}

bool ch32_debug_read32(
    ch32_operation_t* operation, uint32_t address, uint32_t* value) {
    bool owns_save = !operation->registers_saved;
    bool saved = operation->registers_saved ||
                 (owns_save && ch32_save_registers(operation));
    bool success = saved && ch32_memory_read32(operation, address, value);
    if (owns_save && operation->registers_saved) {
        success =
            ch32_register_write(CH32_REG_X8, operation->saved_x8) &&
            ch32_register_write(CH32_REG_X9, operation->saved_x9) &&
            success;
        operation->registers_saved = false;
    }
    return success;
}

bool ch32_debug_write32(
    ch32_operation_t* operation, uint32_t address, uint32_t value) {
    bool owns_save = !operation->registers_saved;
    bool saved = operation->registers_saved ||
                 (owns_save && ch32_save_registers(operation));
    bool success = saved && ch32_memory_write32(operation, address, value);
    if (owns_save && operation->registers_saved) {
        success =
            ch32_register_write(CH32_REG_X8, operation->saved_x8) &&
            ch32_register_write(CH32_REG_X9, operation->saved_x9) &&
            success;
        operation->registers_saved = false;
    }
    return success;
}

bool ch32_debug_flash_begin(ch32_operation_t* operation) {
    if (!ch32_save_registers(operation)) {
        return false;
    }
    if (!ch32_flash_prepare(operation, true)) {
        (void)ch32_flash_lock(operation, true);
        (void)ch32_register_write(CH32_REG_X8, operation->saved_x8);
        (void)ch32_register_write(CH32_REG_X9, operation->saved_x9);
        operation->registers_saved = false;
        return false;
    }
    return true;
}

bool ch32_debug_flash_erase(
    ch32_operation_t* operation, uint32_t address, uint32_t length) {
    if ((address & 0x3fu) || (length == 0) ||
        (address < CH32_FLASH_BASE) ||
        (address > CH32_FLASH_BASE + CH32_FLASH_SIZE) ||
        (length > CH32_FLASH_BASE + CH32_FLASH_SIZE - address)) {
        return false;
    }
    for (uint32_t current = address;
         current < address + length;
         current += 0x40u) {
        if (!ch32_flash_erase_fast_page(operation, current)) {
            return false;
        }
    }
    return true;
}

bool ch32_debug_flash_program_page(
    ch32_operation_t* operation,
    uint32_t address,
    const uint8_t* data,
    uint32_t length) {
    uint8_t page[0x40u];
    if ((address & 0x3fu) || !length || (length > sizeof(page)) ||
        (address < CH32_FLASH_BASE) ||
        (address > CH32_FLASH_BASE + CH32_FLASH_SIZE - sizeof(page))) {
        return false;
    }
    memset(page, 0xff, sizeof(page));
    memcpy(page, data, length);
    if (!ch32_flash_wait(operation) ||
        !ch32_flash_set_control(operation, CH32_FLASH_CTLR_PAGE_PG) ||
        !ch32_flash_set_control(operation, CH32_FLASH_CTLR_BUF_RST) ||
        !ch32_flash_wait(operation)) {
        return false;
    }
    for (uint32_t offset = 0; offset < sizeof(page); offset += 4u) {
        uint32_t value;
        memcpy(&value, &page[offset], sizeof(value));
        if (!ch32_memory_write32(operation, address + offset, value) ||
            !ch32_flash_set_control(operation, CH32_FLASH_CTLR_BUF_LOAD) ||
            !ch32_flash_wait(operation)) {
            return false;
        }
    }
    return ch32_memory_write32(operation, CH32_FLASH_ADDR, address) &&
           ch32_flash_set_control(operation, CH32_FLASH_CTLR_STRT) &&
           ch32_flash_wait(operation) &&
           ch32_flash_clear_control(operation, CH32_FLASH_CTLR_PAGE_PG);
}

bool ch32_debug_flash_end(ch32_operation_t* operation) {
    bool success = ch32_flash_lock(operation, true);
    if (operation->registers_saved) {
        success =
            ch32_register_write(CH32_REG_X8, operation->saved_x8) &&
            ch32_register_write(CH32_REG_X9, operation->saved_x9) &&
            success;
        operation->registers_saved = false;
    }
    return success;
}
