/*
    spirom stuff for the universal programmer 'plank' (https:// xx) 
    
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
#include "commands/up/spirom.h"

static void spiromreadid(void);


enum uptest_actions_enum {
    UP_SPIROM_READID,
};

static const bp_command_action_t uptest_action_defs[] = {
    { UP_SPIROM_READID, "readid", T_HELP_UP_SPIROM_READID },
};

static const char* const usage[] = { "spirom readid",
                                     "Read 8 pin SPI ROM JEDEC ID:%s spirom readid" };

const bp_command_def_t up_spirom_def = {
    .name         = "spirom",
    .description  = T_HELP_UP_SPIROM,
    .actions      = uptest_action_defs,
    .action_count = count_of(uptest_action_defs),
    .opts         = NULL,
    .usage        = usage,
    .usage_count  = count_of(usage),
};

void up_spirom_handler(struct command_result* res)
{
    uint32_t action;

    if (bp_cmd_help_check(&up_spirom_def, res->help_flag)) {
        return;
    }

    if(!ui_help_check_vout_vref())
    {
        return;
    }

    if(!bp_cmd_get_action(&up_spirom_def, &action)){
        bp_cmd_help_show(&up_spirom_def);
        return;
    }

    switch(action)
    {
      case UP_SPIROM_READID:
        spiromreadid();
        break;
      default: //should never get here, should throw help
        printf("No action defined (test, vtest, dram, logic, buffer, eprom)\r\n");
        system_config.error = 1;  
        return;
    }
    
    up_init();      // to be sure
    up_setvcc(0);  // to be sure
    up_setvpp(0);  // to be sure
}


/// --------------------------------------------------------------------- spirom helpers
static void spiromreadid(void)
{
  uint32_t dutin, id, id2;
  char c;
  
  up_icprint(8, 8, 4, 33);
  
  printf("Is this correct? y to continue\r\n");
  while(!rx_fifo_try_get(&c));
  if(c!='y')
  {
    printf("Aborted!!\r\n");
    system_config.error = 1;
    return;
  }
  
  up_setpullups(UP_SPIROM_8PIN_PU);
  up_setdirection(UP_SPIROM_8PIN_DIR);
  up_setvcc(1);
  up_setvpp(0);
  
  dutin=(UP_SPIROM_8PIN_CS|UP_SPIROM_8PIN_WP|UP_SPIROM_8PIN_HOLD);
  up_pins(dutin);

  // command 0x90
  dutin=up_setcs(dutin, UP_SPIROM_8PIN_CS, UP_SPIMODE0_CS0_MSB, UP_CS_ACTIVE);
     up_sendspi(dutin, UP_SPIROM_8PIN_MOSI, UP_SPIROM_8PIN_MISO, UP_SPIROM_8PIN_CLK, 0,  8, UP_SPIMODE0_CS0_MSB, 0x90);
     up_sendspi(dutin, UP_SPIROM_8PIN_MOSI, UP_SPIROM_8PIN_MISO, UP_SPIROM_8PIN_CLK, 0, 24, UP_SPIMODE0_CS0_MSB, 0);
  id=up_sendspi(dutin, UP_SPIROM_8PIN_MOSI, UP_SPIROM_8PIN_MISO, UP_SPIROM_8PIN_CLK, 0, 16, UP_SPIMODE0_CS0_MSB, 0);
  dutin=up_setcs(dutin, UP_SPIROM_8PIN_CS, UP_SPIMODE0_CS0_MSB, UP_CS_INACTIVE);
  
  // command 0x9F
  dutin=up_setcs(dutin, UP_SPIROM_8PIN_CS, UP_SPIMODE0_CS0_MSB, UP_CS_ACTIVE);
      up_sendspi(dutin, UP_SPIROM_8PIN_MOSI, UP_SPIROM_8PIN_MISO, UP_SPIROM_8PIN_CLK, 0,  8, UP_SPIMODE0_CS0_MSB, 0x9F);
  id2=up_sendspi(dutin, UP_SPIROM_8PIN_MOSI, UP_SPIROM_8PIN_MISO, UP_SPIROM_8PIN_CLK, 0, 24, UP_SPIMODE0_CS0_MSB, 0);
  dutin=up_setcs(dutin, UP_SPIROM_8PIN_CS, UP_SPIMODE0_CS0_MSB, UP_CS_INACTIVE);
  
  printf(" id-0x90=%08X id-0x9F=%08X\r\n", id, id2);
  
  up_setvcc(0);
  up_setvpp(0);
}


