/*
 * Copyright (c) 2024 Aleksey
 * SPDX-License-Identifier: MIT
 *
 * Adapted from Apache02/pico-rvd at
 * 868b6de179208a21eee4f50a106747adea6edc60.
 * Modified by: Bus Pirate project, 2026
 */

#ifndef BP_BINMODE_PICORVD_GDB_H
#define BP_BINMODE_PICORVD_GDB_H

void picorvd_gdb_setup(void);
void picorvd_gdb_service(void);
void picorvd_gdb_cleanup(void);
extern const char picorvd_gdb_name[];

#endif
