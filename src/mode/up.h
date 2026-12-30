
// ditch these? 
void up_write(struct _bytecode* result, struct _bytecode* next);
void up_read(struct _bytecode* result, struct _bytecode* next);
void up_start(struct _bytecode* result, struct _bytecode* next);
void up_stop(struct _bytecode* result, struct _bytecode* next);

// passes the number in (1) = 1 for mode based macros
void up_macro(uint32_t macro);

// setup functions
uint32_t up_setup(void);
uint32_t up_setup_exc(void);
void up_cleanup(void);

// displayed in the 'i' command
void up_settings(void);
void up_help(void);

extern const struct _mode_command_struct up_commands[];
extern const uint32_t up_commands_count;

// hw settings
#define UP_SPISPEED 10500000 // 10416Khz; 10000->8928Khz
#define UP_NBITS  8
#define UP_CPOL   1
#define UP_CPHA   1

//CH32PLANK
#define CH32PLANK_SPISPEED  1000
#define CH32PLANK_WAKEUP    1000  // in us
#define UP_POWERPLANK_REG_HWVER     0xFC
#define UP_POWERPLANK_REG_FWVER     0xFD
#define UP_POWERPLANK_REG_PLANKID   0xFE


// POWERPLANK regs
#define UP_POWERPLANK_REG_PWM0      0x00
#define UP_POWERPLANK_REG_PWM1      0x01
#define UP_POWERPLANK_REG_ADC       0x02
//#define UP_POWERPLANK_REG_ADC1      0x03    // split ADC in 2 regs?
#define UP_POWERPLANK_REG_CTRL      0x03
#define UP_POWERPLANK_ID            0x1337

#define UP_POWERPLANK_BIT_VCC   0x01
#define UP_POWERPLANK_BIT_VPP   0x02


// defines for spi functions
// spi defines
// MSB
#define UP_SPIMODE0_CS0_MSB 0   // /cs, cpol=0, cpha=0
#define UP_SPIMODE1_CS0_MSB 1   // /cs, cpol=0, cpha=1
#define UP_SPIMODE2_CS0_MSB 2   // /cs, cpol=1, cpha=0
#define UP_SPIMODE3_CS0_MSB 3   // /cs, cpol=1, cpha=1

#define UP_SPIMODE0_CS1_MSB 4   // cs, cpol=0, cpha=0
#define UP_SPIMODE1_CS1_MSB 5   // cs, cpol=0, cpha=1
#define UP_SPIMODE2_CS1_MSB 6   // cs, cpol=1, cpha=0
#define UP_SPIMODE3_CS1_MSB 7   // cs, cpol=1, cpha=1

// LSB
#define UP_SPIMODE0_CS0_LSB 8   // /cs, cpol=0, cpha=0
#define UP_SPIMODE1_CS0_LSB 9   // /cs, cpol=0, cpha=1
#define UP_SPIMODE2_CS0_LSB 10  // /cs, cpol=1, cpha=0
#define UP_SPIMODE3_CS0_LSB 11  // /cs, cpol=1, cpha=1

#define UP_SPIMODE0_CS1_LSB 12  // cs, cpol=0, cpha=0
#define UP_SPIMODE1_CS1_LSB 13  // cs, cpol=0, cpha=1
#define UP_SPIMODE2_CS1_LSB 14  // cs, cpol=1, cpha=0
#define UP_SPIMODE3_CS1_LSB 15  // cs, cpol=1, cpha=1

#define UP_SPI_BITORDER 0x08    // 0=msb first, 0=lsb first
#define UP_SPI_CSMASK   0x04    // hi=cs
#define UP_SPI_CPOLMASK 0x02
#define UP_SPI_CPHAMASK 0x01

#define UP_CS_ACTIVE         1
#define UP_CS_INACTIVE       0

// exposed functions
void up_init(void);
void up_setpullups(uint32_t pullups);
void up_setdirection(uint32_t iodir);
uint32_t up_pins(uint32_t pinout);
//void claimextrapins(void);
//void unclaimextrapins(void);

#define UP_VCC_OFF  0
#define UP_VCC_NORMAL  1
#define UP_VCC_HIGH  2
#define UP_VPP_OFF  0
#define UP_VPP_NORMAL  1
#define UP_VPP_HIGH  2
void up_setvpp(uint8_t voltage);
void up_setvdd(uint8_t voltage);
#define up_setvcc(x) up_setvdd(x);

void up_setextrapinic1(bool pin);
void up_setextrapinic2(bool pin);

uint32_t up_starthw(void);
uint32_t up_stophw(void);
uint8_t up_set_checkHV(uint32_t vcc_in, uint32_t vpp_in);

// ch32plankhelpers
uint8_t ch32plank_readreg_byte(uint8_t reg);
uint16_t ch32plank_readreg_word(uint8_t reg);
uint32_t ch32plank_readreg_long(uint8_t reg);
void ch32plank_writereg_byte(uint8_t reg, uint8_t val);
void ch32plank_writereg_word(uint8_t reg, uint16_t val);
void ch32plank_writereg_long(uint8_t reg, uint32_t val);

// spi bitbang
uint32_t up_sendspi (uint32_t otherpins, uint32_t mosi, uint32_t miso, uint32_t clk, uint32_t cs, int numbits, int mode, uint32_t datain);
uint32_t up_setcs(uint32_t otherpins, uint32_t cs, int mode, int active);

// usefull info for the user
void up_icprint(int pins, int vcc, int gnd, int vpp);
void up_printbin(uint32_t d);


extern uint8_t *up_buffer;
extern bool up_verbose;
extern bool up_debug;      // print the bits on the ZIF socket
extern const char rotate[];


