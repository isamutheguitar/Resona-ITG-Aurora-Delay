// Copyright (C) 2026 Isamu Sam (isamutheguitar)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program. If not, see <https://www.gnu.org/licenses/>.
// app.cpp: Dedicated Box App for ITG AURORA Delay (org.itg.aurora-box).
#include <resona/effects.hpp>
#include <resona/libc.h>
#include <resona/math.h>
#include <resona/platform.h>
#include <resona/rgb.h>
#include <resona/startup_helpers.h>
#include "itg_splash.h"

namespace {

static constexpr uint32_t kStoreMagic = 0x41555231u;  // 'AUR1'
static constexpr uint16_t kStoreVersion = 1u;
static constexpr uint32_t kSplashDurationMs = 1400u;
static constexpr const char *kPackId = "org.itg.aurora-dsp";
static constexpr const char *kPackVersion = "0.5.0";

enum DspParamIndex : uint32_t {
    P_BYPASS = 0,
    P_FEEDBACK = 1,
    P_PITCH = 2,
    P_TIME = 3,
    P_CLEAN = 4,
    P_VOL = 5,
    P_PITCH_STEP = 6,
};

enum ScreenMode : uint8_t {
    SCR_SPLASH = 0,
    SCR_MAIN = 1,
    SCR_MENU = 2,
};

enum FocusItem : uint8_t {
    FOCUS_PITCH = 0,
    FOCUS_TIME = 1,
    FOCUS_CLEAN = 2,
    FOCUS_VOL = 3,
    FOCUS_STEP = 4,
    FOCUS_COUNT = 5,
};

enum MenuRow : uint8_t {
    MENU_SAVE = 0,
    MENU_MIDI_CH = 1,
    MENU_RESET = 2,
    MENU_BACK = 3,
    MENU_COUNT = 4,
};

struct AuroraStore {
    uint32_t magic;
    uint16_t version;
    uint8_t bypassed;       // 0: active, 1: bypass
    uint8_t feedback;       // 0..110 %
    int16_t pitch_tenths;   // -120..+120 (0.1 st)
    uint16_t time_ms;       // 10..450 ms
    uint8_t clean;          // 0..100 %
    uint8_t vol;            // 0..100 %
    uint8_t pitch_step;     // 0: CONT, 1: STEP
    uint8_t midi_channel;   // 0: OMNI, 1..16
    uint8_t reserved[16];
};

// Classic BANANANA AURORA Yellow high-contrast palette (RGB565)
static constexpr uint16_t COL_BG       = RESONA_RGB(248, 204, 24);
static constexpr uint16_t COL_CARD     = RESONA_RGB(255, 224, 72);
static constexpr uint16_t COL_TRACK    = RESONA_RGB(218, 174, 16);
static constexpr uint16_t COL_BLACK    = RESONA_RGB(16, 16, 14);
static constexpr uint16_t COL_DARK     = RESONA_RGB(34, 32, 24);
static constexpr uint16_t COL_INK_DIM  = RESONA_RGB(108, 84, 10);
static constexpr uint16_t COL_ORANGE   = RESONA_RGB(245, 105, 0);
static constexpr uint16_t COL_RED      = RESONA_RGB(218, 28, 22);
static constexpr uint16_t COL_GREEN    = RESONA_RGB(32, 168, 62);
static constexpr uint16_t COL_WHITE    = RESONA_RGB(252, 250, 240);
static constexpr uint16_t COL_YELLOW   = RESONA_RGB(252, 212, 34);
static constexpr uint16_t COL_MUTED    = RESONA_RGB(150, 145, 130);

struct AppState {
    const resona_platform *p;
    resona::Effects fx;
    uint32_t dsp_handle;
    bool dsp_ready;
    int dsp_error;
    uint32_t dsp_fault;

    AuroraStore store;

    ScreenMode screen;
    FocusItem focus;
    bool param_edit;  // false: SELECT focus, true: EDIT focused value
    MenuRow menu_row;
    bool menu_editing;

    uint32_t uptime_ms;
    char toast[32];
    uint32_t toast_until_ms;
};

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static int16_t snap_tenths_to_semitone(int16_t tenths)
{
    const int s = (tenths >= 0) ? ((tenths + 5) / 10) : ((tenths - 5) / 10);
    return (int16_t)(clampi(s, -12, 12) * 10);
}

static int effective_pitch_tenths(const AuroraStore &s)
{
    return s.pitch_step ? (int)snap_tenths_to_semitone(s.pitch_tenths) : (int)s.pitch_tenths;
}

static void set_toast(AppState *st, const char *msg, uint32_t duration_ms = 1300u)
{
    st->p->format(st->toast, sizeof(st->toast), "%s", msg);
    st->toast_until_ms = st->uptime_ms + duration_ms;
}

static void init_default_store(AuroraStore &s)
{
    memset(&s, 0, sizeof(s));
    s.magic = kStoreMagic;
    s.version = kStoreVersion;
    s.bypassed = 0u;
    s.feedback = 45u;
    s.pitch_tenths = 120;
    s.time_ms = 250u;
    s.clean = 100u;
    s.vol = 70u;
    s.pitch_step = 1u;
    s.midi_channel = 0u;
}

static void save_store(AppState *st)
{
    if (!st->p->app_store_write) {
        return;
    }
    const uint32_t cap = st->p->app_store_size ? st->p->app_store_size() : 0u;
    if (cap >= sizeof(AuroraStore)) {
        st->p->app_store_write(0u, &st->store, sizeof(AuroraStore));
    }
}

static void load_store(AppState *st)
{
    const uint32_t cap = st->p->app_store_size ? st->p->app_store_size() : 0u;
    if (st->p->app_store_read && cap >= sizeof(AuroraStore)) {
        if (st->p->app_store_read(0u, &st->store, sizeof(AuroraStore)) == RESONA_OK &&
            st->store.magic == kStoreMagic &&
            st->store.version == kStoreVersion) {
            st->store.bypassed = st->store.bypassed ? 1u : 0u;
            if (st->store.feedback > 110u) st->store.feedback = 45u;
            st->store.pitch_tenths = (int16_t)clampi((int)st->store.pitch_tenths, -120, 120);
            st->store.time_ms = (uint16_t)clampi((int)st->store.time_ms, 10, 450);
            if (st->store.clean > 100u) st->store.clean = 100u;
            if (st->store.vol > 100u) st->store.vol = 70u;
            st->store.pitch_step = st->store.pitch_step ? 1u : 0u;
            if (st->store.midi_channel > 16u) st->store.midi_channel = 0u;
            return;
        }
    }
    init_default_store(st->store);
    save_store(st);
}

static void update_rgb(AppState *st)
{
    if (!st->p->rgb_set) {
        return;
    }
    if (st->store.bypassed) {
        resona_rgb_config c = resona_rgb_solid(120u, 20u, 10u, 65u);
        st->p->rgb_set(&c);
    } else if (st->store.feedback >= 100u) {
        resona_rgb_config c = resona_rgb_solid(255u, 45u, 10u, 240u);
        st->p->rgb_set(&c);
    } else {
        const uint8_t bright = (uint8_t)(135u + (uint32_t)st->store.feedback);
        resona_rgb_config c = resona_rgb_solid(255u, 195u, 12u, bright);
        st->p->rgb_set(&c);
    }
}

static void sync_all_dsp_params(AppState *st)
{
    if (!st->dsp_ready) {
        return;
    }
    st->fx.param(st->dsp_handle, P_BYPASS, st->store.bypassed ? 1.0f : 0.0f);
    st->fx.param(st->dsp_handle, P_FEEDBACK, (float)st->store.feedback);
    st->fx.param(st->dsp_handle, P_PITCH, (float)st->store.pitch_tenths * 0.1f);
    st->fx.param(st->dsp_handle, P_TIME, (float)st->store.time_ms);
    st->fx.param(st->dsp_handle, P_CLEAN, (float)st->store.clean);
    st->fx.param(st->dsp_handle, P_VOL, (float)st->store.vol);
    st->fx.param(st->dsp_handle, P_PITCH_STEP, st->store.pitch_step ? 1.0f : 0.0f);
}

static void connect_dsp_pack(AppState *st)
{
    if (st->dsp_handle) {
        st->fx.clear_routes();
        st->fx.commit();
        st->fx.destroy(st->dsp_handle);
        st->dsp_handle = 0u;
    } else {
        st->dsp_error = st->fx.begin(st->p);
        if (st->dsp_error != RESONA_OK) {
            st->dsp_ready = false;
            return;
        }
    }
    st->dsp_ready = false;
    st->dsp_fault = 0u;
    st->fx.clear_error();
    st->dsp_handle = st->fx.pack(kPackId, kPackVersion);
    if (!st->dsp_handle && (st->fx.error() == RESONA_ERR_PACK_ID || st->fx.error() == RESONA_ERR_PACK_VERSION)) {
        st->fx.clear_error();
        st->dsp_handle = st->fx.pack(kPackId);
    }
    if (!st->dsp_handle) {
        st->dsp_error = st->fx.error();
        return;
    }
    st->fx.clear_routes();
    st->fx.connect(st->fx.Guitar, st->dsp_handle);
    st->fx.output(st->dsp_handle);
    st->fx.capture(st->dsp_handle);
    st->dsp_error = st->fx.commit();
    if (st->dsp_error == RESONA_OK) {
        st->fx.enable(st->dsp_handle, true);
        st->dsp_ready = true;
        sync_all_dsp_params(st);
    }
}

static void toggle_bypass(AppState *st)
{
    st->store.bypassed = st->store.bypassed ? 0u : 1u;
    if (st->dsp_ready) {
        st->fx.param(st->dsp_handle, P_BYPASS, st->store.bypassed ? 1.0f : 0.0f);
    }
    update_rgb(st);
}

static void adjust_focused_param(AppState *st, int delta)
{
    switch (st->focus) {
    case FOCUS_PITCH: {
        if (st->store.pitch_step) {
            const int16_t snapped = snap_tenths_to_semitone(st->store.pitch_tenths);
            st->store.pitch_tenths = (int16_t)clampi((int)snapped + delta * 10, -120, 120);
        } else {
            st->store.pitch_tenths = (int16_t)clampi((int)st->store.pitch_tenths + delta, -120, 120);
        }
        if (st->dsp_ready) {
            st->fx.param(st->dsp_handle, P_PITCH, (float)st->store.pitch_tenths * 0.1f);
        }
        break;
    }
    case FOCUS_TIME: {
        const int step = (delta > 1 || delta < -1) ? delta * 4 : delta;
        st->store.time_ms = (uint16_t)clampi((int)st->store.time_ms + step, 10, 450);
        if (st->dsp_ready) {
            st->fx.param(st->dsp_handle, P_TIME, (float)st->store.time_ms);
        }
        break;
    }
    case FOCUS_CLEAN:
        st->store.clean = (uint8_t)clampi((int)st->store.clean + delta, 0, 100);
        if (st->dsp_ready) {
            st->fx.param(st->dsp_handle, P_CLEAN, (float)st->store.clean);
        }
        break;
    case FOCUS_VOL:
        st->store.vol = (uint8_t)clampi((int)st->store.vol + delta, 0, 100);
        if (st->dsp_ready) {
            st->fx.param(st->dsp_handle, P_VOL, (float)st->store.vol);
        }
        break;
    case FOCUS_STEP:
        if ((delta & 1) != 0) {
            st->store.pitch_step = st->store.pitch_step ? 0u : 1u;
        } else if (delta > 0) {
            st->store.pitch_step = 1u;
        } else if (delta < 0) {
            st->store.pitch_step = 0u;
        }
        if (st->store.pitch_step) {
            st->store.pitch_tenths = snap_tenths_to_semitone(st->store.pitch_tenths);
            if (st->dsp_ready) {
                st->fx.param(st->dsp_handle, P_PITCH, (float)st->store.pitch_tenths * 0.1f);
            }
        }
        if (st->dsp_ready) {
            st->fx.param(st->dsp_handle, P_PITCH_STEP, st->store.pitch_step ? 1.0f : 0.0f);
        }
        break;
    default:
        break;
    }
}

static void handle_midi(AppState *st, const uint8_t *data, uint32_t len)
{
    if (!data || len < 3u) {
        return;
    }
    const uint8_t status = data[0];
    if ((status & 0xF0u) != 0xB0u) {
        return;
    }
    const uint8_t ch = (status & 0x0Fu) + 1u;
    if (st->store.midi_channel != 0u && st->store.midi_channel != ch) {
        return;
    }

    const uint8_t cc = data[1] & 0x7Fu;
    const uint8_t val = data[2] & 0x7Fu;
    switch (cc) {
    case 20u:
        st->store.clean = (uint8_t)((val * 100u + 63u) / 127u);
        if (st->dsp_ready) {
            st->fx.param(st->dsp_handle, P_CLEAN, (float)st->store.clean);
        }
        break;
    case 21u:
        st->store.vol = (uint8_t)((val * 100u + 63u) / 127u);
        if (st->dsp_ready) {
            st->fx.param(st->dsp_handle, P_VOL, (float)st->store.vol);
        }
        break;
    case 22u:
        st->store.time_ms = (uint16_t)(10u + (val * 440u + 63u) / 127u);
        if (st->dsp_ready) {
            st->fx.param(st->dsp_handle, P_TIME, (float)st->store.time_ms);
        }
        break;
    case 23u:
    case 68u: {
        // Center deadzone around 64 (62..66 -> 0.0 st)
        float semi = 0.0f;
        if (val < 62u) {
            semi = -12.0f * (float)(62u - val) / 62.0f;
        } else if (val > 66u) {
            semi = 12.0f * (float)(val - 66u) / 61.0f;
        }
        const int tenths = (int)(semi * 10.0f + (semi >= 0.0f ? 0.5f : -0.5f));
        st->store.pitch_tenths = (int16_t)clampi(tenths, -120, 120);
        if (st->dsp_ready) {
            st->fx.param(st->dsp_handle, P_PITCH, (float)st->store.pitch_tenths * 0.1f);
        }
        break;
    }
    default:
        break;
    }
}

static void draw_rect_outline(const resona_ui *ui, int32_t x, int32_t y, int32_t w, int32_t h, uint16_t col,
                              int32_t thickness = 1)
{
    for (int32_t t = 0; t < thickness; ++t) {
        ui->rect(ui->ctx, x + t, y + t, w - t * 2, 1, col);
        ui->rect(ui->ctx, x + t, y + h - 1 - t, w - t * 2, 1, col);
        ui->rect(ui->ctx, x + t, y + t, 1, h - t * 2, col);
        ui->rect(ui->ctx, x + w - 1 - t, y + t, 1, h - t * 2, col);
    }
}

static void draw_meter(const resona_ui *ui, int32_t x, int32_t y, const char *lbl, uint8_t lvl)
{
    ui->text(ui->ctx, x, y + 1, 1, COL_MUTED, lbl);
    const int32_t bx = x + 20;
    for (uint32_t i = 0u; i < 6u; ++i) {
        uint16_t col = COL_DARK;
        if (i < lvl) {
            col = (i >= 5u) ? COL_RED : (i >= 3u ? COL_ORANGE : COL_YELLOW);
        }
        ui->rect(ui->ctx, bx + (int32_t)i * 5, y + 1, 4, 6, col);
    }
}

static void draw_splash_screen(AppState *st, const resona_ui *ui)
{
    ui->clear(ui->ctx, COL_BG);
    draw_rect_outline(ui, 4, 4, 312, 164, COL_BLACK, 2);

    // BANANANA AURORA homage staircase motif
    const uint16_t step_cols[5] = {COL_BLACK, COL_DARK, COL_ORANGE, COL_RED, COL_BLACK};
    for (int32_t i = 0; i < 5; ++i) {
        const int32_t bh = 14 + i * 9;
        ui->rect(ui->ctx, 20 + i * 14, 72 - bh, 11, bh, step_cols[i]);
    }

    // ITG pill badge
    ui->rect(ui->ctx, 100, 22, 46, 20, COL_BLACK);
    ui->text(ui->ctx, 108, 25, 2, COL_YELLOW, "ITG");

    // Bold drop-shadow title
    ui->text(ui->ctx, 102, 50, 4, COL_ORANGE, "AURORA");
    ui->text(ui->ctx, 100, 48, 4, COL_BLACK, "AURORA");

    ui->rect(ui->ctx, 20, 88, 280, 3, COL_BLACK);
    ui->text(ui->ctx, 58, 102, 2, COL_BLACK, "PITCH SHIFT DELAY");

    // Animated boot sweep bar
    const uint32_t elapsed = st->uptime_ms;
    uint32_t prog_w = (elapsed * 260u) / kSplashDurationMs;
    if (prog_w > 260u) prog_w = 260u;
    ui->rect(ui->ctx, 30, 134, 260, 12, COL_CARD);
    draw_rect_outline(ui, 30, 134, 260, 12, COL_BLACK, 1);
    if (prog_w > 4u) {
        ui->rect(ui->ctx, 32, 136, (int32_t)(prog_w - 4u), 8, COL_RED);
    }
    ui->text(ui->ctx, 103, 152, 1, COL_INK_DIM, "CLASSIC SYNTH DELAY");
}

static void draw_main_screen(AppState *st, const resona_ui *ui)
{
    char buf[48];
    ui->clear(ui->ctx, COL_BG);

    // 1. Header bar (Y: 0..24)
    ui->rect(ui->ctx, 0, 0, 320, 24, COL_BLACK);
    ui->rect(ui->ctx, 0, 24, 320, 2, COL_ORANGE);
    ui->text(ui->ctx, 6, 5, 2, COL_YELLOW, "AURORA DELAY");

    // Bypass badge
    const bool byp = (st->store.bypassed != 0u);
    ui->rect(ui->ctx, 160, 4, 48, 16, byp ? COL_RED : COL_GREEN);
    ui->text(ui->ctx, byp ? 166 : 166, 8, 1, byp ? COL_WHITE : COL_BLACK, byp ? "BYPASS" : "ACTIVE");

    // Step / Cont badge
    const bool step_on = (st->store.pitch_step != 0u);
    ui->rect(ui->ctx, 212, 4, 38, 16, step_on ? COL_ORANGE : COL_CARD);
    ui->text(ui->ctx, 219, 8, 1, COL_BLACK, step_on ? "STEP" : "CONT");

    // Mini IN / OUT meters
    uint8_t in_m = 0u, out_m = 0u, cpu_m = 0u;
    if (st->p->meters) {
        st->p->meters(&in_m, &out_m, &cpu_m);
    }
    draw_meter(ui, 260, 3, "IN", (uint8_t)((in_m * 6u) / 9u));
    draw_meter(ui, 260, 13, "OUT", (uint8_t)((out_m * 6u) / 9u));

    // 2. Upper Main Cards (Y: 28..104)
    // Left Card: FEEDBACK (Upper Encoder direct control)
    const int32_t fb_x = 6, fb_y = 29, fb_w = 151, fb_h = 74;
    const bool fb_hot = (st->store.feedback >= 100u);
    ui->rect(ui->ctx, fb_x, fb_y, fb_w, fb_h, COL_CARD);
    draw_rect_outline(ui, fb_x, fb_y, fb_w, fb_h, fb_hot ? COL_RED : COL_BLACK, 2);

    ui->text(ui->ctx, fb_x + 7, fb_y + 5, 1, COL_INK_DIM, "FEEDBACK");
    ui->rect(ui->ctx, fb_x + 96, fb_y + 4, 48, 11, COL_BLACK);
    ui->text(ui->ctx, fb_x + 100, fb_y + 6, 1, COL_YELLOW, "LOWER");

    st->p->format(buf, sizeof(buf), "%3u%%", (unsigned)st->store.feedback);
    ui->text(ui->ctx, fb_x + 30, fb_y + 20, 3, fb_hot ? COL_RED : COL_BLACK, buf);

    // Feedback meter (0..110%, 100% self-oscillation tick)
    const int32_t fm_x = fb_x + 8, fm_y = fb_y + 51, fm_w = fb_w - 16, fm_h = 15;
    ui->rect(ui->ctx, fm_x, fm_y, fm_w, fm_h, COL_TRACK);
    draw_rect_outline(ui, fm_x, fm_y, fm_w, fm_h, COL_BLACK, 1);
    const int32_t fill_w = (int32_t)(((uint32_t)st->store.feedback * (uint32_t)(fm_w - 4)) / 110u);
    if (fill_w > 0) {
        const uint16_t bar_col = fb_hot ? COL_RED : (st->store.feedback >= 75u ? COL_ORANGE : COL_BLACK);
        ui->rect(ui->ctx, fm_x + 2, fm_y + 2, fill_w, fm_h - 4, bar_col);
    }
    const int32_t osc_x = fm_x + 2 + (int32_t)((100u * (uint32_t)(fm_w - 4)) / 110u);
    ui->rect(ui->ctx, osc_x, fm_y + 1, 2, fm_h - 2, COL_RED);

    // Right Card: PITCH
    const int32_t pt_x = 163, pt_y = 29, pt_w = 151, pt_h = 74;
    const bool pt_sel = (st->focus == FOCUS_PITCH);
    const uint16_t pt_bg = pt_sel ? COL_BLACK : COL_CARD;
    const uint16_t pt_fg = pt_sel ? COL_YELLOW : COL_BLACK;
    const uint16_t pt_sub = pt_sel ? COL_ORANGE : COL_INK_DIM;
    const uint16_t pt_border = pt_sel ? (st->param_edit ? COL_GREEN : COL_ORANGE) : COL_BLACK;
    ui->rect(ui->ctx, pt_x, pt_y, pt_w, pt_h, pt_bg);
    draw_rect_outline(ui, pt_x, pt_y, pt_w, pt_h, pt_border, 2);

    ui->text(ui->ctx, pt_x + 7, pt_y + 5, 1, pt_sub, "PITCH");
    ui->text(ui->ctx, pt_x + 114, pt_y + 5, 1, pt_sub, step_on ? "STEP" : "CONT");

    const int eff_t = effective_pitch_tenths(st->store);
    const int abs_t = eff_t < 0 ? -eff_t : eff_t;
    const char *sign = (eff_t > 0) ? "+" : (eff_t < 0 ? "-" : " ");
    if (step_on) {
        st->p->format(buf, sizeof(buf), "%s%d st", sign, abs_t / 10);
        ui->text(ui->ctx, pt_x + 18, pt_y + 22, 3, pt_fg, buf);
    } else {
        st->p->format(buf, sizeof(buf), "%s%d.%d", sign, abs_t / 10, abs_t % 10);
        ui->text(ui->ctx, pt_x + 14, pt_y + 22, 3, pt_fg, buf);
        ui->text(ui->ctx, pt_x + 124, pt_y + 34, 1, pt_sub, "st");
    }

    // Bipolar Pitch bar (-12 .. 0 .. +12)
    const int32_t pm_x = pt_x + 8, pm_y = pt_y + 54, pm_w = pt_w - 16, pm_h = 12;
    ui->rect(ui->ctx, pm_x, pm_y, pm_w, pm_h, pt_sel ? COL_DARK : COL_TRACK);
    draw_rect_outline(ui, pm_x, pm_y, pm_w, pm_h, pt_sel ? COL_MUTED : COL_BLACK, 1);
    const int32_t pm_mid = pm_x + pm_w / 2;
    ui->rect(ui->ctx, pm_mid, pm_y + 1, 1, pm_h - 2, pt_fg);
    const int32_t span = (eff_t * ((pm_w - 6) / 2)) / 120;
    if (span > 0) {
        ui->rect(ui->ctx, pm_mid + 1, pm_y + 2, span, pm_h - 4, COL_ORANGE);
    } else if (span < 0) {
        ui->rect(ui->ctx, pm_mid + span, pm_y + 2, -span, pm_h - 4, COL_RED);
    }

    // 3. Lower Parameter Bar (Y: 108..150): TIME, CLEAN, VOL, STEP
    const char *labels[4] = {"TIME", "CLEAN", "VOL", "STEP"};
    char vals[4][12];
    st->p->format(vals[0], sizeof(vals[0]), "%ums", (unsigned)st->store.time_ms);
    st->p->format(vals[1], sizeof(vals[1]), "%u%%", (unsigned)st->store.clean);
    st->p->format(vals[2], sizeof(vals[2]), "%u%%", (unsigned)st->store.vol);
    st->p->format(vals[3], sizeof(vals[3]), "%s", step_on ? "ON" : "OFF");

    for (uint32_t i = 0u; i < 4u; ++i) {
        const FocusItem f = (FocusItem)(FOCUS_TIME + i);
        const bool sel = (st->focus == f);
        const int32_t bx = 6 + (int32_t)i * 78;
        const int32_t by = 108;
        const int32_t bw = 74;
        const int32_t bh = 42;
        const uint16_t bg = sel ? COL_BLACK : COL_CARD;
        const uint16_t fg = sel ? COL_YELLOW : COL_BLACK;
        const uint16_t lbl_col = sel ? COL_ORANGE : COL_INK_DIM;
        const uint16_t brd = sel ? (st->param_edit ? COL_GREEN : COL_ORANGE) : COL_BLACK;

        ui->rect(ui->ctx, bx, by, bw, bh, bg);
        draw_rect_outline(ui, bx, by, bw, bh, brd, 2);
        ui->text(ui->ctx, bx + 6, by + 5, 1, lbl_col, labels[i]);
        ui->text(ui->ctx, bx + 6, by + 20, 2, fg, vals[i]);
    }

    // 4. Footer bar (Y: 154..172)
    ui->rect(ui->ctx, 0, 154, 320, 18, COL_BLACK);
    if (!st->dsp_ready && st->dsp_error != RESONA_ERR_UNSUPPORTED) {
        ui->rect(ui->ctx, 2, 155, 316, 16, COL_RED);
        if (st->dsp_error == RESONA_ERR_PACK_AMBIGUOUS) {
            ui->text(ui->ctx, 50, 159, 1, COL_WHITE, "DUPLICATE DSP! DELETE OLD PACK");
        } else if (st->dsp_error == RESONA_ERR_PACK_VERSION) {
            ui->text(ui->ctx, 58, 159, 1, COL_WHITE, "UPDATE ITG AURORA DSP TO 0.5.0");
        } else if (st->dsp_error == RESONA_ERR_PACK_ID) {
            ui->text(ui->ctx, 82, 159, 1, COL_WHITE, "INSTALL ITG AURORA DSP");
        } else {
            st->p->format(buf, sizeof(buf), "DSP ERR: %d", st->dsp_error);
            ui->text(ui->ctx, 112, 159, 1, COL_WHITE, buf);
        }
    } else if (st->dsp_fault != 0u) {
        ui->rect(ui->ctx, 2, 155, 316, 16, COL_RED);
        st->p->format(buf, sizeof(buf), "DSP FAULT: %u", (unsigned)st->dsp_fault);
        ui->text(ui->ctx, 102, 159, 1, COL_WHITE, buf);
    } else if (st->uptime_ms < st->toast_until_ms) {
        ui->text(ui->ctx, 8, 159, 1, COL_GREEN, st->toast);
    } else {
        ui->text(ui->ctx, 6, 159, 1, COL_MUTED, "U:VAL/SAV  L:FB/BYP  HLD-L:MENU");
        ui->rect(ui->ctx, 266, 156, 48, 14, st->param_edit ? COL_GREEN : COL_ORANGE);
        ui->text(ui->ctx, 276, 159, 1, COL_BLACK, st->param_edit ? "EDIT" : "SEL");
    }
}

static void draw_menu_screen(AppState *st, const resona_ui *ui)
{
    char buf[24];
    ui->clear(ui->ctx, COL_BG);
    ui->rect(ui->ctx, 0, 0, 320, 26, COL_BLACK);
    ui->rect(ui->ctx, 0, 26, 320, 2, COL_ORANGE);
    ui->text(ui->ctx, 10, 6, 2, COL_YELLOW, "AURORA SETTINGS");

    const char *labels[MENU_COUNT] = {
        "SAVE SETTINGS",
        "MIDI CHANNEL",
        "RESET TO DEFAULTS",
        "BACK TO PLAY",
    };

    for (uint32_t i = 0u; i < MENU_COUNT; ++i) {
        const int32_t y = 36 + (int32_t)i * 29;
        const bool sel = ((uint32_t)st->menu_row == i);
        const uint16_t bg = sel ? COL_BLACK : COL_CARD;
        const uint16_t fg = sel ? COL_YELLOW : COL_BLACK;
        const uint16_t brd = sel ? (st->menu_editing ? COL_GREEN : COL_ORANGE) : COL_BLACK;
        ui->rect(ui->ctx, 16, y, 288, 24, bg);
        draw_rect_outline(ui, 16, y, 288, 24, brd, 2);
        ui->text(ui->ctx, 28, y + 8, 1, fg, labels[i]);

        if (i == MENU_MIDI_CH) {
            if (st->store.midi_channel == 0u) {
                st->p->format(buf, sizeof(buf), "OMNI");
            } else {
                st->p->format(buf, sizeof(buf), "CH %u", (unsigned)st->store.midi_channel);
            }
            ui->text(ui->ctx, 244, y + 8, 1, sel ? (st->menu_editing ? COL_GREEN : COL_ORANGE) : COL_BLACK, buf);
        }
    }

    ui->rect(ui->ctx, 0, 154, 320, 18, COL_BLACK);
    ui->text(ui->ctx, 8, 159, 1, COL_MUTED, "LOWER: SELECT / CLICK / HOLD BACK");
}

static int app_init(void *state, const resona_platform *p)
{
    AppState *st = static_cast<AppState *>(state);
    memset(st, 0, sizeof(*st));
    st->p = p;
    const int splash = resona_startup_splash_apply(p, kItgSplash, sizeof kItgSplash);
    if (splash < 0 && splash != RESONA_ERR_UNSUPPORTED && p && p->log) {
        p->log("ITG Splash: boot animation could not be saved");
    }
    st->screen = SCR_SPLASH;

    load_store(st);
    if (p->input_config) {
        p->input_config(RESONA_INPUT_SELECTOR, 0u);
        p->input_config(RESONA_INPUT_CUSTOMIZE, 0u);
    }
    connect_dsp_pack(st);
    update_rgb(st);
    return RESONA_OK;
}

static void handle_selector_event(AppState *st, const resona_event &ev)
{
    if (st->screen != SCR_MAIN) {
        return;
    }
    if (ev.kind == RESONA_EVENT_TURN) {
        if (st->param_edit) {
            adjust_focused_param(st, ev.value);
        } else {
            int next = ((int)st->focus + ev.value) % (int)FOCUS_COUNT;
            if (next < 0) next += (int)FOCUS_COUNT;
            st->focus = (FocusItem)next;
        }
    } else if (ev.kind == RESONA_EVENT_CLICK || ev.kind == RESONA_EVENT_LONG) {
        st->param_edit = !st->param_edit;
        if (!st->param_edit) {
            save_store(st);
            set_toast(st, "SAVED", 800u);
        }
    }
}

static void handle_customize_event(AppState *st, const resona_event &ev)
{
    if (st->screen == SCR_MAIN) {
        if (ev.kind == RESONA_EVENT_TURN) {
            st->store.feedback = (uint8_t)clampi((int)st->store.feedback + ev.value, 0, 110);
            if (st->dsp_ready) {
                st->fx.param(st->dsp_handle, P_FEEDBACK, (float)st->store.feedback);
            }
            update_rgb(st);
        } else if (ev.kind == RESONA_EVENT_CLICK) {
            toggle_bypass(st);
            set_toast(st, st->store.bypassed ? "BYPASS ON" : "EFFECT ACTIVE", 900u);
        } else if (ev.kind == RESONA_EVENT_LONG) {
            st->screen = SCR_MENU;
            st->menu_row = MENU_SAVE;
            st->menu_editing = false;
        }
    } else if (st->screen == SCR_MENU) {
        if (ev.kind == RESONA_EVENT_TURN) {
            if (st->menu_editing && st->menu_row == MENU_MIDI_CH) {
                int next = ((int)st->store.midi_channel + ev.value) % 17;
                if (next < 0) next += 17;
                st->store.midi_channel = (uint8_t)next;
                save_store(st);
            } else {
                int next = ((int)st->menu_row + ev.value) % (int)MENU_COUNT;
                if (next < 0) next += (int)MENU_COUNT;
                st->menu_row = (MenuRow)next;
            }
        } else if (ev.kind == RESONA_EVENT_CLICK) {
            if (st->menu_row == MENU_SAVE) {
                save_store(st);
                set_toast(st, "SETTINGS SAVED");
                st->screen = SCR_MAIN;
            } else if (st->menu_row == MENU_MIDI_CH) {
                st->menu_editing = !st->menu_editing;
            } else if (st->menu_row == MENU_RESET) {
                init_default_store(st->store);
                save_store(st);
                sync_all_dsp_params(st);
                update_rgb(st);
                set_toast(st, "RESET TO DEFAULT");
                st->screen = SCR_MAIN;
            } else {
                st->screen = SCR_MAIN;
            }
        } else if (ev.kind == RESONA_EVENT_LONG) {
            st->menu_editing = false;
            st->screen = SCR_MAIN;
        }
    }
}

static void app_event(void *state, const resona_app_event *e)
{
    AppState *st = static_cast<AppState *>(state);

    if (st->screen == SCR_SPLASH && (e->kind == RESONA_APP_EV_INPUT || e->kind == RESONA_APP_EV_MIDI)) {
        st->screen = SCR_MAIN;
        if (e->kind == RESONA_APP_EV_INPUT) {
            return;
        }
    }

    switch (e->kind) {
    case RESONA_APP_EV_INPUT:
        if (e->u.input.input == RESONA_INPUT_SELECTOR) {
            handle_selector_event(st, e->u.input);
        } else if (e->u.input.input == RESONA_INPUT_CUSTOMIZE) {
            handle_customize_event(st, e->u.input);
        }
        break;

    case RESONA_APP_EV_MIDI:
        handle_midi(st, e->u.midi.data, e->u.midi.len);
        break;

    case RESONA_APP_EV_CHANGED:
        if (e->u.changed.what == RESONA_CHANGED_MODELS) {
            connect_dsp_pack(st);
        }
        break;

    case RESONA_APP_EV_AUDIO:
        if (st->dsp_ready) {
            sync_all_dsp_params(st);
        }
        break;

    default:
        break;
    }
}

static void app_frame(void *state, uint32_t ms)
{
    AppState *st = static_cast<AppState *>(state);
    st->uptime_ms += ms;

    if (st->screen == SCR_SPLASH && st->uptime_ms >= kSplashDurationMs) {
        st->screen = SCR_MAIN;
    }

    if (st->dsp_ready) {
        resona_effect_info info;
        if (st->fx.info(st->dsp_handle, &info) == RESONA_OK) {
            st->dsp_fault = info.fault;
        }
        if (st->dsp_fault == 0u) {
            resona_effects_status eff_st;
            if (st->fx.status(&eff_st) == RESONA_OK && eff_st.faults != 0u) {
                st->dsp_fault = eff_st.faults;
            }
        }
    }

    resona_ui *ui = st->p->screen_begin(nullptr, nullptr);
    if (!ui) {
        return;
    }

    if (st->screen == SCR_SPLASH) {
        draw_splash_screen(st, ui);
    } else if (st->screen == SCR_MAIN) {
        draw_main_screen(st, ui);
    } else {
        draw_menu_screen(st, ui);
    }
    st->p->screen_present(0, 0, 320, 172);
}

const resona_app kApp = {
    RESONA_PLATFORM_VERSION,
    sizeof(resona_app),
    RESONA_APP_ID,
    RESONA_APP_NAME,
    RESONA_APP_VERSION,
    sizeof(AppState),
    16384u,
    app_init,
    app_event,
    app_frame,
};

}  // namespace

extern "C" RESONA_EXPORT const resona_app *resona_app_get(void)
{
    return &kApp;
}
