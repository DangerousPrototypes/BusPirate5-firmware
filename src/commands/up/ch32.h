/*
 * Copyright (c) 2026 Bus Pirate (http://buspirate.com)
 */

#ifndef BP_COMMANDS_UP_CH32_H
#define BP_COMMANDS_UP_CH32_H

/**
 * @brief Handle UniProg controller maintenance commands.
 */
void up_ch32_handler(struct command_result* res);
extern const struct bp_command_def up_ch32_def;

#endif
