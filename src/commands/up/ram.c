/*
    ram tests for the universal programmer 'plank' (https:// xx) 
    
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
#include "commands/up/ram.h"
#include "commands/up/up_lut62xx.h"
#include "commands/up/up_lutdram41xx.h"

typedef struct up_ram_device up_ram_device_t;

static void initdram41(void);
static void writedram41(uint32_t col, uint32_t row, bool data);
static bool readdram41(uint32_t col, uint32_t row);
static void testdram41(const up_ram_device_t* dev);
static void testsram62(const up_ram_device_t* dev);

struct up_ram_device {
  const char* name;
  void (*test)(const up_ram_device_t* dev);
  uint32_t rows;    // DRAM: number of rows (=columns)
  uint32_t kbit;    // SRAM: size in kbit (128 byte blocks)
  uint32_t ce2;     // SRAM: CE2 pin, 0 if none
  uint8_t pins;     // socket placement for up_icprint()
  uint8_t vcc;
  uint8_t gnd;
};

static const up_ram_device_t up_ram_devices[] = {
  // name      test        rows   kbit  ce2             pins vcc gnd
  {"4164",     testdram41, 0x100,    0, 0,              16,  8, 16},
  {"41256",    testdram41, 0x200,    0, 0,              16,  8, 16},
  {"6264",     testsram62,     0,   64, UP_62XX_CE2_28, 28, 28, 14},
  {"62256",    testsram62,     0,  256, 0,              28, 28, 14},
  {"621024",   testsram62,     0, 1024, UP_62XX_CE2_32, 32, 32, 16},
};

static const up_ram_device_t* up_ram_find(const char* name)
{
  for (size_t i = 0; i < count_of(up_ram_devices); i++) {
    if (strcasecmp(name, up_ram_devices[i].name) == 0) {
      return &up_ram_devices[i];
    }
  }
  return NULL;
}

static void up_ram_print_types(void)
{
  printf(" available are:");
  for (size_t i = 0; i < count_of(up_ram_devices); i++) {
    printf("%s %s", (i ? "," : ""), up_ram_devices[i].name);
  }
  printf("\r\n");
}

enum uptest_actions_enum {
    UP_RAM_TEST,
};

static const bp_command_action_t uptest_action_defs[] = {
    { UP_RAM_TEST, "test", T_HELP_UP_RAM_TEST },
};

static const char* const usage[] = { "ram test <device>",
                                     "Test a 4164 DRAM:%s ram test 4164",
                                     "Test a 62256 SRAM:%s ram test 62256",
                                     "Devices:%s 4164, 41256, 6264, 62256, 621024" };

const bp_command_def_t up_ram_def = {
    .name         = "ram",
    .description  = T_HELP_UP_RAM,
    .actions      = uptest_action_defs,
    .action_count = count_of(uptest_action_defs),
    .opts         = NULL,
    .usage        = usage,
    .usage_count  = count_of(usage),
};

void up_ram_handler(struct command_result* res)
{
    uint32_t action;
    char type[16];
    const up_ram_device_t* dev;

    if (bp_cmd_help_check(&up_ram_def, res->help_flag)) {
        return;
    }

    if(!ui_help_check_vout_vref())
    {
        return;
    }

    if(!bp_cmd_get_action(&up_ram_def, &action)){
        bp_cmd_help_show(&up_ram_def);
        return;
    }

    switch(action)
    {
      case UP_RAM_TEST:
        if (!bp_cmd_get_positional_string(&up_ram_def, 2, type, sizeof(type)))
        {
          printf("you need to specify the RAM type\r\n");
          up_ram_print_types();
          system_config.error = 1;
          return;
        }

        dev = up_ram_find(type);
        if(!dev)
        {
          printf("RAM type unknown\r\n");
          up_ram_print_types();
          system_config.error = 1;
          return;
        }

        dev->test(dev);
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


/// --------------------------------------------------------------------- dramtest helpers
static void initdram41(void)
{
  busy_wait_us(1000);
  
  up_pins(UP_DRAM41_W|UP_DRAM41_RAS|UP_DRAM41_CAS                       );
  up_pins(UP_DRAM41_W              |UP_DRAM41_CAS                       );
  up_pins(UP_DRAM41_W|UP_DRAM41_RAS|UP_DRAM41_CAS                       );
  up_pins(UP_DRAM41_W              |UP_DRAM41_CAS                       );
  up_pins(UP_DRAM41_W|UP_DRAM41_RAS|UP_DRAM41_CAS                       );
  up_pins(UP_DRAM41_W              |UP_DRAM41_CAS                       );
  up_pins(UP_DRAM41_W|UP_DRAM41_RAS|UP_DRAM41_CAS                       );
  up_pins(UP_DRAM41_W              |UP_DRAM41_CAS                       );
  up_pins(UP_DRAM41_W|UP_DRAM41_RAS|UP_DRAM41_CAS                       );
  up_pins(UP_DRAM41_W              |UP_DRAM41_CAS                       );
  up_pins(UP_DRAM41_W|UP_DRAM41_RAS|UP_DRAM41_CAS                       );
}

static void writedram41(uint32_t col, uint32_t row, bool data)
{
  uint32_t dat;

  if(data) dat=UP_DRAM41_DI;
  else dat=0;
  
//  up_pins(UP_DRAM41_W|UP_DRAM41_RAS|UP_DRAM41_CAS                       );    // w=1, ras=1, cas=1 
  up_pins(UP_DRAM41_W|UP_DRAM41_RAS|UP_DRAM41_CAS|lut_dram41xx[row]    );    // w=1, ras=1, cas=1, row addres 
  up_pins(UP_DRAM41_W              |UP_DRAM41_CAS|lut_dram41xx[row]    );    // w=0, ras=0, cas=1, ras=hi address , data on the bus
  up_pins(UP_DRAM41_W              |UP_DRAM41_CAS|lut_dram41xx[col]    );    // w=0, ras=0, cas=1, ras=hi address , data on the bus
  up_pins(UP_DRAM41_W                            |lut_dram41xx[col]|dat);    // w=1, ras=0, cas=0, cas=low address, data on the bus
  up_pins(                                                          dat);    // w=1, ras=1, cas=1, data on the bus
  up_pins(UP_DRAM41_W|UP_DRAM41_RAS|UP_DRAM41_CAS                      );    // w=1, ras=1, cas=0
}

static bool readdram41(uint32_t col, uint32_t row)
{
  uint32_t dat;
  
      up_pins(UP_DRAM41_W|UP_DRAM41_RAS|UP_DRAM41_CAS|lut_dram41xx[row]     );    // w=1, ras=1, cas=1, row addres 
      up_pins(UP_DRAM41_W              |UP_DRAM41_CAS|lut_dram41xx[row]     );    // w=0, ras=0, cas=1, ras=hi address , data on the bus
      up_pins(UP_DRAM41_W              |UP_DRAM41_CAS|lut_dram41xx[col]     );    // w=0, ras=0, cas=1, ras=hi address , data on the bus
      up_pins(UP_DRAM41_W                            |lut_dram41xx[col]     );    // w=1, ras=0, cas=0, cas=low address, data on the bus
  dat=up_pins(UP_DRAM41_W                                                   );    // w=1, ras=1, cas=1, data on the bus
      up_pins(UP_DRAM41_W|UP_DRAM41_RAS|UP_DRAM41_CAS                       );    // w=1, ras=1, cas=0

  return (dat&UP_DRAM41_DO);
}

static void testdram41(const up_ram_device_t* dev)
{
  unsigned int row,col, rowend, colend;
  bool d;
  char c;
  bool ok;
  uint32_t starttime;
  
  rowend=dev->rows;
  colend=dev->rows;
  
  up_icprint(dev->pins, dev->vcc, dev->gnd, 33);
  
  printf("Is this correct? y to continue\r\n");
  while(!rx_fifo_try_get(&c));
  if(c!='y')
  {
    printf("Aborted!!\r\n");
    system_config.error = 1;
    return;
  }
  
  starttime=time_us_32();

  up_setpullups(UP_DRAM41_PU);
  up_setdirection(UP_DRAM41_DIR);
  up_setvpp(0);
  up_setvcc(1);
  initdram41();
  
  // All 0s
  ok=true;
  for(row=0; row<rowend; row++)
  {
    printf("\rAll 0s .. row 0x%03X %c ", row, rotate[(row)&0x07]);
    for(col=0; col<colend; col++)
    {
      writedram41(row, col, 0);
      if(readdram41(row, col)!=0)
      {
        ok=false;
        break;
      }
    }
  }
 
  if(ok) printf("OK\r\n");
  else printf("NOK\r\n");

  // All 1s
  ok=true;
  for(row=0; row<rowend; row++)
  {
    printf("\rAll 1s .. row 0x%03X %c ", row, rotate[(row)&0x07]);
    for(col=0; col<colend; col++)
    {
      writedram41(row, col, 1);
      if(readdram41(row, col)!=1)
      {
        ok=false;
        break;
      }
    }
  }
 
  if(ok) printf("OK\r\n");
  else printf("NOK\r\n");

  // All 0101s
  ok=true;
  d=0;
  for(row=0; row<rowend; row++)
  {
    printf("\rAll 0101s .. row 0x%03X %c ", row, rotate[(row)&0x07]);
    for(col=0; col<colend; col++)
    {
      writedram41(row, col, d);
      if(readdram41(row, col)!=d)
      {
        ok=false;
        break;
      }
      d^=1;
    }
  }
 
  if(ok) printf("OK\r\n");
  else printf("NOK\r\n");

  // All 1010s
  d=1;
  ok=true;
  for(row=0; row<rowend; row++)
  {
    printf("\rAll 1010s .. row 0x%03X %c ", row, rotate[(row)&0x07]);
    for(col=0; col<colend; col++)
    {
      writedram41(row, col, d);
      if(readdram41(row, col)!=d)
      {
        ok=false;
        break;
      }
      d^=1;
    }
  }
 
  if(ok) printf("OK\r\n");
  else printf("NOK\r\n");

  printf("Took %d ms to execute\r\n", ((time_us_32()-starttime)/1000));
  
  up_setvpp(0);
  up_setvcc(0);
}

static void testsram62(const up_ram_device_t* dev)
{
  int i, j, kbit, pass, test;
  uint8_t testchar;
  uint32_t sramaddress, dutin, dutout, starttime, ce2, we;
  bool ok=true;
  char c;
  
  uint8_t sramtest[] = { 0x00, 0xFF, 0xAA, 0x55 };
  
  kbit=dev->kbit;
  ce2=dev->ce2;
  up_icprint(dev->pins, dev->vcc, dev->gnd, 33);

  printf("Is this correct? y to continue\r\n");
  while(!rx_fifo_try_get(&c));
  if(c!='y')
  {
    printf("Aborted!!\r\n");
    system_config.error = 1;
    return;
  }

  starttime=time_us_32();

  up_setpullups(UP_62XX_PU);
  up_setdirection(UP_62XX_DIR);
  up_setvpp(0);
  up_setvcc(1);

  for(test=0; test<sizeof(sramtest); test++)
  {
    testchar=sramtest[test];
    for(j=0; j<kbit; j++)
    {
      printf("\r test #%d (0x%02X) SRAM 0x%05X %c ", test, sramtest[test], j*128, rotate[j&0x07]);

      for(i=0; i<128; i++)
      {
        sramaddress=j*128+i;

        dutin=lut_62xx_lo[(sramaddress&0x0FF)];
        dutin|=lut_62xx_mi[((sramaddress>>8)&0x0FF)];
        dutin|=lut_62xx_hi[((sramaddress>>16)&0x0FF)];    
        
        dutin|=lut_62xx_dat[testchar];
        
        up_pins(dutin|UP_62XX_CE1|UP_62XX_OE|UP_62XX_WE);      // deselect ic
        up_setdirection(0);                                    // datapins to output
        up_pins(dutin|UP_62XX_OE|ce2);                         // write
        up_pins(dutin|UP_62XX_CE1|UP_62XX_OE|UP_62XX_WE);      // deselect
        up_setdirection(UP_62XX_DIR);                          // datapins to input
        dutout=up_pins(dutin|UP_62XX_WE|ce2);                  // read back
        
        if(dutout!=(dutin|UP_62XX_WE|ce2))
        {
          ok=false; 
          break;
        }
      }
      testchar^=0xFF; //invert the byte
    }
    if(ok) printf("OK\r\n");
    else printf("NOK\r\n");
    
    ok=true;
  }
  
  printf("Took %d ms to execute\r\n", ((time_us_32()-starttime)/1000));
  
  up_setvpp(0);
  up_setvcc(0);
}


