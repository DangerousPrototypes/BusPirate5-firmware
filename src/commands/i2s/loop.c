// Copyright (c) 2026 Bus Pirate (http://buspirate.com)
// SPDX-License-Identifier: MIT
// Modified by Copilot: optional stereo pitch shift and echo using the shared buffer.
//
// I2S loopback: stream the I2S microphone input (stereo) to the I2S output until a key is pressed.
// Sample rate, data bits and gain flags override the mode settings for this command only.
#include <stdio.h>
#include <string.h>
#include "pico/stdlib.h"
#include "pirate.h"
#include "command_struct.h"
#include "lib/bp_args/bp_cmd.h"
#include "ui/ui_help.h"
#include "usb_rx.h"
#include "hardware/pio.h"
#include "pio_config.h"
#include "mode/i2s.h"
#include "pirate/mem.h"

static const char* const usage[] = {
    "loop [-f Hz] [-d bits] [-g gain] [-p semitones] [-e milliseconds]",
    "Loop microphone to output with mode settings:%s loop",
    "Loop at 16000Hz:%s loop -f 16000",
    "Loop with +36dB gain:%s loop -g 6",
    "Loop with a 150ms echo:%s loop -e 150",
    "Loop one octave down:%s loop -p -12",
    "Loop seven semitones up with echo:%s loop -p 7 -e 150",
};

static const bp_val_constraint_t echo_range = {
    .type = BP_VAL_UINT32,
    .u = { .min = 1, .max = 1000, .def = 0 },
};

static const bp_val_constraint_t pitch_range = {
    .type = BP_VAL_INT32,
    .i = { .min = -12, .max = 12, .def = 0 },
};

static const bp_command_opt_t loop_opts[] = {
    { "freq", 'f', BP_ARG_REQUIRED, "4000-96000", T_I2S_SPEED_MENU, &i2s_freq_range },
    { "databits", 'd', BP_ARG_REQUIRED, "16", T_I2S_DATA_BITS_MENU, &i2s_databits_range },
    { "gain", 'g', BP_ARG_REQUIRED, "0-8", T_I2S_GAIN_MENU, &i2s_gain_range },
    { "echo", 'e', BP_ARG_REQUIRED, "1-1000 ms", T_I2S_ECHO_DELAY, &echo_range },
    { "pitch", 'p', BP_ARG_REQUIRED, "-12..12", T_I2S_PITCH_SHIFT, &pitch_range },
    { 0 }
};

const bp_command_def_t loop_def = {
    .name = "loop",
    .description = T_HELP_I2S_LOOP,
    .opts = loop_opts,
    .usage = usage,
    .usage_count = count_of(usage),
};

typedef struct {
    int32_t x_prev;
    int32_t y_prev;
} dc_block_t;

typedef struct {
    int16_t left;
    int16_t right;
} stereo_frame_t;

typedef struct {
    stereo_frame_t* history;
    uint32_t frames;
    uint32_t position;
    uint32_t span_shift;
    int32_t phase;
    int32_t step;
} pitch_shift_t;

static const int32_t pitch_ratios[] = {
    32768, 34716, 36781, 38968, 41285, 43740, 46341, 49097, 52016, 55109, 58386, 61858, 65536,
    69433, 73562, 77936, 82570, 87480, 92682, 98193, 104032, 110218, 116772, 123715, 131072,
};

static stereo_frame_t pitch_read(const pitch_shift_t* pitch, uint32_t delay) {
    uint32_t index = (pitch->position - (delay >> 16)) & (pitch->frames - 1);
    stereo_frame_t a = pitch->history[index];
    stereo_frame_t b = pitch->history[(index - 1) & (pitch->frames - 1)];
    int32_t fraction = delay & 0xffff;
    return (stereo_frame_t){
        .left = (a.left * (65536 - fraction) + b.left * fraction) >> 16,
        .right = (a.right * (65536 - fraction) + b.right * fraction) >> 16,
    };
}

static stereo_frame_t pitch_process(pitch_shift_t* pitch, stereo_frame_t current) {
    int32_t period = (pitch->frames / 2) << 16;
    int32_t half_period = period / 2;
    int32_t other_phase = pitch->phase + half_period;
    if (other_phase >= period) {
        other_phase -= period;
    }
    pitch->history[pitch->position] = current;
    stereo_frame_t a = pitch_read(pitch, (2u << 16) + pitch->phase);
    stereo_frame_t b = pitch_read(pitch, (2u << 16) + other_phase);
    // Fade each read head out at its delay wrap; both channels share the same phase.
    int32_t triangle = pitch->phase < half_period ? pitch->phase : period - pitch->phase;
    int32_t weight = (triangle * 2) >> pitch->span_shift;
    stereo_frame_t output = {
        .left = (a.left * weight + b.left * (65536 - weight)) >> 16,
        .right = (a.right * weight + b.right * (65536 - weight)) >> 16,
    };
    pitch->position = (pitch->position + 1) & (pitch->frames - 1);
    pitch->phase += pitch->step;
    if (pitch->phase < 0) {
        pitch->phase += period;
    } else if (pitch->phase >= period) {
        pitch->phase -= period;
    }
    return output;
}

static int16_t clip_sample(int32_t sample) {
    if (sample > INT16_MAX) {
        return INT16_MAX;
    }
    if (sample < INT16_MIN) {
        return INT16_MIN;
    }
    return (int16_t)sample;
}

static stereo_frame_t echo_process(stereo_frame_t current, stereo_frame_t* delayed) {
    stereo_frame_t output = {
        .left = clip_sample((int32_t)current.left + delayed->left / 2),
        .right = clip_sample((int32_t)current.right + delayed->right / 2),
    };
    // Store the dry signal, not the mix: one echo without feedback.
    *delayed = current;
    return output;
}

// raw: 32-bit word from the i2s_in PIO (bit 31 = I2S delay slot, bits 30..7 = 24-bit sample)
// gain_shift: 0 = unity, each step adds +6dB (max 8)
static int16_t mic_process(dc_block_t* dc, uint32_t raw, uint32_t gain_shift) {
    int32_t x = (int32_t)(raw << 1) >> 8; // sign-extend the 24-bit sample

    // DC blocker: y = x - x_prev + y_prev*(255/256), ~27Hz high-pass at 44.1kHz
    int32_t y = x - dc->x_prev + (dc->y_prev - (dc->y_prev >> 8));
    dc->x_prev = x;
    dc->y_prev = y;

    int32_t s = y >> (8 - gain_shift); // 24 -> 16 bit with gain
    return clip_sample(s);
}

// Use the flag value if given, otherwise the mode setting. Returns false on an invalid flag value.
static bool flag_or_mode(char flag, uint32_t mode_value, uint32_t* out) {
    uint32_t value;
    bp_cmd_status_t st = bp_cmd_flag(&loop_def, flag, &value);
    if (st == BP_CMD_INVALID) {
        return false;
    }
    *out = (st == BP_CMD_OK) ? value : mode_value;
    return true;
}

void loop_handler(struct command_result* res) {
    if (bp_cmd_help_check(&loop_def, res->help_flag)) {
        return;
    }

    uint32_t freq, bits, gain;
    if (!flag_or_mode('f', i2s_mode_config.freq, &freq) || !flag_or_mode('d', i2s_mode_config.bits, &bits) ||
        !flag_or_mode('g', i2s_mode_config.gain, &gain)) {
        res->error = true;
        return;
    }
    if (gain > 8) {
        gain = 8;
    }

    uint32_t echo_ms;
    if (bp_cmd_flag(&loop_def, 'e', &echo_ms) == BP_CMD_INVALID) {
        res->error = true;
        return;
    }

    int32_t semitones;
    if (bp_cmd_flag(&loop_def, 'p', &semitones) == BP_CMD_INVALID) {
        res->error = true;
        return;
    }

    if (!i2s_update_pio_frequency(freq, false)) {
        printf("Unsupported frequency: %u Hz\r\n", (unsigned)freq);
        res->error = true;
        return;
    }

    uint32_t delay_frames = (freq * echo_ms + 500) / 1000;
    size_t delay_bytes = delay_frames * sizeof(stereo_frame_t);
    pitch_shift_t pitch = {0};
    if (semitones != 0) {
        pitch.frames = 256;
        pitch.span_shift = 7;
        while (pitch.frames < (freq * 64 + 999) / 1000) {
            pitch.frames *= 2;
            pitch.span_shift++;
        }
        pitch.step = 65536 - pitch_ratios[semitones + 12];
    }
    size_t pitch_bytes = pitch.frames * sizeof(stereo_frame_t);
    size_t audio_bytes = delay_bytes + pitch_bytes;
    uint8_t* audio_memory = NULL;
    if (audio_bytes != 0) {
        if (audio_bytes > BIG_BUFFER_SIZE) {
            printf(GET_T(T_I2S_EFFECTS_TOO_LARGE), (unsigned)audio_bytes);
            res->error = true;
            return;
        }
        audio_memory = mem_alloc(audio_bytes, BP_BIG_BUFFER_I2S_AUDIO);
        if (audio_memory == NULL) {
            printf("%s\r\n", GET_T(T_I2S_EFFECTS_ALLOC_ERROR));
            res->error = true;
            return;
        }
        memset(audio_memory, 0, audio_bytes);
    }
    pitch.history = (stereo_frame_t*)audio_memory;
    stereo_frame_t* delay = echo_ms != 0 ? (stereo_frame_t*)(audio_memory + pitch_bytes) : NULL;
    uint32_t delay_position = 0;

    printf("I2S loop: %u Hz, %u bits, gain %u (+%udB)\r\n",
           (unsigned)freq,
           (unsigned)bits,
           (unsigned)gain,
           (unsigned)(gain * 6));
    printf("%s\r\n", GET_T(T_PRESS_ANY_KEY_TO_EXIT));

    PIO pio_in = i2s_pio_config_in.pio;
    uint sm_in = i2s_pio_config_in.sm;
    PIO pio_out = i2s_pio_config_out.pio;
    uint sm_out = i2s_pio_config_out.sm;
    dc_block_t dc_left = { 0 }, dc_right = { 0 };

    i2s_update_pio_frequency(freq, true);
    i2s_in_start();

    for (uint32_t frame = 0;; frame++) {
        // check for a key press every 256 frames to keep the per-sample loop tight
        char c;
        if (((frame & 0xff) == 0) && rx_fifo_try_get(&c)) {
            break;
        }
        uint32_t raw_left = pio_sm_get_blocking(pio_in, sm_in);
        uint32_t raw_right = pio_sm_get_blocking(pio_in, sm_in);
        int16_t left = mic_process(&dc_left, raw_left, gain);
        int16_t right = mic_process(&dc_right, raw_right, gain);
        if (pitch.frames != 0) {
            stereo_frame_t output = pitch_process(&pitch, (stereo_frame_t){ .left = left, .right = right });
            left = output.left;
            right = output.right;
        }
        if (delay != NULL) {
            stereo_frame_t output = echo_process((stereo_frame_t){ .left = left, .right = right },
                                                 &delay[delay_position]);
            left = output.left;
            right = output.right;
            if (++delay_position == delay_frames) {
                delay_position = 0;
            }
        }
        // i2s_out sends bits 31:16 with WS high (right), bits 15:0 with WS low (left)
        pio_sm_put_blocking(pio_out, sm_out, ((uint32_t)(uint16_t)right << 16) | (uint16_t)left);
    }

    i2s_in_stop();
    while (!pio_sm_is_tx_fifo_empty(pio_out, sm_out)) {
        // let the output finish playing before restoring the mode sample rate
    }
    i2s_update_pio_frequency(i2s_mode_config.freq, true);
    if (audio_memory != NULL) {
        mem_free(audio_memory);
    }
}
