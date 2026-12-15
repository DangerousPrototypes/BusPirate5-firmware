/*
Adapted from https://github.com/aappleby/picorvd
License: MIT
Changed by: Ian Lesnet, 2024 Where Labs LLC for Bus Pirate 5
Modified by: Bus Pirate project, 2026
*/

#include "pico/stdlib.h"
#include "pirate.h"
#include "ch32vswio.pio.h"
#include "debug_defines.h"
#include "hardware/pio.h"
#include "hardware/clocks.h"
#include "pirate/bio.h"
#include "picoswio.h"
#include "pio_config.h"

static struct _pio_config pio_config;
static struct {
    uint data_pin;
    uint direction_pin;
} ch32vswio_pins;
static ch32vswio_stats_t ch32vswio_stats;

#define CH32SWIO_FIFO_TIMEOUT_US 100000

// WCH-specific debug interface config registers
static const int WCH_DM_CFGR     = 0x7D;
static const int WCH_DM_SHDWCFGR = 0x7E;
static const int WCH_DM_PART     = 0x7F; // not in doc but appears to be part info

const char* ch32swio_addr_to_regname(uint8_t addr);

//------------------------------------------------------------------------------
static bool ch32vswio_put_word(uint32_t value) {
    absolute_time_t deadline = make_timeout_time_us(CH32SWIO_FIFO_TIMEOUT_US);

    while (pio_sm_is_tx_fifo_full(pio_config.pio, pio_config.sm)) {
        if (time_reached(deadline)) {
            return false;
        }
    }

    pio_sm_put(pio_config.pio, pio_config.sm, value);
    return true;
}

static void ch32vswio_restore_pins(void) {
    gpio_set_function(ch32vswio_pins.data_pin, GPIO_FUNC_SIO);
    gpio_disable_pulls(ch32vswio_pins.data_pin);
    gpio_set_dir(ch32vswio_pins.data_pin, GPIO_IN);
    gpio_put(ch32vswio_pins.direction_pin, BUFDIR_INPUT);
    gpio_set_function(ch32vswio_pins.direction_pin, GPIO_FUNC_SIO);
}

void ch32vswio_cleanup(void) {
    if (!pio_config.program) {
        return;
    }

    pio_sm_set_enabled(pio_config.pio, pio_config.sm, false);
    pio_remove_program_and_unclaim_sm(
        pio_config.program, pio_config.pio, pio_config.sm, (uint)pio_config.offset);
    pio_config.offset = -1;
    pio_config.program = NULL;
    ch32vswio_restore_pins();
}

bool ch32vswio_start(int pin, int dirpin) {
    if ((pin < 0) || (dirpin < 0)) {
        return false;
    }

    if (pio_config.program) {
        ch32vswio_cleanup();
    }

    ch32vswio_pins.data_pin = (uint)pin;
    ch32vswio_pins.direction_pin = (uint)dirpin;
    ch32vswio_stats.reads = 0;
    ch32vswio_stats.writes = 0;

    gpio_set_drive_strength((uint)pin, GPIO_DRIVE_STRENGTH_2MA);
    gpio_set_slew_rate((uint)pin, GPIO_SLEW_RATE_SLOW);
    gpio_put((uint)pin, 0);
    gpio_set_dir((uint)pin, GPIO_OUT);
    gpio_set_function((uint)pin, GPIO_FUNC_SIO);

    gpio_set_drive_strength((uint)dirpin, GPIO_DRIVE_STRENGTH_2MA);
    gpio_set_slew_rate((uint)dirpin, GPIO_SLEW_RATE_SLOW);
    gpio_put((uint)dirpin, BUFDIR_INPUT);
    gpio_set_dir((uint)dirpin, GPIO_OUT);
    gpio_set_function((uint)dirpin, GPIO_FUNC_SIO);

    pio_config.program = &singlewire_program;
    bool success = pio_claim_free_sm_and_add_program_for_gpio_range(
        pio_config.program,
        &pio_config.pio,
        &pio_config.sm,
        &pio_config.offset,
        (uint)dirpin,
        9,
        true);
    if (!success) {
        pio_config.program = NULL;
        ch32vswio_restore_pins();
        return false;
    }

#ifdef BP_PIO_SHOW_ASSIGNMENT
    printf("PIO: pio=%d, sm=%d, offset=%d\r\n", PIO_NUM(pio_config.pio), pio_config.sm, pio_config.offset);
#endif

    pio_sm_set_enabled(pio_config.pio, pio_config.sm, false);
    pio_sm_config c = pio_get_default_sm_config();
    sm_config_set_wrap(
        &c, pio_config.offset + singlewire_wrap_target, pio_config.offset + singlewire_wrap);
    sm_config_set_sideset(&c, 1, false, false);
    sm_config_set_out_pins(&c, (uint)pin, 1);
    sm_config_set_in_pins(&c, (uint)pin);
    sm_config_set_set_pins(&c, (uint)pin, 1);
    sm_config_set_sideset_pins(&c, (uint)dirpin);
    sm_config_set_out_shift(&c, false, false, 32);
    sm_config_set_in_shift(&c, false, true, 32);
    sm_config_set_clkdiv(&c, clock_get_hz(clk_sys) / 10000000.0f);

#if !BP_HW_RP2350_E9_BUG
    gpio_pull_down((uint)pin);
#endif
    pio_sm_set_pindirs_with_mask(
        pio_config.pio,
        pio_config.sm,
        1u << (uint)dirpin,
        (1u << (uint)pin) | (1u << (uint)dirpin));
    pio_sm_set_pins_with_mask(
        pio_config.pio, pio_config.sm, 0, (1u << (uint)pin) | (1u << (uint)dirpin));
    pio_gpio_init(pio_config.pio, (uint)pin);
    pio_gpio_init(pio_config.pio, (uint)dirpin);
    pio_sm_init(pio_config.pio, pio_config.sm, (uint)pio_config.offset, &c);

    gpio_set_function((uint)pin, GPIO_FUNC_SIO);
    gpio_set_function((uint)dirpin, GPIO_FUNC_SIO);
    gpio_put((uint)dirpin, BUFDIR_OUTPUT);
    busy_wait_us(32);
    gpio_put((uint)dirpin, BUFDIR_INPUT);
    pio_gpio_init(pio_config.pio, (uint)pin);
    pio_gpio_init(pio_config.pio, (uint)dirpin);
    pio_sm_set_enabled(pio_config.pio, pio_config.sm, true);

    if (!ch32vswio_put_ex(WCH_DM_SHDWCFGR, 0x5AA50400) ||
        !ch32vswio_put_ex(WCH_DM_CFGR, 0x5AA50400) ||
        !ch32vswio_put_ex(DM_DMCONTROL, 0x00000000) ||
        !ch32vswio_put_ex(DM_DMCONTROL, 0x00000001)) {
        ch32vswio_cleanup();
        return false;
    }

    if (!pio_sm_wait_idle(pio_config.pio, pio_config.sm, CH32SWIO_FIFO_TIMEOUT_US)) {
        ch32vswio_cleanup();
        return false;
    }
    return true;
}

void ch32vswio_reset(int pin, int dirpin) {
    (void)ch32vswio_start(pin, dirpin);
}

bool ch32vswio_get_ex(uint32_t addr, uint32_t* data) {
    if (!pio_config.program || !data) {
        return false;
    }
    if (!ch32vswio_put_word(((~addr) << 1) | 1)) {
        return false;
    }

    absolute_time_t deadline = make_timeout_time_us(CH32SWIO_FIFO_TIMEOUT_US);
    while (pio_sm_is_rx_fifo_empty(pio_config.pio, pio_config.sm)) {
        if (time_reached(deadline)) {
            return false;
        }
    }

    *data = pio_sm_get(pio_config.pio, pio_config.sm);
    ch32vswio_stats.reads++;
    return true;
}

bool ch32vswio_put_ex(uint32_t addr, uint32_t data) {
    if (!pio_config.program) {
        return false;
    }
    bool success = ch32vswio_put_word(((~addr) << 1) | 0) &&
                   ch32vswio_put_word(~data);
    if (success) {
        ch32vswio_stats.writes++;
    }
    return success;
}

void ch32vswio_get_stats(ch32vswio_stats_t* stats) {
    if (stats) {
        *stats = ch32vswio_stats;
    }
}

uint32_t ch32vswio_get(uint32_t addr) {
    uint32_t data = 0;
    (void)ch32vswio_get_ex(addr, &data);
    return data;
}

void ch32vswio_put(uint32_t addr, uint32_t data) {
    (void)ch32vswio_put_ex(addr, data);
}
/*
//------------------------------------------------------------------------------

Reg_CPBR PicoSWIO::get_cpbr() {
  return get(WCH_DM_CPBR);
}

//------------------------------------------------------------------------------

Reg_CFGR PicoSWIO::get_cfgr() {
  return get(WCH_DM_CFGR);
}

//------------------------------------------------------------------------------

Reg_SHDWCFGR PicoSWIO::get_shdwcfgr() {
  return get(WCH_DM_SHDWCFGR);
}

//------------------------------------------------------------------------------

uint32_t PicoSWIO::get_partid() {
  return get(WCH_DM_PART);
}

//------------------------------------------------------------------------------

void PicoSWIO::dump() {
  get_cpbr().dump();
  get_cfgr().dump();
  get_shdwcfgr().dump();
  printf("DM_PARTID = 0x%08x\n", get_partid());
}

//------------------------------------------------------------------------------
*/
const char* ch32swio_addr_to_regname(uint8_t addr) {
  switch(addr) {
    case WCH_DM_CFGR:     return "WCH_DM_CFGR";
    case WCH_DM_SHDWCFGR: return "WCH_DM_SHDWCFGR";
    case WCH_DM_PART:     return "WCH_DM_PART";

    case DM_DATA0:        return "DM_DATA0";
    case DM_DATA1:        return "DM_DATA1";
    case DM_DMCONTROL:    return "DM_DMCONTROL";
    case DM_DMSTATUS:     return "DM_DMSTATUS";
    case DM_HARTINFO:     return "DM_HARTINFO";
    case DM_ABSTRACTCS:   return "DM_ABSTRACTCS";
    case DM_COMMAND:      return "DM_COMMAND";
    case DM_ABSTRACTAUTO: return "DM_ABSTRACTAUTO";
    case DM_PROGBUF0:     return "DM_PROGBUF0";
    case DM_PROGBUF1:     return "DM_PROGBUF1";
    case DM_PROGBUF2:     return "DM_PROGBUF2";
    case DM_PROGBUF3:     return "DM_PROGBUF3";
    case DM_PROGBUF4:     return "DM_PROGBUF4";
    case DM_PROGBUF5:     return "DM_PROGBUF5";
    case DM_PROGBUF6:     return "DM_PROGBUF6";
    case DM_PROGBUF7:     return "DM_PROGBUF7";
    case DM_HALTSUM0:     return "DM_HALTSUM0";
    default:              return "???";
  }
}
/*
//------------------------------------------------------------------------------

void Reg_CPBR::dump() {
  printf("DM_CPBR = 0x%08x\n", raw);
  printf("  TDIV:%d  SOPN:%d  CHECKSTA:%d  CMDEXTENSTA:%d  OUTSTA:%d  IOMODE:%d  VERSION:%d\n",
    TDIV, SOPN, CHECKSTA, CMDEXTENSTA, OUTSTA, IOMODE, VERSION);
}

void Reg_CFGR::dump() {
  printf("DM_CFGR = 0x%08x\n", raw);
  printf("  TDIVCFG:%d  SOPNCFG:%d  CHECKEN:%d  CMDEXTEN:%d  OUTEN:%d  IOMODECFG:%d  KEY:0x%04x\n",
    TDIVCFG, SOPNCFG, CHECKEN, CMDEXTEN, OUTEN, IOMODECFG, KEY);
}

void Reg_SHDWCFGR::dump() {
  printf("DM_SHDWCFGR = 0x%08x\n", raw);
  printf("  TDIVCFG:%d  SOPNCFG:%d  CHECKEN:%d  CMDEXTEN:%d  OUTEN:%d  IOMODECFG:%d  KEY:0x%04x\n",
    TDIVCFG, SOPNCFG, CHECKEN, CMDEXTEN, OUTEN, IOMODECFG, KEY);
}
*/