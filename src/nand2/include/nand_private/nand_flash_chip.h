/*
 * SPDX-FileCopyrightText: 2015-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 * SPDX-FileContributor: Added Dosilicon DS35Q1GA support
 */

#pragma once

#include <stdint.h>
#include "../spi_nand_flash.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t spi_nand_winbond_init(spi_nand_flash_device_t *dev);
const char *spi_nand_winbond_manufacturer_name(void);
esp_err_t spi_nand_alliance_init(spi_nand_flash_device_t *dev);
const char *spi_nand_alliance_manufacturer_name(void);
esp_err_t spi_nand_gigadevice_init(spi_nand_flash_device_t *dev);
const char *spi_nand_gigadevice_manufacturer_name(void);
esp_err_t spi_nand_micron_init(spi_nand_flash_device_t *dev);
const char *spi_nand_micron_manufacturer_name(void);
esp_err_t spi_nand_zetta_init(spi_nand_flash_device_t *dev);
const char *spi_nand_zetta_manufacturer_name(void);
esp_err_t spi_nand_xtx_init(spi_nand_flash_device_t *dev);
const char *spi_nand_xtx_manufacturer_name(void);
esp_err_t spi_nand_dosilicon_init(spi_nand_flash_device_t *dev);
const char *spi_nand_dosilicon_manufacturer_name(void);

#ifdef __cplusplus
}
#endif
