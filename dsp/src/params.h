// params.h: parameters for ITG Aurora Delay DSP (org.itg.aurora-dsp).
#ifndef PARAMS_H
#define PARAMS_H

#include <stdint.h>

#include <resona/module.h>

enum Param : uint32_t {
    P_BYPASS = 0,
    P_FEEDBACK,
    P_PITCH,
    P_TIME,
    P_CLEAN,
    P_VOL,
    P_PITCH_STEP,
    P_COUNT,
};

// name (12 characters at most), minimum, maximum, default, unit
const resona_param kParams[P_COUNT] = {
    {"BYPASS",     0.0f,   1.0f,   0.0f, ""},
    {"FEEDBACK",   0.0f, 110.0f,  45.0f, "%"},
    {"PITCH",    -12.0f,  12.0f,  12.0f, "st"},
    {"TIME",      10.0f, 450.0f, 250.0f, "ms"},
    {"CLEAN",      0.0f, 100.0f, 100.0f, "%"},
    {"VOL",        0.0f, 100.0f,  70.0f, "%"},
    {"PITCH STEP", 0.0f,   1.0f,   1.0f, ""},
};

#endif
