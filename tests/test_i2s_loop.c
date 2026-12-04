// Copyright (c) 2026 Bus Pirate (http://buspirate.com)
// SPDX-License-Identifier: MIT
// The production command is compiled below with only its hardware includes removed.
#include <assert.h>
#include <complex.h>
#include <math.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lib/bp_args/bp_cmd.h"
#include "lib/bp_number/bp_number.h"
#include "pirate/mem.h"

typedef unsigned int uint;
typedef int PIO;
#define count_of(a) (sizeof(a) / sizeof((a)[0]))
#define BIG_BUFFER_SIZE (128 * 1024)
enum {
    T_I2S_SPEED_MENU, T_I2S_DATA_BITS_MENU, T_I2S_GAIN_MENU,
    T_I2S_ECHO_DELAY, T_I2S_PITCH_SHIFT, T_HELP_I2S_LOOP,
    T_I2S_EFFECTS_TOO_LARGE, T_I2S_EFFECTS_ALLOC_ERROR, T_PRESS_ANY_KEY_TO_EXIT
};
struct command_result { bool help_flag, error; };
struct { uint32_t freq, bits, gain; } i2s_mode_config = {44100, 16, 4};
struct { PIO pio; uint sm; } i2s_pio_config_in = {1, 1}, i2s_pio_config_out = {1, 0};
const bp_val_constraint_t i2s_freq_range = {0}, i2s_databits_range = {0}, i2s_gain_range = {0};
static uint32_t requested_freq, requested_echo;
static int32_t requested_pitch;
static bool fail_alloc, help, invalid, reject_frequency;
static uint32_t key_calls, starts, stops, allocations, releases, rate_calls, last_rate, output_frames;
static size_t allocated_bytes;
static uint8_t storage[BIG_BUFFER_SIZE] __attribute__((aligned(4)));
static const char* command_line;
const char* ln_cmdln_current(void) { return command_line; }
size_t ln_cmdln_remaining(void) { return strlen(command_line); }
#include "args_under_test.inc"

static const char* text(int id) {
    if (id == T_I2S_EFFECTS_TOO_LARGE) return "Audio effects: %u bytes too large\r\n";
    if (id == T_I2S_EFFECTS_ALLOC_ERROR) return "Allocation failed";
    return "Press any key";
}
#define GET_T(id) text(id)
bool bp_cmd_help_check(const bp_command_def_t* def, bool flag) { (void)def; (void)flag; return help; }
bp_cmd_status_t bp_cmd_flag(const bp_command_def_t* def, char flag, void* out) {
    if (flag == 'p') {
        *(int32_t*)out = requested_pitch;
        const bp_command_opt_t* opt = def->opts;
        while (opt->short_name != 'p') opt++;
        assert(opt->constraint->type == BP_VAL_INT32);
        assert(opt->constraint->i.min == -12 && opt->constraint->i.max == 12);
        if (requested_pitch < -12 || requested_pitch > 12) return BP_CMD_INVALID;
        return requested_pitch ? BP_CMD_OK : BP_CMD_MISSING;
    }
    uint32_t* value = out;
    if (flag == 'e') {
        *value = requested_echo;
        return invalid ? BP_CMD_INVALID : requested_echo ? BP_CMD_OK : BP_CMD_MISSING;
    }
    if (flag == 'f' && requested_freq) { *value = requested_freq; return BP_CMD_OK; }
    *value = 0;
    return BP_CMD_MISSING;
}
bool i2s_update_pio_frequency(uint32_t freq, bool enable) {
    if (enable) { rate_calls++; last_rate = freq; }
    return !reject_frequency;
}
void i2s_in_start(void) { starts++; }
void i2s_in_stop(void) { stops++; }
bool rx_fifo_try_get(char* c) { *c = 'x'; return ++key_calls == 2; }
uint32_t pio_sm_get_blocking(PIO pio, uint sm) { (void)pio; (void)sm; return 1000u << 15; }
void pio_sm_put_blocking(PIO pio, uint sm, uint32_t frame) {
    (void)pio; (void)sm; (void)frame; output_frames++;
}
bool pio_sm_is_tx_fifo_empty(PIO pio, uint sm) { (void)pio; (void)sm; return true; }
uint8_t* mem_alloc(size_t bytes, uint32_t owner) {
    assert(owner == BP_BIG_BUFFER_I2S_AUDIO && bytes <= BIG_BUFFER_SIZE);
    allocations++;
    allocated_bytes = bytes;
    return fail_alloc ? NULL : storage;
}
void mem_free(uint8_t* ptr) { assert(ptr == storage); releases++; }

#include "loop_under_test.inc"

static void reset(void) {
    requested_freq = requested_echo = 0;
    requested_pitch = 0;
    fail_alloc = help = invalid = reject_frequency = false;
    key_calls = starts = stops = allocations = releases = rate_calls = last_rate = output_frames = 0;
    allocated_bytes = 0;
    memset(storage, 0xff, sizeof(storage));
}

static void test_commands(void) {
    struct command_result result;
    for (int pitch = -12; pitch <= 12; pitch++) {
        for (unsigned echo = 0; echo <= 150; echo += 150) {
            reset(); result = (struct command_result){0};
            requested_pitch = pitch; requested_echo = echo;
            loop_handler(&result);
            assert(!result.error && starts == 1 && stops == 1 && output_frames == 256);
            assert(rate_calls == 2 && last_rate == 44100);
            assert(i2s_mode_config.freq == 44100 && i2s_mode_config.gain == 4);
            assert(allocations == (unsigned)(pitch != 0 || echo != 0) && releases == allocations);
            assert(allocated_bytes == (pitch ? 16384u : 0u) + (echo ? 26460u : 0u));
        }
    }
    for (unsigned combined = 0; combined <= 1; combined++) {
        reset(); result = (struct command_result){0};
        requested_freq = 96000; requested_pitch = combined ? 7 : 0;
        requested_echo = combined ? 256 : 341;
        loop_handler(&result);
        assert(!result.error && releases == 1 && last_rate == 44100);
        assert(allocated_bytes == (combined ? 131072 : 130944));
        reset(); result = (struct command_result){0};
        requested_freq = 96000; requested_pitch = combined ? 7 : 0;
        requested_echo = combined ? 257 : 342;
        loop_handler(&result);
        assert(result.error && allocations == 0 && starts == 0 && rate_calls == 0);
    }
    for (unsigned failure = 0; failure < 5; failure++) {
        reset(); result = (struct command_result){0};
        requested_pitch = 7; requested_echo = 150;
        fail_alloc = failure == 0;
        invalid = failure == 1;
        if (failure == 2) requested_pitch = -13;
        if (failure == 3) requested_pitch = 13;
        reject_frequency = failure == 4;
        loop_handler(&result);
        assert(result.error && releases == 0 && starts == 0 && rate_calls == 0);
    }
    reset(); result = (struct command_result){0}; help = true;
    loop_handler(&result);
    assert(!result.error && allocations == 0 && starts == 0);
}

static void test_echo(void) {
    stereo_frame_t ring[3] = {{0}}, input, output;
    for (unsigned i = 0; i < 10; i++) {
        input = (stereo_frame_t){i == 0 ? 2000 : 0, i == 1 ? -4000 : 0};
        output = echo_process(input, &ring[i % 3]);
        assert(output.left == (i == 0 ? 2000 : i == 3 ? 1000 : 0));
        assert(output.right == (i == 1 ? -4000 : i == 4 ? -2000 : 0));
    }
    stereo_frame_t delayed = {32767, -32768};
    output = echo_process((stereo_frame_t){32767, -32768}, &delayed);
    assert(output.left == 32767 && output.right == -32768);
}

static void fft(double complex* values, unsigned count) {
    for (unsigned i = 1, j = 0; i < count; i++) {
        unsigned bit = count / 2;
        for (; j & bit; bit /= 2) j ^= bit;
        j ^= bit;
        if (i < j) {
            double complex temp = values[i]; values[i] = values[j]; values[j] = temp;
        }
    }
    for (unsigned width = 2; width <= count; width *= 2) {
        double complex step = cexp(-2.0 * I * acos(-1.0) / width);
        for (unsigned base = 0; base < count; base += width) {
            double complex phase = 1;
            for (unsigned j = 0; j < width / 2; j++, phase *= step) {
                double complex a = values[base + j], b = phase * values[base + j + width / 2];
                values[base + j] = a + b; values[base + j + width / 2] = a - b;
            }
        }
    }
}

static void test_pitch(void) {
    enum { samples = 32768, rate = 16000 };
    static double complex spectrum[samples];
    static stereo_frame_t history[1024];
    for (int semitones = -12; semitones <= 12; semitones++) {
        if (!semitones) continue;
        memset(history, 0, sizeof(history));
        pitch_shift_t pitch = {
            .history = history, .frames = count_of(history), .span_shift = 9,
            .step = 65536 - pitch_ratios[semitones + 12],
        };
        for (unsigned i = 0; i < samples + 4096; i++) {
            int16_t sample = (int16_t)(10000 * sin(2.0 * acos(-1.0) * 440 * i / rate));
            stereo_frame_t output = pitch_process(&pitch, (stereo_frame_t){sample, 0});
            assert(output.right == 0);
            if (i >= 4096) {
                unsigned j = i - 4096;
                spectrum[j] = output.left * (0.5 - 0.5 * cos(2.0 * acos(-1.0) * j / (samples - 1)));
            }
        }
        fft(spectrum, samples);
        unsigned peak = 1;
        for (unsigned i = 2; i < samples / 2; i++) {
            if (cabs(spectrum[i]) > cabs(spectrum[peak])) peak = i;
        }
        double measured = (double)peak * rate / samples;
        double expected = 440 * pow(2.0, semitones / 12.0);
        printf("Pitch %+d: %.2f Hz, expected %.2f Hz\n", semitones, measured, expected);
        assert(fabs(measured - expected) < expected * 0.01);
    }
    // Stress interpolation and phase wrap at both octave limits with full-scale samples.
    for (int semitones = -12; semitones <= 12; semitones += 24) {
        memset(history, 0, sizeof(history));
        pitch_shift_t pitch = {
            .history = history, .frames = count_of(history), .span_shift = 9,
            .step = 65536 - pitch_ratios[semitones + 12],
        };
        for (unsigned i = 0; i < 100000; i++) {
            int16_t sample = i & 1 ? INT16_MIN : INT16_MAX;
            stereo_frame_t output = pitch_process(&pitch, (stereo_frame_t){sample, sample});
            assert(output.left == output.right);
        }
    }
}

static void test_signed_flags(void) {
    static const char* lines[] = {
        "loop -p -12 -e 150", "loop --pitch -12 --echo 150",
        "loop --pitch=-12 --echo=150", "loop -e 150 -p -12",
        "loop --echo=150 --pitch=-12",
    };
    for (unsigned i = 0; i < count_of(lines); i++) {
        command_line = lines[i];
        int32_t value;
        assert(bp_cmd_get_int32(&loop_def, 'p', &value) && value == -12);
        const char* token;
        size_t length;
        assert(cmd_scan_flag(&loop_def, 'e', &token, &length));
        assert(length == 3 && memcmp(token, "150", 3) == 0);
    }
    command_line = "loop -p --echo 150";
    int32_t value;
    assert(!bp_cmd_get_int32(&loop_def, 'p', &value));
    const char* token;
    size_t length;
    assert(cmd_scan_flag(&loop_def, 'e', &token, &length) && length == 3);
}

int main(void) {
    test_signed_flags();
    test_echo();
    test_commands();
    test_pitch();
    puts("PASS: stereo pitch frequency, wrap/interpolation, echo, combined buffer limits, exit and failure cleanup");
}
