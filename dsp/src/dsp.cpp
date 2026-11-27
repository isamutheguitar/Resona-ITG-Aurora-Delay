// dsp.cpp: Feedback-loop pitch-shift delay (BANANANA AURORA style) DSP engine.
#include "dsp.h"

#include <resona/math.h>

namespace {

static constexpr float kSampleRate = 48000.0f;
static constexpr float kYinSampleRate = 12000.0f;
static constexpr float kDelayScale = 8191.0f;            // [-4.0, +4.0] mapped to int16_t
static constexpr float kInvDelayScale = 1.0f / 8191.0f;
static constexpr float kNoiseGatePower = 1.0e-6f;        // -60 dB RMS squared
static constexpr float kYinThreshold = 0.12f;
static constexpr float kWinMinSamples = 144.0f;          // 3.0 ms at 48 kHz
static constexpr float kWinMaxSamples = 1344.0f;         // 28.0 ms at 48 kHz
static constexpr float kDefaultWinSamples = 480.0f;      // 10.0 ms default
static constexpr float kBaseDelay = 32.0f;
static constexpr float kBypassFadeStep = 1.0f / 192.0f;  // 4.0 ms clickless bypass crossfade
static constexpr float kDelaySmoothAlpha = 0.001157f;    // ~18 ms LPF time constant at 48 kHz
static constexpr float kPitchSmoothAlpha = 0.001736f;    // ~12 ms LPF time constant at 48 kHz
static constexpr float kGainSmoothAlpha = 0.00416f;      // ~5 ms LPF time constant at 48 kHz
static constexpr float kWinXfadeStep = 1.0f / 288.0f;    // 6.0 ms window bank crossfade
static constexpr uint32_t kAttackHoldSamples = 600u;     // 12.5 ms transient hold

static inline float clampf(float x, float lo, float hi)
{
    if (!(x == x)) {
        return 0.0f;
    }
    return x < lo ? lo : (x > hi ? hi : x);
}

static inline int clampi(int x, int lo, int hi)
{
    return x < lo ? lo : (x > hi ? hi : x);
}

static inline float flush_denormal(float x)
{
    return (resona_fabsf(x) < 1.0e-20f) ? 0.0f : x;
}

static void compute_biquad_lpf(float fc, float &b0, float &b1, float &b2, float &a1, float &a2)
{
    const float w0 = 2.0f * RESONA_PI * fc / kSampleRate;
    const float cos_w0 = resona_cosf(w0);
    const float sin_w0 = resona_sinf(w0);
    const float alpha = sin_w0 / 1.41421356f;  // Butterworth Q = 1 / sqrt(2)
    const float a0_inv = 1.0f / (1.0f + alpha);

    b0 = ((1.0f - cos_w0) * 0.5f) * a0_inv;
    b1 = (1.0f - cos_w0) * a0_inv;
    b2 = b0;
    a1 = (-2.0f * cos_w0) * a0_inv;
    a2 = (1.0f - alpha) * a0_inv;
}

static void update_pitch_target(Dsp &d)
{
    const float p = clampf(d.pitch, -12.0f, 12.0f);
    if (d.pitch_step != 0u) {
        const int rounded = (int)(p + (p >= 0.0f ? 0.5f : -0.5f));
        d.target_semitones = (float)clampi(rounded, -12, 12);
    } else {
        d.target_semitones = p;
    }
}

static void update_time_target(Dsp &d)
{
    const float ms = clampf(d.time_ms, 10.0f, 450.0f);
    d.target_delay_samples = ms * 48.0f;
}

static void clear_audio_history(Dsp &d)
{
    for (uint32_t i = 0u; i < Dsp::kDelayLineSize; ++i) {
        d.delay_line[i] = 0;
    }
    d.delay_write = 0u;
    d.fb_sample = 0.0f;
    d.fb_z1 = 0.0f;
    d.fb_z2 = 0.0f;
    d.sc_z1 = 0.0f;
    d.sc_z2 = 0.0f;

    for (uint32_t i = 0u; i < Dsp::kYinBufSize; ++i) {
        d.yin_buf[i] = 0.0f;
    }
    for (uint32_t i = 0u; i <= Dsp::kTauMax; ++i) {
        d.yin_diff[i] = 0.0f;
    }
    d.yin_diff[0] = 1.0f;
    d.yin_write = 0u;
    d.yin_snap_write = 0u;
    d.yin_ds_cnt = 0u;
    d.yin_ds_acc = 0.0f;
    d.yin_tau = 1u;
    d.yin_half = 0u;
    d.yin_partial_sum = 0.0f;
    d.block_energy = 0.0f;
    d.energy_cnt = 0u;
    d.yin_running_sum = 0.0f;
    d.last_period_12k = 0.0f;
    d.cand_period_12k = 0.0f;
    d.cand_count = 0u;
    d.env_fast = 0.0f;
    d.env_slow = 0.0f;
    d.attack_hold = 0u;

    for (uint32_t i = 0u; i < Dsp::kPitchBufSize; ++i) {
        d.pitch_buf[i] = 0.0f;
    }
    d.pitch_write = 0u;
    d.phi_a = 0.0f;
    d.win_a = kDefaultWinSamples;
    d.phi_b = 0.0f;
    d.win_b = kDefaultWinSamples;
    d.xf_pos = 0.0f;
    d.xf_active = false;
    d.target_win = kDefaultWinSamples;
}

static uint32_t find_local_min_in_range(const float *diff, uint32_t lo, uint32_t hi, float *out_val)
{
    if (lo < Dsp::kTauMin) lo = Dsp::kTauMin;
    if (hi > Dsp::kTauMax) hi = Dsp::kTauMax;
    if (lo > hi) lo = hi;
    uint32_t best = lo;
    float best_val = diff[lo];
    for (uint32_t t = lo + 1u; t <= hi; ++t) {
        if (diff[t] < best_val) {
            best_val = diff[t];
            best = t;
        }
    }
    *out_val = best_val;
    return best;
}

static void finish_yin_and_update_window(Dsp &d)
{
    uint32_t best_tau = 0u;
    float min_val = 1.0e9f;
    uint32_t min_tau = Dsp::kTauMin;

    for (uint32_t tau = Dsp::kTauMin; tau < Dsp::kTauMax; ++tau) {
        const float val = d.yin_diff[tau];
        if (val < min_val) {
            min_val = val;
            min_tau = tau;
        }
        if (val < kYinThreshold) {
            while (tau + 1u < Dsp::kTauMax && d.yin_diff[tau + 1u] < d.yin_diff[tau]) {
                ++tau;
            }
            best_tau = tau;
            break;
        }
    }

    if (best_tau == 0u) {
        if (min_val < 0.20f && d.last_period_12k > 0.0f) {
            const float r = (float)min_tau / d.last_period_12k;
            if (r >= 0.80f && r <= 1.25f) {
                best_tau = min_tau;
            } else {
                return;
            }
        } else {
            return;
        }
    }

    // Octave-error guard 1
    if (d.yin_diff[best_tau] >= 0.025f) {
        if (best_tau * 2u <= Dsp::kTauMax) {
            const uint32_t d_lo = best_tau * 2u > 2u ? best_tau * 2u - 2u : Dsp::kTauMin;
            const uint32_t d_hi = best_tau * 2u + 2u;
            float val_2x = 1.0f;
            const uint32_t tau_2x = find_local_min_in_range(d.yin_diff, d_lo, d_hi, &val_2x);
            if (val_2x < 0.12f && val_2x < d.yin_diff[best_tau] * 0.65f) {
                best_tau = tau_2x;
            }
        }
        if (best_tau * 3u <= Dsp::kTauMax) {
            const uint32_t d_lo = best_tau * 3u > 2u ? best_tau * 3u - 2u : Dsp::kTauMin;
            const uint32_t d_hi = best_tau * 3u + 2u;
            float val_3x = 1.0f;
            const uint32_t tau_3x = find_local_min_in_range(d.yin_diff, d_lo, d_hi, &val_3x);
            if (val_3x < 0.12f && val_3x < d.yin_diff[best_tau] * 0.65f) {
                best_tau = tau_3x;
            }
        }
    }

    // Octave-error guard 2
    if (d.last_period_12k > 0.0f) {
        const float ratio = (float)best_tau / d.last_period_12k;
        if ((ratio > 0.44f && ratio < 0.58f) || ratio > 1.75f) {
            const uint32_t p_lo = (uint32_t)(d.last_period_12k * 0.88f);
            const uint32_t p_hi = (uint32_t)(d.last_period_12k * 1.12f);
            float val_prev = 1.0f;
            const uint32_t tau_prev = find_local_min_in_range(d.yin_diff, p_lo, p_hi, &val_prev);
            if (val_prev < 0.18f && (ratio > 1.75f || d.yin_diff[best_tau] > val_prev * 0.60f)) {
                best_tau = tau_prev;
            }
        }
    }

    // Parabolic interpolation
    float tau_est = (float)best_tau;
    if (best_tau > Dsp::kTauMin && best_tau < Dsp::kTauMax) {
        const float s0 = d.yin_diff[best_tau - 1u];
        const float s1 = d.yin_diff[best_tau];
        const float s2 = d.yin_diff[best_tau + 1u];
        const float denom = 2.0f * (s0 - 2.0f * s1 + s2);
        if (resona_fabsf(denom) > 1.0e-9f) {
            const float delta = (s0 - s2) / denom;
            if (delta > -1.0f && delta < 1.0f) {
                tau_est += delta;
            }
        }
    }

    if (tau_est < (float)Dsp::kTauMin || tau_est > (float)Dsp::kTauMax) {
        return;
    }

    // 2-cycle jump confirmation
    if (d.last_period_12k > 0.0f) {
        const float rel = tau_est / d.last_period_12k;
        if (rel < 0.80f || rel > 1.25f) {
            const float cand_rel = (d.cand_period_12k > 0.0f) ? (tau_est / d.cand_period_12k) : 0.0f;
            if (d.cand_count >= 1u && cand_rel >= 0.85f && cand_rel <= 1.18f) {
                d.cand_count = 0u;
            } else {
                d.cand_period_12k = tau_est;
                d.cand_count = 1u;
                return;
            }
        } else {
            d.cand_count = 0u;
        }
    }

    d.last_period_12k = tau_est;
    const float t0_48k = tau_est * (kSampleRate / kYinSampleRate);
    d.target_win = clampf(2.0f * t0_48k, kWinMinSamples, kWinMaxSamples);
}

static void step_yin_incremental(Dsp &d)
{
    if (d.yin_tau <= Dsp::kTauMax) {
        const uint32_t mask = Dsp::kYinBufMask;
        const uint32_t tau = d.yin_tau;
        const uint32_t half_win = Dsp::kYinWindow >> 1u;  // 96 MACs/sample

        if (tau == 1u && d.yin_half == 0u) {
            d.yin_snap_write = d.yin_write;
            d.yin_running_sum = 0.0f;
        }
        const uint32_t w_base = d.yin_snap_write;

        if (d.yin_half == 0u) {
            float sum = 0.0f;
            for (uint32_t j = 0u; j < half_win; ++j) {
                const float x0 = d.yin_buf[(w_base - 1u - j) & mask];
                const float x1 = d.yin_buf[(w_base - 1u - j - tau) & mask];
                const float diff = x0 - x1;
                sum += diff * diff;
            }
            d.yin_partial_sum = sum;
            d.yin_half = 1u;
        } else {
            float sum = d.yin_partial_sum;
            for (uint32_t j = half_win; j < Dsp::kYinWindow; ++j) {
                const float x0 = d.yin_buf[(w_base - 1u - j) & mask];
                const float x1 = d.yin_buf[(w_base - 1u - j - tau) & mask];
                const float diff = x0 - x1;
                sum += diff * diff;
            }
            d.yin_running_sum += sum;
            if (d.yin_running_sum > 1.0e-12f) {
                d.yin_diff[tau] = sum * ((float)tau / d.yin_running_sum);
            } else {
                d.yin_diff[tau] = 1.0f;
            }
            d.yin_half = 0u;
            ++d.yin_tau;
        }
    } else {
        const float mean_power = (d.energy_cnt > 0u) ? (d.block_energy / (float)d.energy_cnt) : 0.0f;
        d.block_energy = 0.0f;
        d.energy_cnt = 0u;
        d.yin_tau = 1u;
        d.yin_half = 0u;
        if (mean_power <= kNoiseGatePower) {
            d.last_period_12k = 0.0f;
            d.cand_count = 0u;
        } else if (d.attack_hold == 0u) {
            finish_yin_and_update_window(d);
        }
    }
}

static inline float read_delay_line_linear(const Dsp &d)
{
    float rpos = (float)d.delay_write - d.smooth_delay_samples;
    while (rpos < 0.0f) {
        rpos += (float)Dsp::kDelayLineSize;
    }
    uint32_t idx0 = (uint32_t)rpos;
    const float frac = rpos - (float)idx0;
    if (idx0 >= Dsp::kDelayLineSize) {
        idx0 %= Dsp::kDelayLineSize;
    }
    uint32_t idx1 = idx0 + 1u;
    if (idx1 >= Dsp::kDelayLineSize) {
        idx1 = 0u;
    }
    const float s0 = (float)d.delay_line[idx0] * kInvDelayScale;
    const float s1 = (float)d.delay_line[idx1] * kInvDelayScale;
    return s0 + frac * (s1 - s0);
}

static inline void write_delay_line(Dsp &d, float v)
{
    const float clamped = clampf(v, -4.0f, 4.0f);
    const float scaled = clamped * kDelayScale;
    const int qi = (int)(scaled + (scaled >= 0.0f ? 0.5f : -0.5f));
    d.delay_line[d.delay_write] = (int16_t)clampi(qi, -32767, 32767);
    if (++d.delay_write >= Dsp::kDelayLineSize) {
        d.delay_write = 0u;
    }
}

static inline float read_pitch_linear(const Dsp &d, float delay_samples)
{
    const float pos = (float)d.pitch_write - delay_samples;
    const int i0 = (int)pos - (pos < 0.0f ? 1 : 0);
    const float frac = pos - (float)i0;
    const uint32_t idx0 = (uint32_t)i0 & Dsp::kPitchMask;
    const uint32_t idx1 = (idx0 + 1u) & Dsp::kPitchMask;
    return d.pitch_buf[idx0] + frac * (d.pitch_buf[idx1] - d.pitch_buf[idx0]);
}

static inline float process_dual_tap_bank(const Dsp &d, float &phi, float win, float ratio)
{
    const float phase_inc = (1.0f - ratio) / win;
    phi += phase_inc;
    if (phi >= 1.0f) {
        phi -= 1.0f;
    } else if (phi < 0.0f) {
        phi += 1.0f;
    }

    const float p0 = phi;
    float p1 = p0 + 0.5f;
    if (p1 >= 1.0f) {
        p1 -= 1.0f;
    }

    const float s0 = read_pitch_linear(d, kBaseDelay + p0 * win);
    const float s1 = read_pitch_linear(d, kBaseDelay + p1 * win);
    const float w0 = 0.5f * (1.0f - resona_cosf(2.0f * RESONA_PI * p0));
    const float w1 = 1.0f - w0;
    return w0 * s0 + w1 * s1;
}

}  // namespace

void dsp_init(Dsp &d)
{
    d.bypass = 0u;
    d.feedback = 45.0f;
    d.pitch = 12.0f;
    d.time_ms = 250.0f;
    d.clean = 100.0f;
    d.vol = 70.0f;
    d.pitch_step = 1u;

    update_pitch_target(d);
    update_time_target(d);
    compute_biquad_lpf(4000.0f, d.fb_b0, d.fb_b1, d.fb_b2, d.fb_a1, d.fb_a2);
    compute_biquad_lpf(600.0f, d.sc_b0, d.sc_b1, d.sc_b2, d.sc_a1, d.sc_a2);
    dsp_reset(d);
}

void dsp_reset(Dsp &d)
{
    d.bypass_fade = (d.bypass != 0u) ? 0.0f : 1.0f;
    d.bypass_cleared = (d.bypass != 0u);
    d.smooth_delay_samples = d.target_delay_samples;
    d.smooth_semitones = d.target_semitones;
    d.smooth_fb = clampf(d.feedback, 0.0f, 110.0f) * 0.01f;
    d.smooth_clean = clampf(d.clean, 0.0f, 100.0f) * 0.01f;
    d.smooth_vol = clampf(d.vol, 0.0f, 100.0f) * 0.01f;

    clear_audio_history(d);
}

void dsp_param(Dsp &d, uint32_t index, float value)
{
    switch (index) {
    case P_BYPASS:
        d.bypass = (value >= 0.5f) ? 1u : 0u;
        break;
    case P_FEEDBACK:
        d.feedback = clampf(value, 0.0f, 110.0f);
        break;
    case P_PITCH:
        d.pitch = clampf(value, -12.0f, 12.0f);
        update_pitch_target(d);
        break;
    case P_TIME:
        d.time_ms = clampf(value, 10.0f, 450.0f);
        update_time_target(d);
        break;
    case P_CLEAN:
        d.clean = clampf(value, 0.0f, 100.0f);
        break;
    case P_VOL:
        d.vol = clampf(value, 0.0f, 100.0f);
        break;
    case P_PITCH_STEP:
        d.pitch_step = (value >= 0.5f) ? 1u : 0u;
        update_pitch_target(d);
        break;
    default:
        break;
    }
}

void dsp_process(Dsp &d, const float *in, float *out, uint32_t frames)
{
    const float target_fb = clampf(d.feedback, 0.0f, 110.0f) * 0.01f;
    const float target_clean = clampf(d.clean, 0.0f, 100.0f) * 0.01f;
    const float target_vol = clampf(d.vol, 0.0f, 100.0f) * 0.01f;

    for (uint32_t i = 0u; i < frames; ++i) {
        const float x = clampf(in[i], -8.0f, 8.0f);

        // Smooth bypass crossfade (4 ms)
        if (d.bypass != 0u) {
            d.bypass_fade -= kBypassFadeStep;
            if (d.bypass_fade < 0.0f) {
                d.bypass_fade = 0.0f;
            }
        } else {
            d.bypass_fade += kBypassFadeStep;
            if (d.bypass_fade > 1.0f) {
                d.bypass_fade = 1.0f;
            }
            d.bypass_cleared = false;
        }

        // Smooth all continuous parameters (no zipper noise)
        d.smooth_delay_samples += kDelaySmoothAlpha * (d.target_delay_samples - d.smooth_delay_samples);
        d.smooth_semitones += kPitchSmoothAlpha * (d.target_semitones - d.smooth_semitones);
        d.smooth_fb += kGainSmoothAlpha * (target_fb - d.smooth_fb);
        d.smooth_clean += kGainSmoothAlpha * (target_clean - d.smooth_clean);
        d.smooth_vol += kGainSmoothAlpha * (target_vol - d.smooth_vol);

        if (d.bypass != 0u && d.bypass_fade <= 0.0f) {
            if (!d.bypass_cleared) {
                clear_audio_history(d);
                d.bypass_cleared = true;
            }
            out[i] = x;
            continue;
        }

        // 1. Read delayed signal from 16-bit delay line, then write input + feedback
        const float delayed_sig = read_delay_line_linear(d);
        const float active_input = (d.bypass == 0u) ? x : 0.0f;
        write_delay_line(d, active_input + d.fb_sample);

        // 2. Sidechain pitch tracker on the signal entering the pitch shifter
        const float d_inst = delayed_sig * delayed_sig;
        d.env_fast += 0.05f * (d_inst - d.env_fast);
        d.env_slow += 0.0008f * (d_inst - d.env_slow);
        if (d.attack_hold > 0u) {
            --d.attack_hold;
        } else if (d.last_period_12k > 0.0f && d.env_fast > d.env_slow * 6.0f && d.env_fast > 1.0e-4f) {
            d.attack_hold = kAttackHoldSamples;
        }

        const float y_sc = d.sc_b0 * delayed_sig + d.sc_z1;
        d.sc_z1 = flush_denormal(d.sc_b1 * delayed_sig - d.sc_a1 * y_sc + d.sc_z2);
        d.sc_z2 = flush_denormal(d.sc_b2 * delayed_sig - d.sc_a2 * y_sc);

        d.yin_ds_acc += y_sc;
        if (++d.yin_ds_cnt >= 4u) {
            d.yin_ds_cnt = 0u;
            d.yin_buf[d.yin_write] = d.yin_ds_acc * 0.25f;
            d.yin_ds_acc = 0.0f;
            d.yin_write = (d.yin_write + 1u) & Dsp::kYinBufMask;
        }
        d.block_energy += d_inst;
        ++d.energy_cnt;
        step_yin_incremental(d);

        // 3. PSOLA / Dual-Tap pitch shifter inside feedback loop
        d.pitch_buf[d.pitch_write] = delayed_sig;

        const float ratio = clampf(resona_exp2f(d.smooth_semitones / 12.0f), 0.5f, 2.0f);
        if (!d.xf_active) {
            const float diff = d.target_win - d.win_a;
            if (resona_fabsf(diff) > d.win_a * 0.12f) {
                d.win_b = d.target_win;
                d.phi_b = d.phi_a;
                d.xf_pos = 0.0f;
                d.xf_active = true;
            } else {
                float step = diff;
                if (step > 0.005f) step = 0.005f;
                else if (step < -0.005f) step = -0.005f;
                d.win_a += step;
            }
        }

        float shifted_ps = process_dual_tap_bank(d, d.phi_a, d.win_a, ratio);
        if (d.xf_active) {
            const float wet_b = process_dual_tap_bank(d, d.phi_b, d.win_b, ratio);
            d.xf_pos += kWinXfadeStep;
            if (d.xf_pos >= 1.0f) {
                d.win_a = d.win_b;
                d.phi_a = d.phi_b;
                d.xf_pos = 0.0f;
                d.xf_active = false;
                shifted_ps = wet_b;
            } else {
                shifted_ps = (1.0f - d.xf_pos) * shifted_ps + d.xf_pos * wet_b;
            }
        }

        d.pitch_write = (d.pitch_write + 1u) & Dsp::kPitchMask;

        // Pure pass-through near 0.0 st avoids static comb tinting
        const float abs_semi = resona_fabsf(d.smooth_semitones);
        float shifted_sig = shifted_ps;
        if (abs_semi < 0.05f) {
            const float unity_blend = (0.05f - abs_semi) * 20.0f;
            shifted_sig = shifted_ps * (1.0f - unity_blend) + delayed_sig * unity_blend;
        }

        // 4. Feedback LPF (~4 kHz) + tanh soft limiter -> FEEDBACK
        const float y_lpf = d.fb_b0 * shifted_sig + d.fb_z1;
        d.fb_z1 = flush_denormal(d.fb_b1 * shifted_sig - d.fb_a1 * y_lpf + d.fb_z2);
        d.fb_z2 = flush_denormal(d.fb_b2 * shifted_sig - d.fb_a2 * y_lpf);

        const float limited = resona_tanhf(y_lpf);
        d.fb_sample = flush_denormal(d.smooth_fb * limited);

        // 5. Output mix (with smooth bypass crossfade)
        const float dry_eff = 1.0f + (d.smooth_clean - 1.0f) * d.bypass_fade;
        const float wet_eff = d.smooth_vol * d.bypass_fade;
        out[i] = clampf(dry_eff * x + wet_eff * shifted_sig, -8.0f, 8.0f);
    }
}
