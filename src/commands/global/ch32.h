/*
 * Copyright (c) 2026 Bus Pirate (http://buspirate.com)
 */

#ifndef BP_COMMANDS_GLOBAL_CH32_H
#define BP_COMMANDS_GLOBAL_CH32_H

/**
 * @brief Handle global CH32 programming commands.
 */
void ch32_handler(struct command_result* res);
extern const struct bp_command_def ch32_def;

#endif
