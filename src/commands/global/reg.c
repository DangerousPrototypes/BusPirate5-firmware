#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "pirate.h"
#include "system_config.h"
#include "command_struct.h"
#include "ui/ui_term.h"
#include "pirate/amux.h"
#include "pirate/pullup.h"
#include "hardware/i2c.h"
#include "lib/bp_args/bp_cmd.h"

static const char* const usage[] = {
    "reg i2c",
    "Dump board I/O expander registers:%s reg i2c",
};

enum reg_actions {
    REG_I2C = 1,
};

static const bp_command_action_t reg_action_defs[] = {
    { REG_I2C, "i2c", 0 },
};

const bp_command_def_t reg_def = {
    .name = "reg",
    .description = 0,
    .actions = reg_action_defs,
    .action_count = count_of(reg_action_defs),
    .usage = usage,
    .usage_count = count_of(usage),
};

//return true for success, false for failure
bool reg_read_i2c(uint8_t addr, uint8_t reg, uint8_t *data, uint8_t len) {  
    uint8_t data_out[2];
    data_out[0] = reg;
    i2c_busy_wait(true); 
    bool result = i2c_write_blocking(BP_I2C_PORT, addr, data_out, 1, false) == PICO_ERROR_GENERIC ? false : true;
    if(result) {
        result = i2c_read_blocking(BP_I2C_PORT, addr, data, len, false) == PICO_ERROR_GENERIC ? false : true;
    }
    i2c_busy_wait(false);
    return result;
}

static void reg_print_bin(uint8_t *value){
    for(uint8_t j=0; j<2; j++){
        for(uint8_t i=0; i<8; i++){
            printf("%d", (value[j] & (1<<i)) ? 1 : 0);
        }
        printf(" ");
    }
}

void reg_print_reg(uint8_t addr, uint8_t reg){
    uint8_t data[2];
    printf("REG: %02x\t| ", reg);
    if(!reg_read_i2c(addr, reg, data, 2)) {
        printf("I2C read error\r\n");
        return;
    }
    //printf("%02x %02x | ", data[0], data[1]); 
    reg_print_bin(data);
    printf("\r\n");
}

void reg_i2c_reg(uint8_t addr){
    printf("IN ");
    reg_print_reg(addr, 0x00); //input register
    printf("OUT ");
    reg_print_reg(addr, 0x02); //output register
    printf("DIR ");
    reg_print_reg(addr, 0x06); //configuration register
}

void reg_i2c_dump(void) {
    uint8_t data[2];
    printf("I2C Dump:\r\nPullx 4:7 (0x20):\r\n");
    reg_i2c_reg(0x20);
    printf("Pullx 0:3 (0x21):\r\n");
    reg_i2c_reg(0x21);
    printf("IO EXP (0x22):\r\n");
    reg_i2c_reg(0x22);
}

void reg_handler(struct command_result* res) {
    if (bp_cmd_help_check(&reg_def, res->help_flag)) {
        return;
    }

    uint32_t action = 0;
    if (!bp_cmd_get_action(&reg_def, &action)) {
        return;
    }

    switch (action) {
        case REG_I2C:
            reg_i2c_dump();
            break;
    }
}
