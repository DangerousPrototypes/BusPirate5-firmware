/*
 * SPDX-FileCopyrightText: 2015-2023 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 * SPDX-FileContributor: Added Dosilicon DS35Q1GA support
 * SPDX-FileContributor: Added GigaDevice GD5F1GM7 support
 */

#pragma once

#include <stdint.h>
#include "../spi_nand_flash.h"
#include "nand_flash_chip.h"

typedef struct {
    const char *name;
    uint8_t manufacturer_id;
    esp_err_t (*init)(spi_nand_flash_device_t *dev);
} spi_nand_flash_manufacturer_info_t;

typedef struct {
    uint8_t manufacturer_id;
    uint16_t device_id;
    const char *model_name;
    uint16_t capacity_mbit;
    uint8_t log2_page_size;
    uint8_t log2_ppb;
    uint32_t num_blocks;
    uint32_t read_page_delay_us;
    uint32_t erase_block_delay_us;
    uint32_t program_page_delay_us;
    uint32_t num_planes;
    uint32_t flags;
    uint8_t ecc_status_bits;
    uint8_t has_quad_enable_bit;
    uint8_t quad_enable_bit_pos;
} spi_nand_flash_device_info_t;

// Manufacturer IDs (MI) and device IDs (DI) for supported NAND flash devices.
#define SPI_NAND_FLASH_GIGADEVICE_MI  0xC8
#define SPI_NAND_FLASH_ALLIANCE_MI    0x52
#define SPI_NAND_FLASH_WINBOND_MI     0xEF
#define SPI_NAND_FLASH_MICRON_MI      0x2C
#define SPI_NAND_FLASH_ZETTA_MI       0xBA
#define SPI_NAND_FLASH_XTX_MI         0x0B
#define SPI_NAND_FLASH_DOSILICON_MI   0xE5

// Keep manufacturer names and detection callbacks in this table. Device-specific
// configuration belongs in SPI_NAND_FLASH_DEVICE_TABLE below.
#define SPI_NAND_FLASH_MANUFACTURER_TABLE                                                        \
{                                                                                                \
    {"GigaDevice",       SPI_NAND_FLASH_GIGADEVICE_MI, spi_nand_gigadevice_init},                \
    {"Alliance Memory",  SPI_NAND_FLASH_ALLIANCE_MI,   spi_nand_alliance_init},                  \
    {"Winbond",          SPI_NAND_FLASH_WINBOND_MI,    spi_nand_winbond_init},                   \
    {"Micron",           SPI_NAND_FLASH_MICRON_MI,     spi_nand_micron_init},                    \
    {"Zetta",            SPI_NAND_FLASH_ZETTA_MI,      spi_nand_zetta_init},                     \
    {"XTX",              SPI_NAND_FLASH_XTX_MI,        spi_nand_xtx_init},                       \
    {"Dosilicon",        SPI_NAND_FLASH_DOSILICON_MI,  spi_nand_dosilicon_init},                \
}

// | manufacturer | ID | model | capacity Mbit | log2 page | log2 pages/block | blocks |
// | read us | erase us | program us | planes | flags | ECC bits | quad-enable bit | bit position |
#define SPI_NAND_FLASH_DEVICE_TABLE                                                                                \
{                                                                                                                  \
    {SPI_NAND_FLASH_GIGADEVICE_MI, 0x51, "GD5F1GQ5UExxG", 1024, 11, 6, 1024, 25, 3200, 380, 1, 0, 2, 1, 0}, \
    {SPI_NAND_FLASH_GIGADEVICE_MI, 0x41, "GD5F1GQ5RExxG", 1024, 11, 6, 1024, 25, 3200, 380, 1, 0, 2, 1, 0}, \
    {SPI_NAND_FLASH_GIGADEVICE_MI, 0x31, "GD5F1GQ5UExxH", 1024, 11, 6, 1024, 25, 3200, 380, 1, 0, 2, 1, 0}, \
    {SPI_NAND_FLASH_GIGADEVICE_MI, 0x21, "GD5F1GQ5RExxH", 1024, 11, 6, 1024, 25, 3200, 380, 1, 0, 2, 1, 0}, \
    {SPI_NAND_FLASH_GIGADEVICE_MI, 0x52, "GD5F2GQ5UExxG", 2048, 11, 6, 2048, 25, 3200, 380, 1, 0, 2, 1, 0}, \
    {SPI_NAND_FLASH_GIGADEVICE_MI, 0x42, "GD5F2GQ5RExxG", 2048, 11, 6, 2048, 25, 3200, 380, 1, 0, 2, 1, 0}, \
    {SPI_NAND_FLASH_GIGADEVICE_MI, 0x32, "GD5F2GQ5UExxH", 2048, 11, 6, 2048, 25, 3200, 380, 1, 0, 2, 1, 0}, \
    {SPI_NAND_FLASH_GIGADEVICE_MI, 0x22, "GD5F2GQ5xExxH", 2048, 11, 6, 2048, 25, 3200, 380, 1, 0, 2, 1, 0}, \
    {SPI_NAND_FLASH_GIGADEVICE_MI, 0x55, "GD5F4GQ6UExxG", 4096, 11, 6, 4096, 25, 3200, 380, 1, 0, 2, 1, 0}, \
    {SPI_NAND_FLASH_GIGADEVICE_MI, 0x45, "GD5F4GQ6RExxG", 4096, 11, 6, 4096, 25, 3200, 380, 1, 0, 2, 1, 0}, \
    {SPI_NAND_FLASH_GIGADEVICE_MI, 0x35, "GigaDevice 4 Gbit (ID 0x35)", 4096, 11, 6, 4096, 25, 3200, 380, 1, 0, 2, 1, 0}, \
    {SPI_NAND_FLASH_GIGADEVICE_MI, 0x25, "GigaDevice 4 Gbit (ID 0x25)", 4096, 11, 6, 4096, 25, 3200, 380, 1, 0, 2, 1, 0}, \
    {SPI_NAND_FLASH_GIGADEVICE_MI, 0x91, "GD5F1GM7UExxG", 1024, 11, 6, 1024, 25, 3200, 380, 1, 0, 3, 1, 0}, \
    {SPI_NAND_FLASH_GIGADEVICE_MI, 0x81, "GD5F1GM7RExxG", 1024, 11, 6, 1024, 25, 3200, 380, 1, 0, 3, 1, 0}, \
    {SPI_NAND_FLASH_GIGADEVICE_MI, 0x95, "GD5F4GM8UExxG", 4096, 11, 6, 4096, 25, 3200, 380, 1, 0, 3, 1, 0}, \
    {SPI_NAND_FLASH_GIGADEVICE_MI, 0x85, "GD5F4GM8RExxG", 4096, 11, 6, 4096, 25, 3200, 380, 1, 0, 3, 1, 0}, \
    {SPI_NAND_FLASH_GIGADEVICE_MI, 0x92, "GD5F2GM7UExxG", 2048, 11, 6, 2048, 25, 3200, 380, 1, 0, 3, 1, 0}, \
    {SPI_NAND_FLASH_GIGADEVICE_MI, 0x82, "GD5F2GM7RExxG", 2048, 11, 6, 2048, 25, 3200, 380, 1, 0, 3, 1, 0}, \
    {SPI_NAND_FLASH_ALLIANCE_MI, 0x25, "AS5F31G04SND-08LIN", 1024, 11, 6, 1024, 60, 3000, 630, 1, 0, 2, 1, 0}, \
    {SPI_NAND_FLASH_ALLIANCE_MI, 0x2E, "AS5F32G04SND-08LIN", 2048, 11, 6, 2048, 60, 3000, 630, 1, 0, 2, 1, 0}, \
    {SPI_NAND_FLASH_ALLIANCE_MI, 0x8E, "AS5F12G04SND-10LIN", 2048, 11, 6, 2048, 60, 3000, 630, 1, 0, 2, 1, 0}, \
    {SPI_NAND_FLASH_ALLIANCE_MI, 0x2F, "AS5F34G04SND-08LIN", 4096, 11, 6, 4096, 60, 3000, 630, 1, 0, 2, 1, 0}, \
    {SPI_NAND_FLASH_ALLIANCE_MI, 0x8F, "AS5F14G04SND-10LIN", 4096, 11, 6, 4096, 60, 3000, 630, 1, 0, 2, 1, 0}, \
    {SPI_NAND_FLASH_ALLIANCE_MI, 0x2D, "AS5F38G04SND-08LIN", 8192, 12, 6, 4096, 130, 3000, 630, 1, 0, 2, 1, 0}, \
    {SPI_NAND_FLASH_ALLIANCE_MI, 0x8D, "AS5F18G04SND-10LIN", 8192, 12, 6, 4096, 130, 3000, 630, 1, 0, 2, 1, 0}, \
    {SPI_NAND_FLASH_WINBOND_MI, 0xAA20, "W25N512GVxIG/IT", 512, 11, 6, 512, 10, 2500, 320, 1, 0, 2, 0, 0}, \
    {SPI_NAND_FLASH_WINBOND_MI, 0xBA20, "W25N512GWxxR/T", 512, 11, 6, 512, 10, 2500, 320, 1, 0, 2, 0, 0}, \
    {SPI_NAND_FLASH_WINBOND_MI, 0xAA21, "W25N01GVxxxG/T/R", 1024, 11, 6, 1024, 10, 2500, 320, 1, 0, 2, 0, 0}, \
    {SPI_NAND_FLASH_WINBOND_MI, 0xBA21, "W25N01GWxxxG/T", 1024, 11, 6, 1024, 10, 2500, 320, 1, 0, 2, 0, 0}, \
    {SPI_NAND_FLASH_WINBOND_MI, 0xBC21, "W25N01JWxxxG/T", 1024, 11, 6, 1024, 10, 2500, 320, 1, 0, 2, 0, 0}, \
    {SPI_NAND_FLASH_WINBOND_MI, 0xAA22, "W25N02KVxxIR/U", 2048, 11, 6, 2048, 10, 2500, 320, 1, 0, 2, 0, 0}, \
    {SPI_NAND_FLASH_WINBOND_MI, 0xAA23, "W25N04KVxxIR/U", 4096, 11, 6, 4096, 10, 2500, 320, 1, 0, 2, 0, 0}, \
    {SPI_NAND_FLASH_MICRON_MI, 0x34, "MT29F4G01ABAFD", 4096, 12, 6, 2048, 115, 2000, 240, 1, 0, 3, 0, 0}, \
    {SPI_NAND_FLASH_MICRON_MI, 0x14, "MT29F1G01ABAFD", 1024, 11, 6, 1024, 46, 2000, 220, 1, 0, 3, 0, 0}, \
    {SPI_NAND_FLASH_MICRON_MI, 0x15, "MT29F1G01ABAFD (1.8 V)", 1024, 11, 6, 1024, 46, 2000, 220, 1, 0, 3, 0, 0}, \
    {SPI_NAND_FLASH_MICRON_MI, 0x24, "MT29F2G01ABAGD", 2048, 11, 6, 2048, 55, 2000, 220, 2, NAND_FLAG_HAS_PROG_PLANE_SELECT | NAND_FLAG_HAS_READ_PLANE_SELECT, 3, 0, 0}, \
    {SPI_NAND_FLASH_ZETTA_MI, 0x71, "ZD35Q1GC", 1024, 11, 6, 1024, 45, 2000, 320, 1, NAND_FLAG_COPY_REQUIRES_PROGRAM_LOAD, 2, 1, 0}, \
    {SPI_NAND_FLASH_XTX_MI, 0x37, "XT26G08D", 8192, 12, 6, 4096, 50, 3500, 650, 1, 0, 2, 1, 0}, \
    {SPI_NAND_FLASH_DOSILICON_MI, 0x71, "DS35Q1GA", 1024, 11, 6, 1024, 60, 2000, 320, 1, NAND_FLAG_COPY_REQUIRES_PROGRAM_LOAD, 2, 1, 0}, \
}

esp_err_t spi_nand_flash_apply_device_info(spi_nand_flash_device_t *dev,
                                           uint8_t manufacturer_id,
                                           uint16_t device_id);
