/*
    display test for the universal programmer 'plank' (https:// xx) 
    
    (C) Chris van Dongen 2025-26

*/

#include <stdio.h>
#include <string.h>
#include <strings.h>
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
#include "commands/up/up_lutdl1414.h"
#include "commands/up/display.h"

static void testdl1414(void);
static void testtil305(void);

typedef struct {
  const char* name;
  void (*test)(void);
} up_display_device_t;

static const up_display_device_t up_display_devices[] = {
  {"dl1414", testdl1414},
  {"til305", testtil305},
};

static const up_display_device_t* up_display_find(const char* name)
{
  for (size_t i = 0; i < count_of(up_display_devices); i++) {
    if (strcasecmp(name, up_display_devices[i].name) == 0) {
      return &up_display_devices[i];
    }
  }
  return NULL;
}

static void up_display_print_types(void)
{
  printf(" available are:");
  for (size_t i = 0; i < count_of(up_display_devices); i++) {
    printf("%s %s", (i ? "," : ""), up_display_devices[i].name);
  }
  printf("\r\n");
}



enum uptest_actions_enum {
    UP_DISPLAY_TEST,
};

static const bp_command_action_t uptest_action_defs[] = {
    { UP_DISPLAY_TEST, "test", T_HELP_UP_DISPLAY_TEST },
};

static const char* const usage[] = { "display test <device>",
                                     "Test a DL1414 display:%s display test dl1414",
                                     "Test a TIL305 display:%s display test til305" };

const bp_command_def_t up_display_def = {
    .name         = "display",
    .description  = T_HELP_UP_DISPLAY,
    .actions      = uptest_action_defs,
    .action_count = count_of(uptest_action_defs),
    .opts         = NULL,
    .usage        = usage,
    .usage_count  = count_of(usage),
};

void up_display_handler(struct command_result* res)
{
    uint32_t action;
    char type[16];
    const up_display_device_t* dev;

    if (bp_cmd_help_check(&up_display_def, res->help_flag)) {
        return;
    }

    if(!ui_help_check_vout_vref())
    {
        return;
    }

    if(!bp_cmd_get_action(&up_display_def, &action)){
        bp_cmd_help_show(&up_display_def);
        return;
    }

    switch(action)
    {
      case UP_DISPLAY_TEST:
        if (!bp_cmd_get_positional_string(&up_display_def, 2, type, sizeof(type)))
        {
          printf("you need to specify the display type\r\n");
          up_display_print_types();
          system_config.error = 1;
          return;
        }

        dev = up_display_find(type);
        if(!dev)
        {
          printf("DISPLAY type unknown\r\n");
          up_display_print_types();
          system_config.error = 1;
          return;
        }

        dev->test();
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


/// --------------------------------------------------------------------- display helpers

void putc_dl1414(uint8_t addr, uint8_t c)
{
  uint32_t dutin;
  
  dutin=lut_dl1414[(c&0x7F)];
  dutin|=((addr&0x01)?UP_DL1414_A0:0);
  dutin|=((addr&0x02)?UP_DL1414_A1:0);
  
  up_pins(dutin|UP_DL1414_WR);
  up_pins(dutin             );
  up_pins(dutin|UP_DL1414_WR);
}

static void testdl1414(void)
{
  int i;
  uint32_t dutin;
  char c;

  up_icprint(12, 6, 7, 33);
  
  printf("Is this correct? y to continue\r\n");
  while(!rx_fifo_try_get(&c));
  if(c!='y')
  {
    printf("Aborted!!\r\n");
    system_config.error = 1;
    return;
  }
  
  up_setvcc(1);
  up_setpullups(UP_DL1414_PU);
  up_setdirection(UP_DL1414_DIR);
  
  for(i=0x00; i<0x80; i++)
  {
    putc_dl1414(3, i);
    putc_dl1414(2, i);
    putc_dl1414(1, i);
    putc_dl1414(0, i);
    
    printf("display: %c%c%c%c\r", (i>0x1f?i:' '), (i>0x1f?i:' '), (i>0x1f?i:' '), (i>0x1f?i:' '));
    busy_wait_us(500000);
  }
  
  printf("display:     \r\n");
  // turn display off (display space)
  putc_dl1414(3, ' ');
  putc_dl1414(2, ' ');
  putc_dl1414(1, ' ');
  putc_dl1414(0, ' ');

}

static void testtil305(void)
{
  int i;
  char c;
  
  up_icprint(14, 33, 33, 33);
  
  printf("Is this correct? y to continue\r\n");
  while(!rx_fifo_try_get(&c));
  if(c!='y')
  {
    printf("Aborted!!\r\n");
    system_config.error = 1;
    return;
  }
  
  up_setpullups(UP_TIL305_PU);
  up_setdirection(UP_TIL305_DIR);

  up_pins(UP_TIL305_COL1               |UP_TIL305_ROW2|UP_TIL305_ROW3|UP_TIL305_ROW4|UP_TIL305_ROW5|UP_TIL305_ROW6|UP_TIL305_ROW7);  
  busy_wait_us(100000);
  up_pins(UP_TIL305_COL1|UP_TIL305_ROW1               |UP_TIL305_ROW3|UP_TIL305_ROW4|UP_TIL305_ROW5|UP_TIL305_ROW6|UP_TIL305_ROW7);  
  busy_wait_us(100000);
  up_pins(UP_TIL305_COL1|UP_TIL305_ROW1|UP_TIL305_ROW2|UP_TIL305_ROW3               |UP_TIL305_ROW5|UP_TIL305_ROW6|UP_TIL305_ROW7);  
  busy_wait_us(100000);
  up_pins(UP_TIL305_COL1|UP_TIL305_ROW1|UP_TIL305_ROW2|UP_TIL305_ROW3|UP_TIL305_ROW4               |UP_TIL305_ROW6|UP_TIL305_ROW7);  
  busy_wait_us(100000);
  up_pins(UP_TIL305_COL1|UP_TIL305_ROW1|UP_TIL305_ROW2|UP_TIL305_ROW3|UP_TIL305_ROW4|UP_TIL305_ROW5               |UP_TIL305_ROW7);  
  busy_wait_us(100000);
  up_pins(UP_TIL305_COL1|UP_TIL305_ROW1|UP_TIL305_ROW2|UP_TIL305_ROW3|UP_TIL305_ROW4|UP_TIL305_ROW5|UP_TIL305_ROW6               );  
  busy_wait_us(100000);

  up_pins(UP_TIL305_COL2               |UP_TIL305_ROW2|UP_TIL305_ROW3|UP_TIL305_ROW4|UP_TIL305_ROW5|UP_TIL305_ROW6|UP_TIL305_ROW7);  
  busy_wait_us(100000);
  up_pins(UP_TIL305_COL2|UP_TIL305_ROW1               |UP_TIL305_ROW3|UP_TIL305_ROW4|UP_TIL305_ROW5|UP_TIL305_ROW6|UP_TIL305_ROW7);  
  busy_wait_us(100000);
  up_pins(UP_TIL305_COL2|UP_TIL305_ROW1|UP_TIL305_ROW2|UP_TIL305_ROW3               |UP_TIL305_ROW5|UP_TIL305_ROW6|UP_TIL305_ROW7);  
  busy_wait_us(100000);
  up_pins(UP_TIL305_COL2|UP_TIL305_ROW1|UP_TIL305_ROW2|UP_TIL305_ROW3|UP_TIL305_ROW4               |UP_TIL305_ROW6|UP_TIL305_ROW7);  
  busy_wait_us(100000);
  up_pins(UP_TIL305_COL2|UP_TIL305_ROW1|UP_TIL305_ROW2|UP_TIL305_ROW3|UP_TIL305_ROW4|UP_TIL305_ROW5               |UP_TIL305_ROW7);  
  busy_wait_us(100000);
  up_pins(UP_TIL305_COL2|UP_TIL305_ROW1|UP_TIL305_ROW2|UP_TIL305_ROW3|UP_TIL305_ROW4|UP_TIL305_ROW5|UP_TIL305_ROW6               );  
  busy_wait_us(100000);

  up_pins(UP_TIL305_COL3               |UP_TIL305_ROW2|UP_TIL305_ROW3|UP_TIL305_ROW4|UP_TIL305_ROW5|UP_TIL305_ROW6|UP_TIL305_ROW7);  
  busy_wait_us(100000);
  up_pins(UP_TIL305_COL3|UP_TIL305_ROW1               |UP_TIL305_ROW3|UP_TIL305_ROW4|UP_TIL305_ROW5|UP_TIL305_ROW6|UP_TIL305_ROW7);  
  busy_wait_us(100000);
  up_pins(UP_TIL305_COL3|UP_TIL305_ROW1|UP_TIL305_ROW2|UP_TIL305_ROW3               |UP_TIL305_ROW5|UP_TIL305_ROW6|UP_TIL305_ROW7);  
  busy_wait_us(100000);
  up_pins(UP_TIL305_COL3|UP_TIL305_ROW1|UP_TIL305_ROW2|UP_TIL305_ROW3|UP_TIL305_ROW4               |UP_TIL305_ROW6|UP_TIL305_ROW7);  
  busy_wait_us(100000);
  up_pins(UP_TIL305_COL3|UP_TIL305_ROW1|UP_TIL305_ROW2|UP_TIL305_ROW3|UP_TIL305_ROW4|UP_TIL305_ROW5               |UP_TIL305_ROW7);  
  busy_wait_us(100000);
  up_pins(UP_TIL305_COL3|UP_TIL305_ROW1|UP_TIL305_ROW2|UP_TIL305_ROW3|UP_TIL305_ROW4|UP_TIL305_ROW5|UP_TIL305_ROW6               );  
  busy_wait_us(100000);

  up_pins(UP_TIL305_COL4               |UP_TIL305_ROW2|UP_TIL305_ROW3|UP_TIL305_ROW4|UP_TIL305_ROW5|UP_TIL305_ROW6|UP_TIL305_ROW7);  
  busy_wait_us(100000);
  up_pins(UP_TIL305_COL4|UP_TIL305_ROW1               |UP_TIL305_ROW3|UP_TIL305_ROW4|UP_TIL305_ROW5|UP_TIL305_ROW6|UP_TIL305_ROW7);  
  busy_wait_us(100000);
  up_pins(UP_TIL305_COL4|UP_TIL305_ROW1|UP_TIL305_ROW2|UP_TIL305_ROW3               |UP_TIL305_ROW5|UP_TIL305_ROW6|UP_TIL305_ROW7);  
  busy_wait_us(100000);
  up_pins(UP_TIL305_COL4|UP_TIL305_ROW1|UP_TIL305_ROW2|UP_TIL305_ROW3|UP_TIL305_ROW4               |UP_TIL305_ROW6|UP_TIL305_ROW7);  
  busy_wait_us(100000);
  up_pins(UP_TIL305_COL4|UP_TIL305_ROW1|UP_TIL305_ROW2|UP_TIL305_ROW3|UP_TIL305_ROW4|UP_TIL305_ROW5               |UP_TIL305_ROW7);  
  busy_wait_us(100000);
  up_pins(UP_TIL305_COL4|UP_TIL305_ROW1|UP_TIL305_ROW2|UP_TIL305_ROW3|UP_TIL305_ROW4|UP_TIL305_ROW5|UP_TIL305_ROW6               );  
  busy_wait_us(100000);

  up_pins(UP_TIL305_COL5               |UP_TIL305_ROW2|UP_TIL305_ROW3|UP_TIL305_ROW4|UP_TIL305_ROW5|UP_TIL305_ROW6|UP_TIL305_ROW7);  
  busy_wait_us(100000);
  up_pins(UP_TIL305_COL5|UP_TIL305_ROW1               |UP_TIL305_ROW3|UP_TIL305_ROW4|UP_TIL305_ROW5|UP_TIL305_ROW6|UP_TIL305_ROW7);  
  busy_wait_us(100000);
  up_pins(UP_TIL305_COL5|UP_TIL305_ROW1|UP_TIL305_ROW2|UP_TIL305_ROW3               |UP_TIL305_ROW5|UP_TIL305_ROW6|UP_TIL305_ROW7);  
  busy_wait_us(100000);
  up_pins(UP_TIL305_COL5|UP_TIL305_ROW1|UP_TIL305_ROW2|UP_TIL305_ROW3|UP_TIL305_ROW4               |UP_TIL305_ROW6|UP_TIL305_ROW7);  
  busy_wait_us(100000);
  up_pins(UP_TIL305_COL5|UP_TIL305_ROW1|UP_TIL305_ROW2|UP_TIL305_ROW3|UP_TIL305_ROW4|UP_TIL305_ROW5               |UP_TIL305_ROW7);  
  busy_wait_us(100000);
  up_pins(UP_TIL305_COL5|UP_TIL305_ROW1|UP_TIL305_ROW2|UP_TIL305_ROW3|UP_TIL305_ROW4|UP_TIL305_ROW5|UP_TIL305_ROW6               );  
  busy_wait_us(100000);

}

