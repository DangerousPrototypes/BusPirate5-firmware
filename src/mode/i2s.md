# `I2S` mode

Generate and stream digital audio over I2S. The Bus Pirate is the I2S **controller** on both interfaces. It drives the bit clock and word select for an I2S output device (e.g. a MAX98357A amplifier or a DAC) and for an I2S input device (e.g. an INMP441 or MSM261S4030H0 MEMS microphone).

## Synopsis

```
m i2s [-f <Hz>] [-d 16] [-g <0-8>] [-h]
```

With no flags, the interactive setup menu is shown (with the option to reuse the settings saved in `bpi2s.bp`). If `-f` is given, setup runs without prompts and any missing flag uses its default.

## Setup flags

| Short | Long | Argument | Description |
|:-----:|------|:--------:|-------------|
| `-f` | `--freq` | `<Hz>` | Sample rate, 4000–96000 Hz, default 44100. Used by both the output and the input. |
| `-d` | `--databits` | `16` | Output sample size. Only 16 bits is currently supported. |
| `-g` | `--gain` | `<0-8>` | Microphone gain for `loop`, in 6 dB steps (0 = unity, 4 = +24 dB, 8 = +48 dB). Default 4. |
| `-h` | `--help` | — | Show auto-generated help for the mode setup flags. |

## Pins

| Pin | Label | Direction | Function |
|-----|-------|:---------:|----------|
| BIO0 | `DATO` | out | Output serial data (SD / DIN). |
| BIO1 | `CLKO` | out | Output bit clock (BCLK / SCK). |
| BIO2 | `WSO` | out | Output word select (LRCLK / WS). |
| BIO5 | `DATI` | in | Input serial data from the microphone (SD). |
| BIO6 | `CLKI` | out | Input bit clock to the microphone (SCK). |
| BIO7 | `WSI` | out | Input word select to the microphone (WS). |

The output and input are independent I2S buses with their own clocks. Both run at the mode sample rate (or the `loop -f` override).

## Bus format

| | Output (BIO0–2) | Input (BIO5–7) |
|---|---|---|
| Format | Standard I2S (Philips), MSB first, MSB one bit clock after WS changes | Standard I2S (Philips), MSB first, MSB one bit clock after WS changes |
| Bits per channel | 16 | 32-bit slot, 24-bit sample (top 24 bits used) |
| Bit clocks per frame | 32 (BCLK = 32 × sample rate) | 64 (SCK = 64 × sample rate) |
| Channels | Stereo: WS low = left, WS high = right | Stereo: WS low = left, WS high = right |
| Clock activity | Runs only while audio is being sent; stops when there is no data | Runs only while `loop` is active |

Microphone notes:
- Most I2S MEMS microphones need SCK ≥ 1 MHz for normal operation. Use a sample rate of 16000 Hz or higher (64 × 16000 = 1.024 MHz).
- The microphone L/R pin selects its channel: low = left, high = right. Two microphones can share the bus for stereo.
- The microphone tri-states SD when it isn't driving its channel. Add a ~100 kΩ pull-down on SD, or the unused channel may pick up noise.

## Bus syntax

The bus syntax isn't used to move audio in this mode. Use the mode commands below.

| Syntax | Action |
|--------|--------|
| `[` / `{` | Prints `-i2s- start()`. No bus activity. |
| `]` / `}` | Prints `-i2s- stop()`. No bus activity. |
| write (e.g. `0x55`) | Prints `--i2s- write()`. Nothing is transmitted. |
| `r` | Returns the logic level of BIO7 (debug stub). |

## Mode commands

| Command | Description |
|---------|-------------|
| `sine` | Play a full-scale sine wave on the output. |
| `wav` | Show a WAV file header and play the start of the file on the output. |
| `loop` | Stream the microphone input to the output until a key is pressed. |

### `sine`

```
sine [Hz] [-s <seconds>] [-h]
```

| Short | Long | Argument | Description |
|:-----:|------|:--------:|-------------|
| — | — | `[Hz]` | Sine frequency in Hz. Default 1000. |
| `-s` | `--seconds` | `<seconds>` | Duration in seconds. Default 2. |
| `-h` | `--help` | — | Show help. |

- Plays a full-scale (±32767) 16-bit sine on both channels at the mode sample rate.
- A lookup table of up to 500 samples is built, covering 1–10 whole cycles of the sine. If the sample rate and sine frequency don't fit (e.g. a very low frequency at a high sample rate), an error is printed and nothing is played.
- Frequencies above half the sample rate will alias.

| Goal | Command |
|------|---------|
| 1 kHz for 2 seconds | `sine` |
| 2 kHz for 2 seconds | `sine 2000` |
| 1 kHz for 5 seconds | `sine 1000 -s 5` |

### `wav`

```
wav -f <file> [-h]
```

| Short | Long | Argument | Description |
|:-----:|------|:--------:|-------------|
| `-f` | `--file` | `<file>` | WAV file to read (8.3 filename). Required. |
| `-h` | `--help` | — | Show help. |

- Prints the WAV header fields: chunk IDs and sizes, audio format, channels, sample rate, byte rate, block align, bits per sample.
- Plays the first 1000 16-bit samples of the data chunk, repeated 5 times, at the **mode** sample rate. The file's sample rate and channel count are not applied.
- Each 16-bit sample is sent as one frame on the left channel. Stereo files are therefore played as interleaved L/R samples on the left channel only.
- Expects a canonical 44-byte PCM header with the `data` chunk directly after `fmt `.

| Goal | Command |
|------|---------|
| Show the header and play the start of a file | `wav -f test.wav` |

### `loop`

```
loop [-f <Hz>] [-d 16] [-g <0-8>] [-p <semitones>] [-e <milliseconds>] [-h]
```

| Short | Long | Argument | Description |
|:-----:|------|:--------:|-------------|
| `-f` | `--freq` | `<Hz>` | Sample rate for this loop, 4000–96000 Hz. Default: the mode setting. |
| `-d` | `--databits` | `16` | Data bits for this loop. Only 16 is supported. Default: the mode setting. |
| `-g` | `--gain` | `<0-8>` | Microphone gain for this loop, in 6 dB steps (0 = unity). Default: the mode setting. |
| `-p` | `--pitch` | `<semitones>` | Optional stereo pitch shift, -12 to +12 semitones. Positive raises pitch; negative lowers it. Omitted or 0 disables shifting. Playback speed and sample rate are unchanged. Can be combined with echo. |
| `-e` | `--echo` | `<milliseconds>` | Optional echo delay, 1–1000 ms, subject to available buffer capacity at the selected sample rate. Disabled when omitted. Mixes one delayed copy at half volume, separately on each channel. |
| `-h` | `--help` | — | Show help. |

- Captures both microphone channels and plays them on the output: left to left, right to right.
- Each sample is processed as follows:
  - the top 24 bits of the 32-bit slot are taken;
  - DC offset is removed (~27 Hz high-pass at 44.1 kHz);
  - gain is applied: the sample is shifted right by `8 − gain` bits to give a 16-bit sample;
  - the result is clipped to ±32767 instead of wrapping.
- Runs until **any key** is pressed. The output is then allowed to finish, the microphone clock stops, and the mode sample rate is restored.
- Flag values override the mode settings for this run only. They are not saved.
- Pitch shifting is applied after microphone gain and DC removal, using two crossfaded, interpolated delay reads. Both channels share the same timing. This is a basic effect, not automatic pitch correction; it may sound grainy or warbly, and upward shifts can alias high-frequency input.
- Pitch shifting adds a varying delay of roughly 2 samples to 32-64 ms, depending on sample rate and read phase, with silence while the history fills. Its stereo history is a power-of-two number of frames spanning at least 64 ms (minimum 256 frames): 16 KiB at 44.1/48 kHz, or 32 KiB at 96 kHz. There is no history allocation when pitch is 0.
- Echo is applied after pitch shifting (if enabled), with saturation to -32768...32767. The delay buffer stores the signal before the echo mix, so echoes do not repeat.
- Echo uses the shared 128 KiB buffer, released on exit. Required memory is approximately `sample_rate * delay_ms / 1000 * 4` bytes for stereo 16-bit samples. For example, 150 ms needs 26,460 bytes at 44.1 kHz or 57,600 bytes at 96 kHz. The longest allowed delay is 743 ms at 44.1 kHz or 341 ms at 96 kHz. Oversized requests or an occupied buffer report an error without starting audio or changing mode settings.
- Pitch and echo share one allocation. With pitch enabled, the maximum echo delay is 650 ms at 44.1 kHz, 597 ms at 48 kHz, or 256 ms at 96 kHz. The size is checked before audio starts, and the buffer is released on any-key exit.
- Omitting `-e` and omitting `-p` (or using `-p 0`) retains the original dry loopback and does not allocate a buffer. Exiting discards pending effects audio.

| Gain | Amplification | Typical use |
|:----:|:-------------:|-------------|
| 0 | +0 dB | Very loud sources; raw microphone level |
| 4 | +24 dB | Speech close to the microphone (mode default) |
| 6 | +36 dB | Quiet room / speech at a distance; mic noise becomes audible |
| 8 | +48 dB | Maximum; mostly noise for typical microphones |

With the microphone near the speaker, high gain will cause acoustic feedback (howling).

| Goal | Command |
|------|---------|
| Loop with the mode settings | `loop` |
| Loop at 16 kHz | `loop -f 16000` |
| Loop with +36 dB gain | `loop -g 6` |
| Loop at 48 kHz with +30 dB gain | `loop -f 48000 -g 5` |
| Loop with a 150 ms echo | `loop -g 5 -e 150` |
| Loop with a 250 ms echo using long flags | `loop --freq 48000 --echo 250` |
| Loop one octave down | `loop -p -12` |
| Loop one octave up | `loop --pitch 12` |
| Loop seven semitones up with a 150 ms echo | `loop -p 7 -e 150` |

Host regression tests for pitch frequency, stereo routing, echo, buffer limits, signed flags, and exit cleanup:

```sh
sh tests/test_i2s_loop.sh
```

## Examples

| Goal | Command |
|------|---------|
| Enter I2S mode with the setup menu | `m i2s` |
| I2S at 44.1 kHz, default gain | `m i2s -f 44100` |
| I2S at 16 kHz, +36 dB microphone gain | `m i2s -f 16000 -g 6` |
| Test the amplifier with a 440 Hz tone for 3 seconds | `sine 440 -s 3` |
| Play the start of a WAV file | `wav -f test.wav` |
| Microphone to amplifier, until a key is pressed | `loop` |
