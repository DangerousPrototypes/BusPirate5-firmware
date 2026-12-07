# `INFRARED` mode

Send and receive infrared remote-control signals using the IR Toy v3 hardware (or compatible sensors and an IR LED driver on the Bus Pirate IO pins). Three protocols are supported: **RAW** (aIR mark/space timing, any modulation frequency), **NEC**, and **RC5**.

## Synopsis

```
m infrared [-p raw|nec|rc5] [-f <kHz>] [-r barrier|38k_demod|56k_demod] [-h]
```

With no flags, the interactive setup menu is shown (with the option to reuse the settings saved in `bpirrxtx.bp`). If `-p` is given, setup runs without prompts and any missing flag uses its default.

## Setup flags

| Short | Long | Argument | Description |
|:-----:|------|:--------:|-------------|
| `-p` | `--protocol` | `raw\|nec\|rc5` | IR protocol. Default `raw`. Selects how bus writes are encoded and how received signals are decoded and displayed. |
| `-f` | `--freq` | `<kHz>` | TX carrier (modulation) frequency for **RAW** only, 20–60 kHz, default 38. Ignored for NEC (fixed 38 kHz) and RC5 (fixed 36 kHz). |
| `-r` | `--rxsensor` | `barrier\|38k_demod\|56k_demod` | Receive sensor used for decoding. Default `38k_demod`. |
| `-h` | `--help` | — | Show auto-generated help for the mode setup flags. |

## Pins

| Pin | Label | Direction | Function |
|-----|-------|:---------:|----------|
| BIO0 | — | out | **RAW only:** internal PIO-to-PIO link used by the RAW receiver. Do not connect anything to it. |
| BIO1 | `LERN` | in | 20–60 kHz learner. **RAW only:** used to measure the carrier frequency of received signals. |
| BIO3 | `BARR` | in | 38 kHz barrier sensor (`-r barrier`). |
| BIO4 | `IRTX` | out | IR LED transmitter. |
| BIO5 | `38k` | in | 36–40 kHz demodulator (`-r 38k_demod`, default). |
| BIO7 | `56k` | in | 56 kHz demodulator (`-r 56k_demod`). |

## Protocols at a glance

| Protocol | Carrier | Default bits | Value written by the bus syntax | Received packets displayed as |
|----------|---------|:------------:|----------------------------------|-------------------------------|
| RAW | `-f` setting (20–60 kHz) | 32 | One MARK/SPACE pair: `0xMMMMSSSS` (µs) | aIR packet: `$<kHz>:<MARK>,<SPACE>,...,;` |
| NEC | 38 kHz | 16 | `0xAACC` — address, command | `(0xRAW) Address: … Command: …` |
| RC5 | 36 kHz | 16 | 14-bit RC5 frame: toggle, address, command | `(0xRAW) SB1 SB2 Toggle Address Command` |

Received packets are printed **automatically** at the command prompt as they arrive (the mode polls the receiver in the background). The `r` read command is not implemented in this mode, and `[`, `]`, `{`, `}` have no effect.

## RAW protocol

### Receiving

Each received signal is printed as an aIR packet:

```
$<kHz>:<MARK1>,<SPACE1>,<MARK2>,<SPACE2>,...,<MARKn>,65535,;
```

| Field | Meaning |
|-------|---------|
| `$<kHz>` | Carrier frequency measured on the learner sensor (BIO1), rounded to kHz. `0` if the measurement failed. |
| `<MARK>` | Duration the IR carrier was **on**, in µs (1–65535). |
| `<SPACE>` | Duration the IR carrier was **off**, in µs (1–65535). |
| `65535` | Final space: receiver timed out, end of the signal. |
| `,;` | End of packet. |

Example (NEC-style signal captured with RAW):

```
$38:9024,4497,575,560,575,1690,...,575,65535,;
```

### Sending

Every value written on the bus is **one MARK/SPACE pair**, packed into 32 bits. Durations are in µs, and the carrier is the `-f` frequency set during mode setup.

| Bits | Field | Range | Description |
|------|-------|-------|-------------|
| 31:16 | MARK | 1–65535 µs | Carrier on time. |
| 15:0 | SPACE | 1–65535 µs | Carrier off time. |

| Goal | Syntax |
|------|--------|
| 9000 µs mark, 4500 µs space | `0x23281194` |
| 560 µs mark, 560 µs space, repeated 8 times | `0x02300230:8` |
| NEC header followed by a bit | `0x23281194 0x02300230` |

Notes:
- Do not use 0 for a MARK or SPACE. The value is decremented before transmission and wraps to 65535.
- For complete captured packets, `irtx` is easier than writing pairs on the bus (see below).

## NEC protocol

Carrier is fixed at 38 kHz (38.222 kHz). Standard (non-extended) NEC frames are used: 8-bit address, inverted address, 8-bit command, inverted command.

### Receiving

```
(0x<frame>) Address: <dec> (0x<hex>) Command: <dec> (0x<hex>)
```

| Field | Meaning |
|-------|---------|
| `0x<frame>` | Raw 32-bit frame as received. The low byte is the address: `[inv. command][command][inv. address][address]`. |
| `Address` | 8-bit address, decimal and hex. |
| `Command` | 8-bit command, decimal and hex. |

Example (address 4, command 8):

```
(0xf708fb04) Address: 4 (0x04) Command: 8 (0x08)
```

Frames whose inverted bytes don't match are silently dropped. This includes extended NEC (16-bit address) frames.

### Sending

Each value written on the bus sends one NEC frame. The inverted bytes are generated automatically.

| Bits | Field | Range | Description |
|------|-------|-------|-------------|
| 15:8 | Address | 0–255 | NEC address. |
| 7:0 | Command | 0–255 | NEC command. |
| 31:16 | — | — | Ignored. |

| Goal | Syntax |
|------|--------|
| Address 4, command 8 | `0x0408` |
| Address 0, command 0x45, sent 3 times | `0x0045:3` |

## RC5 protocol

Carrier is fixed at 36 kHz. Frames are 14 bits, Manchester encoded: `S1 S2 T A4..A0 C5..C0`.

### Receiving

```
(0x<frame>) SB1:<0|1> SB2:<0|1> Toggle:<0|1> Address: <dec> (0x<hex>) Command: <dec> (0x<hex>)
```

| Field | Bit(s) | Meaning |
|-------|:------:|---------|
| `0x<frame>` | 13:0 | Raw 14-bit RC5 frame. |
| `SB1` | 13 | Start bit 1 (always 1). |
| `SB2` | 12 | Start bit 2 (1 for standard RC5; inverted command bit 6 for extended RC5). |
| `Toggle` | 11 | Toggles each time a remote key is pressed again. |
| `Address` | 10:6 | 5-bit device address, decimal and hex. |
| `Command` | 5:0 | 6-bit command, decimal and hex. |

Example (address 0, command 12):

```
(0x300c) SB1:1 SB2:1 Toggle:0 Address: 0 (0x00) Command: 12 (0x0c)
```

Frames with invalid Manchester encoding are silently dropped.

### Sending

Each value written on the bus sends one RC5 frame. Both start bits are always set to 1 automatically.

| Bits | Field | Range | Description |
|------|-------|-------|-------------|
| 11 | Toggle | 0–1 | Toggle bit. Flip it to signal a new key press. |
| 10:6 | Address | 0–31 | Device address. |
| 5:0 | Command | 0–63 | Command. |
| 13:12 | S1, S2 | — | Forced to 1. Extended RC5 commands (64–127) can't be sent. |

The value is `(toggle << 11) | (address << 6) | command`:

| Goal | Syntax |
|------|--------|
| Address 0, command 12 | `0x000c` |
| Same, toggle bit set | `0x080c` |
| Address 5, command 16 | `0x0150` |

## Mode commands

These commands are available with every protocol. `irtx` and `irrx` always use the RAW/aIR engine, whatever protocol is selected. They temporarily replace the active protocol, and it is restored when the command finishes.

| Command | Description |
|---------|-------------|
| `irtx` | Transmit aIR packets from the command line or from a file. |
| `irrx` | Receive, display, save, and retransmit IR signals in aIR format. |
| `tvbgone` | TV-B-Gone: transmit 128 North American TV power-off codes. |
| `test` | IR Toy v3 hardware self-test. |

### `irtx`

```
irtx [aIR packet] [-f <file>] [-h]
```

| Short | Long | Argument | Description |
|:-----:|------|:--------:|-------------|
| — | — | `<aIR packet>` | Packet to transmit: `$<kHz>:<MARK1>,<SPACE1>,...,<MARKn>,<SPACEn>,;`. The carrier frequency in the packet is used, regardless of the mode setting. |
| `-f` | `--file` | `<file>` | Transmit every aIR packet in the file, one packet per line (8.3 filename). |
| `-h` | `--help` | — | Show help. |

- Maximum 127 MARK/SPACE pairs, 512 characters per packet.
- If the packet ends with a MARK, a 65535 µs SPACE is appended.
- The trailing `;` is consumed by the command line as a command separator; `irtx` adds it back automatically.

| Goal | Command |
|------|---------|
| Transmit a packet at 38 kHz | `irtx $38:900,1800,900,65535,;` |
| Transmit all packets in a file | `irtx -f example.air` |

### `irrx`

```
irrx [-f <file>] [-s 38b|38d|56d] [-h]
```

| Short | Long | Argument | Description |
|:-----:|------|:--------:|-------------|
| `-f` | `--file` | `<file>` | File to save captured packets to (8.3 filename, overwritten). Without it, packets can't be saved. |
| `-s` | `--sensor` | `38b\|38d\|56d` | Receive sensor: `38b` 38 kHz barrier (BIO3), `38d` 36–40 kHz demodulator (BIO5, default), `56d` 56 kHz demodulator (BIO7). Case-insensitive; an unknown value falls back to `38d`. |
| `-h` | `--help` | — | Show help. |

`irrx` waits for a packet (press `x` to exit while listening), shows it in aIR format with its carrier frequency and pair count, then waits for a key:

| Key | Action |
|:---:|--------|
| `s` | Append the packet to the `-f` file. |
| `r` / `t` | Retransmit the captured packet. |
| space | Listen for the next packet. |
| `x` | Exit. |

| Goal | Command |
|------|---------|
| Capture and display packets | `irrx` |
| Capture and save packets to a file | `irrx -f example.air` |
| Capture using the 56 kHz demodulator | `irrx -s 56d` |

### `tvbgone`

```
tvbgone [-h]
```

No flags (other than `-h`). Plays 128 North American TV power-off codes on the IR LED (BIO4) with a 250 ms gap between codes, printing a progress counter. The active protocol is restored afterwards.

### `test`

```
test [-h]
```

No flags (other than `-h`). IR Toy v3 self-test:

1. Checks the pull-ups on BIO1 (learner), BIO3 (barrier), BIO5 (38 kHz demodulator), and BIO7 (56 kHz demodulator).
2. Sends a test frame (`0xffff`) with the current protocol and waits for it to be received.

Prints `OK` or `FAIL` for each step and a total failure count.

## Examples

| Goal | Command |
|------|---------|
| Enter IR mode with the setup menu | `m infrared` |
| NEC mode, default sensor | `m infrared -p nec` |
| RC5 mode, 56 kHz demodulator | `m infrared -p rc5 -r 56k_demod` |
| RAW mode, 40 kHz carrier, barrier sensor | `m infrared -p raw -f 40 -r barrier` |
| NEC: send address 4, command 8 | `0x0408` |
| RC5: send address 0, command 12 | `0x000c` |
| RAW: send one 9000/4500 µs pair | `0x23281194` |
| Record a remote to a file | `irrx -f remote.air` |
| Replay the recording | `irtx -f remote.air` |
