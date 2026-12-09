/**
 * @file p_pullups.c
 * @brief Pull-up and pull-down resistor command implementation.
 * @details BP5 and BP6 provide a fixed 10K pull-up network. BP7 provides
 *          programmable pull-up and pull-down networks controlled over I2C.
 *
 *          The p/P commands support:
 *          - p: Disable all pullups/pulldowns
 *          - P: Enable pullups with configuration
 *
 *          Command syntax (BP7 with I2C resistor network):
 *          - P [value] [-d] [-p <pins>]
 *          - Values: OFF, 1.3K, 1.5K, 1.8K, 2.2K, 3.2K, 4.7K, 10K, 100K
 *          - -d: Pull down instead of pull up
 *          - -p: Specify pins (e.g., -p 0123 for pins 0-3)
 *
 *          Hardware implementation:
 *          - BP7 uses two I2C resistor-network expanders.
 *          - Four selectable resistors per pin: 2.2K, 4.7K, 10K, and 100K.
 *          - Values achieved by parallel combination
 *          - Direction controlled separately (pullup vs pulldown)
 *          - Unconfigured BP7 pins receive an independent 1M pull-down.
 */

#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "pirate.h"
#include "system_config.h"
#include "command_struct.h"
#include "ui/ui_term.h"
#include "ui/ui_help.h"
#include "pirate/amux.h"
#include "pirate/pullup.h"
#include "lib/bp_args/bp_cmd.h"
#if BP_HW_PULLX
    #include "hardware/i2c.h"
#endif

#if BP_HW_PULLX
    /// @brief Read consecutive BP7 pull resistor registers over I2C.
    /// @param addr 7-bit I2C device address
    /// @param reg first register address to read
    /// @param[out] data destination buffer
    /// @param len number of bytes to read
    /// @return true when the register read succeeds; false otherwise
const char* const p_usage[] = {
    "P [resistor value] [-d] [-p <pins>]",
    "Quick enable 10K pull-up resistors on all pins: P",
    "Enable 2.2K pull-up on all pins: P 2.2k",
    "Enable 1M pull-down on all pins: P 1M -d",
    "Enable 10K pull-up on pins 0 and 1: P 10k -p 01",  
    "Disable: p",
};

static const bp_command_opt_t pullx_opts[] = {
    { "down", 'd', BP_ARG_NONE, NULL, 0, NULL },
    { "pins", 'p', BP_ARG_REQUIRED, "01234567", 0, NULL },
    { 0 }
};

static const bp_command_positional_t pullx_positionals[] = {
    { "value", NULL, 0, false, NULL },
    { 0 }
};

const bp_command_def_t pullups_enable_def = {
    .name = "P",
    .description = T_HELP_GCMD_P,
    .opts = pullx_opts,
    .positionals = pullx_positionals,
    .positional_count = 1,
    .usage = p_usage,
    .usage_count = count_of(p_usage),
};

const bp_command_def_t pullups_disable_def = {
    .name = "p",
    .description = T_HELP_GCMD_P,
    .usage = p_usage,
    .usage_count = count_of(p_usage),
};
#else
const char* const p_usage[] = {
    "p|P",
    "Disable: p",
    "Enable: P",
};

const bp_command_def_t pullups_enable_def = {
    .name = "P",
    .description = T_HELP_GCMD_P,
    .usage = p_usage,
    .usage_count = count_of(p_usage),
};

const bp_command_def_t pullups_disable_def = {
    .name = "p",
    .description = T_HELP_GCMD_P,
    .usage = p_usage,
    .usage_count = count_of(p_usage),
};
#endif

#if BP_HW_PULLX

    //return true for success, false for failure
    bool pullup_read_reg(uint8_t addr, uint8_t reg, uint8_t *data, uint8_t len) {  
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

    /// @brief Print a two-byte register value in binary form.
    /// @param value two-byte register value
    /// @return None
    static void pullx_print_bin(uint8_t *value){
        for(uint8_t j=0; j<2; j++){
            for(uint8_t i=0; i<8; i++){
                printf("%d", (value[j] & (1<<i)) ? 1 : 0);
            }
            printf(" ");
        }
    }

    /// @brief Read and print a two-byte BP7 pull resistor register.
    /// @param addr 7-bit I2C device address
    /// @param reg first register address to read
    /// @return None
    void pullx_print_reg(uint8_t addr, uint8_t reg){
        uint8_t data[2];
        printf("Read: %02x | ", reg);
        if(!pullup_read_reg(addr, reg, data, 2)) {
            printf("I2C read error\r\n");
            return;
        }
        printf("%02x %02x | ", data[0], data[1]); 
        pullx_print_bin(data);
        printf("\r\n");
    }

    /// @brief Display the current BP7 pull resistor configuration.
    /// @return None
    void pullx_show_settings(void){
        //display the current configuration
        printf("\r\n%sPull resistor configuration:\r\n", ui_term_color_info());
        for(uint8_t i=0; i<BIO_MAX_PINS; i++) {
            printf("|  IO%d\t", i);
        }
        printf("|\r\n");
        for(uint8_t i=0; i<BIO_MAX_PINS; i++) {
            uint8_t pull;
            bool pull_up;
            pullx_get_pin(i, &pull, &pull_up);  

            if(pull == PULLX_OFF) {
                printf("|1M D\t");
            }else{
                printf("|%s %s\t", pullx_options[pull].name, pull_up ? "U" : "D");
            }
        }
        printf("|%s\r\n", ui_term_color_reset());

    }

    /// @brief Display the supported BP7 resistor values.
    /// @return None
    void pullx_show_values(void){
        printf("\r\nValid resistor values are:\r\n");
        for(uint8_t i=0; i<count_of(pullx_options); i++) {
            printf("%s ", pullx_options[i].name);
        }
        printf("\r\n");
    }

    /// @brief Parse BP7 pull resistor command-line arguments.
    /// @param[out] pullx selected pull resistor enum value
    /// @param[out] pin_args bit mask of selected I/O pins
    /// @param[out] direction true for pull-up, false for pull-down
    /// @return true when all arguments are valid; false otherwise
    bool pullx_parse_args(uint8_t *pullx, uint8_t *pin_args, bool *direction){

        //search for trailing arguments
        char action_str[9]; // somewhere to store the parameter string
        bool r_found = false; // default pullup value (10K)
        if (bp_cmd_get_positional_string(&pullups_enable_def, 1, action_str, sizeof(action_str))) {
            strupr(action_str);
            for(uint8_t i=0; i<count_of(pullx_options); i++) {
                if (strcmp(action_str, pullx_options[i].name) == 0) {
                    (*pullx) = pullx_options[i].pull;
                    r_found = true;
                    break;
                }
            }
            if(!r_found) {
                printf("Error: Invalid resistor value\r\n");
                pullx_show_values();
                return false;
            }
        }else{
            (*pullx) = PULLX_10K; //default to 10K
        }

        //pull up is the default
        if(bp_cmd_find_flag(&pullups_enable_def, 'd')) {
            (*direction) = 0;
        }else{
            (*direction) = 1;
        }

        (*pin_args)=0;
        if(bp_cmd_get_string(&pullups_enable_def, 'p', action_str, sizeof(action_str))) {
            for(uint8_t i=0; i<sizeof(action_str); i++) {
                if(action_str[i]==0) break;
                if(action_str[i] < '0' || action_str[i] > '7') {
                    printf("Invalid pin number: %c\r\n", action_str[i]);
                    return false;
                }
                //set bit in pin_args
                (*pin_args) |= 1<< (action_str[i] - '0');
            }
        }else{
            (*pin_args) = 0xff;
        }
        return true;
    }
#endif

/// @brief Enable the board-specific pull resistor hardware.
/// @note BP5 and BP6 enable 10K pull-ups; BP7 selects 10K pull-ups.
/// @return None
void pullups_enable(void) {
    system_config.pullup_enabled = 1;
    system_config.info_bar_changed = true;
    pullup_enable();
}

/// @brief Handle the P command to enable or configure pull resistors.
/// @param res command result used to report errors
/// @return None
void pullups_enable_handler(struct command_result* res) {
    if (bp_cmd_help_check(&pullups_enable_def, res->help_flag)) {
        #if BP_HW_PULLX
            pullx_show_values();
            pullx_show_settings();
        #endif
        return;
    }

    #if BP_HW_PULLX
        uint8_t pullx;
        uint8_t pin_args;
        bool direction;

        if(!pullx_parse_args(&pullx, &pin_args, &direction)) {
            pullx_show_settings(); 
            return;
        }

        // show the configuration
        printf("%sPull resistor: %s%s", 
            ui_term_color_info(),
            ui_term_color_reset(),
            pullx_options[pullx].name);
        if(pullx != PULLX_OFF) {
            printf("%s, Direction:%s %s", 
                ui_term_color_info(),
                ui_term_color_reset(),
                direction ? "UP" : "DOWN");
        }

        printf("%s, Pins:%s ", 
            ui_term_color_info(),
            ui_term_color_reset());
        if(pin_args == 0xff) {
            printf("All");
        }else{
            for(uint8_t i=0; i<BIO_MAX_PINS; i++) {
                if(pin_args & (1<<i)) {
                    printf("%d ", i);
                }
            }  
        }  
        printf("\r\n");

        //apply the settings and update the pullx configuration
        for(uint8_t i=0; i<BIO_MAX_PINS; i++) {
            if(pin_args & (1<<i)) {
                pullx_set_pin(i, pullx, direction);
            }
        }

        //show the settings
        pullx_show_settings();        

        //apply the settings
        if(!pullx_update()) {
            printf("\r\n%sError:%s VOUT voltage too low to enable pull-x\r\n", ui_term_color_error(), ui_term_color_reset());
            printf("%sSettings will be applied when VOUT voltage is sufficient%s\r\n", ui_term_color_info(), ui_term_color_reset());
        }
        amux_sweep();
        printf("\r\n");
    #else
        pullups_enable();
        amux_sweep();
        printf("%s%s:%s %s (%s @ %s%d.%d%sV)\r\n",
            ui_term_color_notice(),
            GET_T(T_MODE_PULLUP_RESISTORS),
            ui_term_color_reset(),
            GET_T(T_MODE_ENABLED),
            BP_HARDWARE_PULLUP_VALUE,
            ui_term_color_num_float(),
            hw_adc_voltage[HW_ADC_MUX_VREF_VOUT] / 1000,
            (hw_adc_voltage[HW_ADC_MUX_VREF_VOUT] % 1000) / 100,
            ui_term_color_reset());
    #endif

    ui_help_sanity_check(true, 0x00);

}

/// @brief Disable pull resistors or restore the BP7 default 1M pull-downs.
/// @return None
void pullups_disable(void) {   
    system_config.pullup_enabled = 0;
    system_config.info_bar_changed = true;
    // on pull-x any pins without up/down get 1M pull down automatically.
    pullup_disable();
}

/// @brief Handle the p command to disable pull resistors.
/// @param res command result used to report command-processing state
/// @return None
void pullups_disable_handler(struct command_result* res) {
    if (bp_cmd_help_check(&pullups_disable_def, res->help_flag)) {
        return;
    }

    pullups_disable();

    #if BP_HW_PULLX
        //show settings
        printf("%sPull-x resistors:%s %s",
            ui_term_color_notice(),
            ui_term_color_reset(),
            GET_T(T_MODE_DISABLED));
        printf("\r\n");
        pullx_show_settings();    
    #else
        printf("%s%s:%s %s",
            ui_term_color_notice(),
            GET_T(T_MODE_PULLUP_RESISTORS),
            ui_term_color_reset(),
            GET_T(T_MODE_DISABLED));
    #endif
  

}

/// @brief Initialize the board-specific pull resistor hardware.
/// @return None
void pullups_init(void) {
    pullup_init();
}
