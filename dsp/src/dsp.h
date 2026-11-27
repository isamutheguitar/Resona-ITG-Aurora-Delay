// dsp.h: state and entry points for ITG Aurora Delay DSP (org.itg.aurora-dsp).
#ifndef DSP_H
#define DSP_H

#include <stdint.h>

#include "params.h"

struct Dsp {
    // Parameters
    uint32_t bypass;      // 0: active, 1: bypass
    float feedback;       // 0..110 %
    float pitch;          // -12..+12 st
    float time_ms;        // 10..450 ms
    float clean;          // 0..100 %
    float vol;            // 0..100 %
    uint32_t pitch_step;  // 0: continuous, 1: 1-semitone step

    // Derived & smoothed parameters
    float bypass_fade;
    bool bypass_cleared;
    float target_delay_samples;
    float smooth_delay_samples;
    float target_semitones;
    float smooth_semitones;
    float smooth_fb;
    float smooth_clean;
    float smooth_vol;

    // 16-bit integer delay line (450 ms @ 48 kHz = 21,600 samples + headroom = 43.5 KB)
    static constexpr uint32_t kDelayLineSize = 21760u;
    int16_t delay_line[kDelayLineSize];
    uint32_t delay_write;
    float fb_sample;

    // Feedback 2nd-order Butterworth LPF (~4 kHz at 48 kHz)
    float fb_b0, fb_b1, fb_b2;
    float fb_a1, fb_a2;
    float fb_z1, fb_z2;

    // Sidechain 2nd-order Butterworth LPF (~600 Hz at 48 kHz) for 12 kHz YIN pitch detector
    float sc_b0, sc_b1, sc_b2;
    float sc_a1, sc_a2;
    float sc_z1, sc_z2;

    // 4x downsampled (12 kHz) incremental YIN pitch detector (window = 192 samples = 16 ms)
    static constexpr uint32_t kYinBufSize = 512u;
    static constexpr uint32_t kYinBufMask = kYinBufSize - 1u;
    static constexpr uint32_t kYinWindow = 192u;
    static constexpr uint32_t kTauMin = 9u;    // ~1333 Hz
    static constexpr uint32_t kTauMax = 150u;  // 80 Hz
    float yin_buf[kYinBufSize];
    float yin_diff[kTauMax + 1u];
    uint32_t yin_write;
    uint32_t yin_snap_write;
    uint32_t yin_ds_cnt;
    float yin_ds_acc;
    uint32_t yin_tau;
    uint32_t yin_half;
    float yin_partial_sum;
    float block_energy;
    uint32_t energy_cnt;
    float yin_running_sum;
    float last_period_12k;
    float cand_period_12k;
    uint32_t cand_count;

    // Attack transient detector
    float env_fast;
    float env_slow;
    uint32_t attack_hold;

    // Dual-bank crossfading dynamic-window PSOLA pitch shifter (4,096 floats = 16.0 KB)
    static constexpr uint32_t kPitchBufSize = 4096u;
    static constexpr uint32_t kPitchMask = kPitchBufSize - 1u;
    float pitch_buf[kPitchBufSize];
    uint32_t pitch_write;
    float phi_a;
    float win_a;
    float phi_b;
    float win_b;
    float xf_pos;
    bool xf_active;
    float target_win;
};

void dsp_init(Dsp &d);
void dsp_reset(Dsp &d);
void dsp_param(Dsp &d, uint32_t index, float value);
void dsp_process(Dsp &d, const float *in, float *out, uint32_t frames);

#endif
