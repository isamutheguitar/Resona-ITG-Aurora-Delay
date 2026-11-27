# ITG Aurora Delay DSP

<!--
  This README is the project's page in Creator Lab. Resona Lab uploads it with every
  release, so write it for players, not developers (developer notes go in DEVELOPING.md).
  Keep it current: when controls or behaviour change, update "How to use it" and "Controls".
  Images: put them in images/ and add a Markdown image link to a relative path such as images/screen.png.
  Comments like this one are not shown on the page.
-->

![ITG Aurora Delay DSP screen](images/screen.png)

A classic BANANANA AURORA style feedback-loop pitch-shift delay DSP engine for Resona Box. Places a PSOLA / dual-tap pitch shifter inside the delay feedback loop alongside a ~4 kHz warming LPF and `tanh` soft limiter, creating cascading octave climbs, shimmering sweeps, and smooth tape-like self-oscillation above 100% feedback.

## Companion Box App

- **ITG Aurora Delay** `0.5.0` (`org.itg.aurora-box`) — recommended yellow high-contrast Box App with direct lower-knob `FEEDBACK` control, upper-knob parameter navigation, startup splash, and external MIDI CC expression mapping.

> **Important:** Pushing **FEEDBACK** above `100%` causes continuous pitch climbing and self-oscillation (soft-limited via `tanh` to prevent digital harshness). Pitch tracking is monophonic; single-note lines track cleanly, while dense chords or heavy oscillation produce experimental wash.

## Encoder controls (standalone module UI)

When opened directly in the factory chain / standalone sound module screen (7 parameters across 2 pages: Page 1 shows `BYPASS`, `FEEDBACK`, `PITCH`, `TIME`; Page 2 shows `CLEAN`, `VOL`, `PITCH STEP`):

| Mode | Turn upper | Press upper | Hold upper | Turn lower | Press lower | Hold lower |
| --- | --- | --- | --- | --- | --- | --- |
| **MODULE** | Select knob on current page | Switch page (Page 1 ↔ Page 2) | — | Adjust selected parameter | Activate/toggle control | Reset selected parameter to default |

## Parameters

| Index | Label | Range | Default | Unit | Description |
| --- | --- | --- | --- | --- | --- |
| `0` | **BYPASS** | `0` – `1` | `0` | — | `0` = Active, `1` = Clean Bypass |
| `1` | **FEEDBACK** | `0` – `110` | `45` | `%` | Feedback amount (`> 100%` self-oscillates and climbs continuously) |
| `2` | **PITCH** | `-12.0` – `+12.0` | `+12.0` | `st` | Pitch shift per delay repeat (±1 octave) |
| `3` | **TIME** | `10` – `450` | `250` | `ms` | Delay time with smooth anti-zipper interpolation |
| `4` | **CLEAN** | `0` – `100` | `100` | `%` | Dry signal output level |
| `5` | **VOL** | `0` – `100` | `70` | `%` | Pitch-shifted delay wet output level |
| `6` | **PITCH STEP** | `0` – `1` | `1` | — | `1` = Quantized `1.0 st` steps, `0` = Continuous cents/semitones |

## Changes

- 0.5.0: Initial release (`21,760`-sample 16-bit delay line + `4,096`-sample float PSOLA buffer + feedback 4 kHz LPF + `tanh` soft limiter).
