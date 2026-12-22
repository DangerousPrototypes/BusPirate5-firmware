/*
    hardware 'driver' for the universal programmer 'plank' (https:// xx) 
    
    (C) Chris van Dongen 2025-26

*/

#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "pirate.h"
#include "command_struct.h"       // File system related
#include "fatfs/ff.h"       // File system related
#include "pirate/storage.h" // File system related
#include "lib/bp_args/bp_cmd.h" // Command definition, help and argument parsing
// #include "ui/ui_prompt.h" // User prompts and menu system
// #include "ui/ui_const.h"  // Constants and strings
#include "ui/ui_help.h"    // Functions to display help in a standardized way
#include "system_config.h" // Stores current Bus Pirate system configuration
#include "pirate/amux.h"   // Analog voltage measurement functions
#include "pirate/button.h" // Button press functions
#include "msc_disk.h"
#include "pirate/hwspi.h"
#include "pirate/lsb.h"
#include "ui/ui_term.h"
#include "bytecode.h"   
#include "pirate/bio.h"
#include "usb_rx.h"
#include "pirate/mem.h"

#include "mode/up.h"
#include "commands/up/universalprogrammer_pinout.h"
#include "commands/up/test.h"

static void up_test(void);
static void up_vtest(void);


enum uptest_actions_enum {
    UP_TEST_HW,
    UP_TEST_VOLT,
};

static const bp_command_action_t uptest_action_defs[] = {
    { UP_TEST_HW,   "hw",    T_HELP_UP_TEST_HW },
    { UP_TEST_VOLT, "volts", T_HELP_UP_TEST_VOLTS },
};

static const char* const usage[] = { "test [hw|volts]",
                                     "Adapter hardware test:%s test hw",
                                     "Adapter voltage test:%s test volts" };

const bp_command_def_t up_test_def = {
    .name         = "test",
    .description  = T_HELP_UP_TEST,
    .actions      = uptest_action_defs,
    .action_count = count_of(uptest_action_defs),
    .opts         = NULL,
    .usage        = usage,
    .usage_count  = count_of(usage),
};

void up_test_handler(struct command_result* res)
{
    uint32_t action;

    if (bp_cmd_help_check(&up_test_def, res->help_flag)) {
        return;
    }

    if(!ui_help_check_vout_vref())
    {
    //    return;
    }

    if(!bp_cmd_get_action(&up_test_def, &action)){
        bp_cmd_help_show(&up_test_def);
        return;
    }

    if(up_starthw())
    {
      printf("Failed to bring up the UP\r");
      return;
    }

    switch(action)
    {
      case UP_TEST_HW:
        up_test();
        break;
      case UP_TEST_VOLT:
        up_vtest();
        break;
      default: //should never get here, should throw help
        printf("No action defined (test, vtest, dram, logic, buffer, eprom)\r\n");
        system_config.error = 1;  
        //return;
    }
    
    up_stophw();
    
    up_init();      // to be sure
    up_setvcc(0);  // to be sure
    up_setvpp(0);  // to be sure
}


/// --------------------------------------------------------------------- Hardware test
// let the user tweak the voltages
void up_vtest(void)
{
  char c;
  
  up_setvpp(0);
  up_setvcc(0);
  up_setpullups(0);              // disable pullups
  up_setdirection(0xFFFFFFFFl);  // all inputs
  
  printf("IC disconnected?\r\n");
  
  while(!rx_fifo_try_get(&c));
  if(c!='y')
  {
    printf("Aborted!!\r\n");
    system_config.error = 1;
    return;
  }
  
  up_setvpp(2);
  up_setvcc(2);
  printf("Voltage present on Vcc and Vpp terminals!\r\n");
  printf("Tweak Vdd and Vpp to desired value. Press any key to continue\r\n");
  
  
  while(!rx_fifo_try_get(&c))
  {
    printf("Vcc=%d.%03d  ", (5*(*hw_pin_voltage_ordered[M_UP_VSENSE_VCC + 1]) / 1000), ((5*(*hw_pin_voltage_ordered[M_UP_VSENSE_VCC + 1])) % 1000));
    printf("Vpp=%d.%03d \r", (5*(*hw_pin_voltage_ordered[M_UP_VSENSE_VPP + 1]) / 1000), ((5*(*hw_pin_voltage_ordered[M_UP_VSENSE_VPP + 1])) % 1000));
    
    busy_wait_us(1000);
  }

  printf("\r\n");

  up_setvpp(0);
  up_setvcc(0);
}

// new basic test
void up_test(void)
{
  int i;
  uint32_t dutin, dutout;
  char c;
 
  printf("Is no chip attached?\r\n");
  while(!rx_fifo_try_get(&c));
  if(c!='y')
  {
    printf("Aborted!!\r\n");
    system_config.error = 1;
    return;
  }

  // output test
  printf("1. Output test\r\n");
  up_setvcc(0);
  up_setvpp(0);
  up_setpullups(0);
  up_setdirection(0);
  up_pins(0);
  
  for(i=0; i<32; i++)
  {
    up_pins(matrix[i]);
    printf(" IO%02d = 1\r", i+1);
    while(!rx_fifo_try_get(&c));
  }
  printf("\r\n");
  
  // input test
  printf("2. Input test (pullups on, use GND)\r\n");
  up_setdirection(0xFFFFFFFFl);
  up_setpullups(0xFFFFFFFFl);
  while(!rx_fifo_try_get(&c))
  {
    dutout=up_pins(0);
    for(i=0; i<32; i++)
    {
      if(!(dutout&matrix[i])) printf(" IO%02d low\r", i+1);
    }
    busy_wait_us(200);
  }
  printf("\r\n");

  // Vcc voltage rail test
  // TODO; wait for new hardware and test it
  printf("3a. Vcc Voltagerail test\r\n");
  
  printf("Vcc=0\r\n");
  up_setvcc(0);
  while(!rx_fifo_try_get(&c));
  
  printf("Vcc=Vcc\r\n");
  up_setvcc(1);
  while(!rx_fifo_try_get(&c));
  
  printf("Vcc=Vcch\r\n");
  up_setvcc(2);
  while(!rx_fifo_try_get(&c));
  
  up_setvcc(0);
  
  // Vpp voltage rail test
  // TODO; wait for new hardware and test it
  printf("3b. Vpp Voltagerail test\r\n");
  
  printf("Vpp=0\r\n");
  up_setvpp(0);
  while(!rx_fifo_try_get(&c));
  
  printf("Vpp=Vcc\r\n");
  up_setvpp(1);
  while(!rx_fifo_try_get(&c));
  
  printf("Vcc=Vcch\r\n");
  up_setvpp(2);
  while(!rx_fifo_try_get(&c));
  
  up_setvpp(0);
  
  // Vcch, VppH measurement
  // TODO: wait for new hardware
  printf("3c. voltages\r\n");
  while(!rx_fifo_try_get(&c))
  {
    printf("Vcc=%d.%03d  ", (5*(*hw_pin_voltage_ordered[M_UP_VSENSE_VCC + 1]) / 1000), (5*(*hw_pin_voltage_ordered[M_UP_VSENSE_VCC + 1]) % 1000));
    printf("Vpp=%d.%03d \r", (5*(*hw_pin_voltage_ordered[M_UP_VSENSE_VPP + 1]) / 1000), (5*(*hw_pin_voltage_ordered[M_UP_VSENSE_VPP + 1]) % 1000));
  }
}

