# Universal Programmer (UP) Mode

The **UP** mode drives the Universal Programmer adapter ("plank"): a 32-pin ZIF
socket with Vcc/Vpp switching, used to read, program and test parallel memory,
logic and display chips. 32 socket pins (`IO01`–`IO32`) are driven by two
MCP23S17 SPI I/O expanders. The Bus Pirate talks to them over SPI and
senses/switches the Vcc and Vpp rails on BIO0–BIO3.

- [Entering and leaving the mode](#entering-and-leaving-the-mode)
- [Pin usage](#pin-usage)
- [Before you start](#before-you-start)
- [Chip placement](#chip-placement)
- [Mode commands](#mode-commands)
  - [test](#test--adapter-self-test)
  - [buffer](#buffer--128k-programmer-buffer)
  - [eprom](#eprom--27xx23xx-eproms)
  - [ram](#ram--dram-and-sram-test)
  - [logicic](#logicic--logic-ic-test)
  - [display](#display--led-display-test)
  - [spirom](#spirom--8-pin-spi-rom-id)
  - [pic](#pic--8-pin-pic-id)
- [Limitations](#limitations)

---

## Entering and leaving the mode

```
HiZ> m up
```

UP has no setup options (`m up -h` lists none). When the mode starts it:

1. Starts hardware SPI at 10.5 MHz, mode 3 (CPOL=1, CPHA=1), 8 bits.
2. Claims and labels the Bus Pirate pins (see [Pin usage](#pin-usage)).
3. **Turns on the on-board power supply at 5.0 V with a 300 mA current limit**
   and prints `Warning PSU is on!!`. If the PSU reports an error (fuse
   tripped, short, backflow), mode entry fails and the Bus Pirate goes back to HiZ.
4. Allocates the 128 KB programmer buffer. If it can't be allocated, mode
   entry fails the same way.
5. Resets both I/O expanders: all socket pins become inputs, pull-ups are off,
   and Vcc and Vpp are off.

When you leave the mode (switch to another mode), the I/O expanders are reset,
SPI is shut down, the pins are released, the PSU is turned off and **the buffer
is freed. Its contents are lost.** Save anything you need with
[`buffer write`](#buffer--128k-programmer-buffer) before changing mode.

The `i` (info) command shows no mode-specific settings for UP.

## Pin usage

| Bus Pirate pin | Label | Direction | Function |
|---|---|---|---|
| BIO0 | `Vcc`  | input  | Vcc rail voltage sense |
| BIO1 | `Vpp`  | input  | Vpp rail voltage sense |
| BIO2 | `VccH` | output | Switch Vcc rail to the high (VccH) level |
| BIO3 | `VppH` | output | Switch Vpp rail to the high (VppH) level |
| BIO4 | `MISO` | input  | SPI data from the I/O expanders |
| BIO5 | `CS`   | output | SPI chip select for the I/O expanders |
| BIO6 | `CLK`  | output | SPI clock |
| BIO7 | `MOSI` | output | SPI data to the I/O expanders |

The Vcc and Vpp rails each have three states, set by the commands:
**off**, **Vcc** (normal supply, about 5 V) and **high** (VccH/VppH,
for programming and ID modes). Adjust the high levels on the adapter with
[`test volts`](#test--adapter-self-test).

## Before you start

- **Vout must be powered.** Every UP command checks for voltage on the
  Vout/Vref pin and quietly does nothing if there isn't any. Normally the
  mode's own PSU provides it. If you turned the PSU off with `w`, turn it back
  on with `W 5`.
- **Every command that powers a chip asks for confirmation.** It shows where to
  place the chip (see below) and waits for a key: press `y` to continue, any
  other key aborts with `Aborted!!`.
- Short flags are case-insensitive (`-T` is the same as `-t`). Long flags such as
  `--type` work too. Every command accepts `-h` / `--help`.
- Type names for `eprom`, `ram` and `display` are case-insensitive
  (`27c256`, `27C256`). `logicic` names must match exactly.

## Chip placement

Before powering a chip, UP commands print where to put it in the 32-pin ZIF
socket and which socket pins become Vcc, GND and Vpp. Chips with fewer than
32 pins are placed **at the bottom of the socket** (towards IO16/IO17), and
pin 1 goes on the left. Pins marked `[=]` are ordinary I/O. Example for a
27C256 (28 pin) EPROM being programmed:

```

 IO01      -         -      IO32
 IO02      -  --_--  -      IO31
 IO03  Vpp --|     |-- Vcc  IO30
 IO04  [=] --|     |-- [=]  IO29
 IO05  [=] --|     |-- [=]  IO28
 IO06  [=] --|     |-- [=]  IO27
 IO07  [=] --|     |-- [=]  IO26
 IO08  [=] --|     |-- [=]  IO25
 IO09  [=] --|     |-- [=]  IO24
 IO10  [=] --|     |-- [=]  IO23
 IO11  [=] --|     |-- [=]  IO22
 IO12  [=] --|     |-- [=]  IO21
 IO13  [=] --|     |-- [=]  IO20
 IO14  [=] --|     |-- [=]  IO19
 IO15  [=] --|     |-- [=]  IO18
 IO16  GND --|     |-- [=]  IO17
              -----
```

With `eprom -q` (quiet) only a one-line summary is printed:

```
Connect Vcc to IO30, Vpp to IO03 and GND to IO16, Jumper all other IOs
```

> The quiet setting is a global flag that `eprom` sets on every run. A later
> `ram`, `logicic`, `display`, `pic` or `spirom` command uses whatever the
> last `eprom` command set.

---

## Mode commands

`help mode` lists the mode commands:

```
UP mode commands:
test    universal programmer adapter self-test
logicic test 74xx/40xx logic ICs
pic     Microchip PIC functions
ram     test DRAM and SRAM chips
display test LED displays
spirom  8 pin SPI ROM functions
eprom   read, write and verify 27xx/23xx (E)PROMs
buffer  manage the 128K universal programmer buffer
```

All commands follow the same pattern: `command <action> [device] [flags]`.

---

### `test` — adapter self-test

Checks the adapter itself. **Remove any chip from the socket first.**

```
usage:
  test [hw|volts]

universal programmer adapter self-test

actions:
  hw              test adapter IO, pull-ups and Vcc/Vpp switching (no chip inserted)
  volts           interactively switch and check Vcc/Vpp voltages

options:
  -h, --help      Get additional help

examples:
  Adapter hardware test: test hw
  Adapter voltage test: test volts
```

| Action | Purpose |
|---|---|
| `hw` | Asks `Is no chip attached?` (answer `y`), then: 1. **output test**: drives socket pins `IO01`…`IO32` high one at a time, press a key to step to the next pin (check each with a meter or LED); 2. **input test**: turns on pull-ups and reports any pin that reads low (`IOxx low`); touch each IO pin to GND, press a key when done; 3. steps the Vcc and Vpp rails through off / Vcc / high and shows the measured voltages. |
| `volts` | Asks `IC disconnected?` (answer `y`), switches both rails to their **high** level and keeps printing the measured `Vcc=` / `Vpp=` voltages so you can adjust the adapter's VccH and VppH settings. Press any key to finish; both rails are switched off. |

| Short | Long | Argument | Purpose |
|---|---|---|---|
| `-h` | `--help` | — | Show command help |

---

### `buffer` — 128K programmer buffer

The UP mode keeps a 128 KB (131072 byte) RAM buffer. `eprom read` fills it from
a chip, `eprom write` and `eprom verify` use it as the source, and the
`buffer` command moves data between it and files on the Bus Pirate storage.

```
usage:
  buffer [read|write|crc|clear|show|hexread|testfill]
        [-f <file>] [-o <offset>] [-s <file offset>] [-l <length>] [-b <byte>]

manage the 128K universal programmer buffer

actions:
  read            read a file into the buffer
  write           write the buffer to a new file
  crc             calculate the CRC of the buffer
  clear           fill the buffer with a byte value
  show            show the buffer contents
  hexread         read an Intel HEX file into the buffer
  testfill        fill the buffer with a test pattern

options:
  -f, --file <file> file name
  -o, --offset <addr> buffer start offset (default 0)
  -s, --skip <addr> file start offset for read (default 0)
  -l, --length <count> number of bytes (default 131072)
  -b, --byte <value> fill byte for clear (default 0x00)
  -h, --help      Get additional help

examples:
  Read file into buffer: buffer read -f rom.bin
  Read 1K from file offset 0x400 to buffer offset 0x100: buffer read -f rom.bin -s 0x400 -o 0x100 -l 1024
  Read Intel HEX file into buffer: buffer hexread -f rom.hex
  Write buffer to new file: buffer write -f dump.bin -l 8192
  Show first 256 bytes: buffer show -l 256
  Fill buffer with 0xFF: buffer clear -b 0xff
  Buffer CRC: buffer crc -l 32768
```

| Action | Purpose |
|---|---|
| `read` | Read a binary file into the buffer. Requires `-f`. Reads `-l` bytes (or until end of file) starting `-s` bytes into the file, into the buffer at `-o`. |
| `write` | Write `-l` bytes from buffer offset `-o` to a **new** file. Requires `-f`; fails if the file already exists. |
| `hexread` | Read an Intel HEX file into the buffer (requires `-f`). Data records (00), EOF (01) and extended segment/linear address records (02/04) are supported; start address records (03/05) are ignored. Checksums are verified. |
| `show` | Hex and ASCII dump of `-l` bytes starting at `-o`. |
| `crc` | Print CRC16, CRC32, CRC32 (alt), CRC32C and ZIP CRC of `-l` bytes from `-o`. |
| `clear` | Fill `-l` bytes from `-o` with the `-b` byte (default `0x00`). |
| `testfill` | Fill `-l` bytes from `-o` with an address-based test pattern (useful for checking `write` and `verify`). |

| Short | Long | Argument | Purpose |
|---|---|---|---|
| `-f` | `--file` | `<file>` | File name (8.3). Required for `read`, `write` and `hexread`. |
| `-o` | `--offset` | `<addr>` | Buffer start offset. Default `0`. |
| `-s` | `--skip` | `<addr>` | Offset in the file to start reading from (`read` only). Default `0`. |
| `-l` | `--length` | `<count>` | Number of bytes. Default `131072` (the whole buffer). |
| `-b` | `--byte` | `<value>` | Fill value for `clear`. Default `0x00`. |
| `-h` | `--help` | — | Show command help |

Numbers can be decimal, hex (`0x400`) or binary (`0b101`). `-o`, `-l` and
`-o` + `-l` must each be 131072 or less.

```
UP> buffer read -f c64basic.bin
UP> buffer show -o 0x1FF0 -l 32
UP> buffer write -f dump.bin -l 8192
```

---

### `eprom` — 27xx/23xx (E)PROMs

Read, blank-check, verify, ID and program UV EPROMs and read 23xx mask ROMs.
`read` copies the chip into the [buffer](#buffer--128k-programmer-buffer);
`write` and `verify` use the buffer as the source.

```
usage:
  eprom [read|readid|write|blank|verify]
        -t <device> [-p <page>] [-w <us>] [-q] [-d]

read, write and verify 27xx/23xx (E)PROMs

actions:
  read            read EPROM into the buffer
  readid          read the EPROM manufacturer and device ID
  write           program EPROM from the buffer
  blank           check if the EPROM is blank
  verify          verify EPROM against the buffer

options:
  -t, --type <device> EPROM type, eg: 27c256, 2364h
  -p, --page <page> 128K page (read/write/verify) or pin count (readid)
  -w, --pulse <us> program pulse width in us (default 100)
  -q, --quiet     quiet, don't show the chip placement diagram
  -d, --debug     debug, show the ZIF socket pin states
  -h, --help      Get additional help

examples:
  Read 27C256 into buffer: eprom read -t 27c256
  Read 2nd 128K page of 27C080: eprom read -t 27c080 -p 1
  Blank check: eprom blank -t 27c256
  Program from buffer, 50us pulse: eprom write -t 27c256 -w 50
  Verify against buffer: eprom verify -t 27c256
  Read ID of 28 pin EPROM: eprom readid -p 28
  Devices: 2764, 27128, 27256, 27512, 27010, 27020, 27040, 27080
           27c64, 27c128, 27c256, 27c512, 27c010, 27c020, 27c040, 27c080
           2332ll, 2332lh, 2332hl, 2332hh, 2364l, 2364h (l=/CSx, h=CSx)
```

| Action | Purpose |
|---|---|
| `read` | Read the chip into the buffer (at the same address as in the chip). |
| `blank` | Check that every byte reads `0xFF`. Always checks the **whole** chip, `-p` is ignored. |
| `verify` | Compare the chip with the buffer. |
| `write` | Program the chip from the buffer. Shows the measured Vdd/Vpp and the pulse width and asks for confirmation. Each byte is retried up to the retry limit; a byte that never verifies stops with `Verify error. device is broken`. |
| `readid` | Read the manufacturer and device ID (silicon signature, 12.5 V on A9) and look it up in the device database. Needs the pin count with `-p 24`, `-p 28` or `-p 32`. `-t` is optional; giving a 23xx type is refused. |

| Short | Long | Argument | Purpose |
|---|---|---|---|
| `-t` | `--type` | `<device>` | Chip type, see table below. Required except for `readid`. |
| `-p` | `--page` | `<page>` | `read`/`write`/`verify`: 128 KB page for chips larger than 1 Mbit (0 = first page). `readid`: pin count (24, 28 or 32). Default `0`. |
| `-w` | `--pulse` | `<us>` | Program pulse width in µs (`write` only). Default `100`. |
| `-q` | `--quiet` | — | Print a one-line placement summary instead of the socket diagram. |
| `-d` | `--debug` | — | Print every pin state written to and read from the socket. **Very slow**, use it only for debugging. |
| `-h` | `--help` | — | Show command help |

**Supported types**

| `-t` type (aliases) | Size | Pins | `write` | Notes |
|---|---|---|---|---|
| `2764`, `27C64` | 64 Kbit / 8 KB | 28 | yes (/PGM + 3× overprogram) | tested: ST M2764AF1 |
| `27128`, `27C128` | 128 Kbit / 16 KB | 28 | yes (/PGM) | tested: National NMC27C128BQ |
| `27256`, `27C256` | 256 Kbit / 32 KB | 28 | yes (pulse on /CE) | tested: National NMC27C256Q |
| `27512`, `27C512` | 512 Kbit / 64 KB | 28 | yes (Vpp on /OE) | tested: AMD AM27512 |
| `27010`, `27C010` | 1 Mbit / 128 KB | 32 | yes (/PGM) | tested: TI TMS27C010A |
| `27020`, `27C020` | 2 Mbit / 256 KB | 32 | yes (/PGM) | tested: AMD AM27C020; 2 pages |
| `27040`, `27C040` | 4 Mbit / 512 KB | 32 | no | untested; 4 pages |
| `27080`, `27C080` | 8 Mbit / 1 MB | 32 | no | untested; 8 pages |
| `2332LL`, `2332LH`, `2332HL`, `2332HH` | 32 Kbit / 4 KB | 24 | no | mask ROM, see CS polarity below |
| `2364L`, `2364H` | 64 Kbit / 8 KB | 24 | no | mask ROM, see CS polarity below |

- **Pages:** the buffer holds 128 KB (1 Mbit). For larger chips, `read`,
  `verify` and `write` handle one 128 KB page at a time; choose it with `-p`
  (and a warning is printed). `-p` is ignored for chips of 1 Mbit or smaller.
- **23xx chip select:** these mask ROMs have chip selects whose polarity was
  set at the factory (`L` = active low /CS, `H` = active high CS). The
  levels used for each type:

  | Type | CS1 (IO24) | CS2 (IO25) |
  |---|---|---|
  | `2332LL` | active low | active low |
  | `2332LH` | active high | active low |
  | `2332HL` | active low | active high |
  | `2332HH` | active high | active high |
  | `2364L` | active low | — |
  | `2364H` | active high | — |
- **Programming voltage:** `write` and `readid` switch Vpp (and for `write`, Vcc)
  to the high level. Set the right levels for your chip (for example 12.5 V or
  21 V Vpp) with [`test volts`](#test--adapter-self-test) first. `write` prints
  the measured voltages before it starts.

```
UP> eprom readid -p 28
UP> eprom blank -t 27c256
UP> buffer read -f rom.bin -l 32768
UP> eprom write -t 27c256 -w 100
UP> eprom verify -t 27c256
UP> eprom read -t 27c020 -p 1        # second 128 KB of a 27C020
UP> eprom read -t 2364h -q
```

---

### `ram` — DRAM and SRAM test

Writes and reads back test patterns and reports `OK` / `NOK` per pattern, plus
the time taken.

```
usage:
  ram test <device>

test DRAM and SRAM chips

actions:
  test            test a RAM chip: 4164, 41256, 6264, 62256, 621024

options:
  -h, --help      Get additional help

examples:
  Test a 4164 DRAM: ram test 4164
  Test a 62256 SRAM: ram test 62256
  Devices: 4164, 41256, 6264, 62256, 621024
```

| Action | Purpose |
|---|---|
| `test <device>` | Test the RAM chip `<device>`. With no device, or an unknown one, the supported list is printed. |

| Short | Long | Argument | Purpose |
|---|---|---|---|
| `-h` | `--help` | — | Show command help |

| Device | Type | Organisation | Pins | Test patterns |
|---|---|---|---|---|
| `4164` | DRAM | 64K × 1 | 16 | all 0s, all 1s, 0101…, 1010… |
| `41256` | DRAM | 256K × 1 | 16 | all 0s, all 1s, 0101…, 1010… |
| `6264` | SRAM | 8K × 8 | 28 | 0x00, 0xFF, 0xAA, 0x55 (inverted every 128 bytes) |
| `62256` | SRAM | 32K × 8 | 28 | 0x00, 0xFF, 0xAA, 0x55 (inverted every 128 bytes) |
| `621024` | SRAM | 128K × 8 | 32 | 0x00, 0xFF, 0xAA, 0x55 (inverted every 128 bytes) |

---

### `logicic` — logic IC test

Functional test of 74xx/40xx (and some other) logic ICs using test vectors.
Vcc/GND placement is taken from the IC's test vector, and each vector is
reported as `Pass n OK` or `Pass n Not OK`.

```
usage:
  logicic test <device>

test 74xx/40xx logic ICs

actions:
  test            test a logic IC, eg: logicic test 7400

options:
  -h, --help      Get additional help

examples:
  Test a 7400 logic IC: logicic test 7400
  Test a 4011 logic IC: logicic test 4011
```

| Action | Purpose |
|---|---|
| `test <device>` | Test the logic IC `<device>`. If the name isn't found, all supported types are listed, grouped by pin count. |

| Short | Long | Argument | Purpose |
|---|---|---|---|
| `-h` | `--help` | — | Show command help |

Supported devices (from `up_logicic.h`):

| Pins | Count | Examples |
|---|---|---|
| 14 | 110 | `4000`, `4001`, `4011`, `7400` … |
| 16 | 132 | `4008`, `4015`, … |
| 20 | 31 | `74240`, `74244`, … |
| 24 | 11 | `4067`, `4514`, … |
| 28 | 1 | `906114` |
| 40 | 2 | `6821`, `82C55A-5(OKI)` |

Device names are matched exactly, including case.

---

### `display` — LED display test

Drives a display with a test pattern so you can check it by eye.

```
usage:
  display test <device>

test LED displays

actions:
  test            test a display: dl1414, til305

options:
  -h, --help      Get additional help

examples:
  Test a DL1414 display: display test dl1414
  Test a TIL305 display: display test til305
```

| Action | Purpose |
|---|---|
| `test <device>` | Test the display `<device>`. With no device, or an unknown one, the supported list is printed. |

| Short | Long | Argument | Purpose |
|---|---|---|---|
| `-h` | `--help` | — | Show command help |

| Device | Description | Pins | Test |
|---|---|---|---|
| `dl1414` | 4-character 16-segment intelligent alphanumeric display | 12 | Shows every printable character on all four digits; progress is echoed as `display: XXXX` |
| `til305` | 5 × 7 dot-matrix LED display | 14 | Lights the LEDs one at a time |

---

### `spirom` — 8-pin SPI ROM ID

Reads the ID of an 8-pin 25-series SPI flash or EEPROM in the socket.

```
usage:
  spirom readid

8 pin SPI ROM functions

actions:
  readid          read the JEDEC ID of an 8 pin SPI ROM

options:
  -h, --help      Get additional help

examples:
  Read 8 pin SPI ROM JEDEC ID: spirom readid
```

| Action | Purpose |
|---|---|
| `readid` | Read and print the manufacturer/device ID (`0x90`) and the JEDEC ID (`0x9F`): ` id-0x90=xxxxxxxx id-0x9F=xxxxxxxx`. |

| Short | Long | Argument | Purpose |
|---|---|---|---|
| `-h` | `--help` | — | Show command help |

For full SPI flash support (read/write/erase, SFDP) use the `flash` command in
SPI mode.

---

### `pic` — 8-pin PIC ID

Reads the user IDs and device ID of an 8-pin mid-range (14-bit core)
Microchip PIC through high-voltage ICSP (Vpp on MCLR, pin 4).

```
usage:
  pic readid

Microchip PIC functions

actions:
  readid          read the device ID of an 8 pin PIC

options:
  -h, --help      Get additional help

examples:
  Read 8 pin PIC device ID: pic readid
```

| Action | Purpose |
|---|---|
| `readid` | Enter programming mode, read configuration memory and print `userids: …` and `dev 0x… rev 0x…`. |

| Short | Long | Argument | Purpose |
|---|---|---|---|
| `-h` | `--help` | — | Show command help |

---

## Limitations

- **No bus syntax.** The `[`, `]`, `r` and data write (`0x55`) syntax handlers
  in UP mode are unfinished template code that toggle BIO4, BIO5 and BIO7,
  which are the adapter's SPI lines. Don't use bus syntax in UP mode. Mode
  macros `(0)`/`(1)` are placeholders too.
- `eprom write` doesn't support 27040/27080 or 23xx mask ROMs.
- The buffer is limited to 128 KB; larger EPROMs are handled one page at a time.
- Leaving UP mode frees the buffer (contents are lost) and turns off the PSU.
