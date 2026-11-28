# ITG Aurora Delay

<!--
  This README is the project's page in Creator Lab. Resona Lab uploads it with every
  release, so write it for players, not developers (developer notes go in DEVELOPING.md).
  Keep it current: when controls or behaviour change, update "How to use it" and "Controls".
  Images: put them in images/ and add a Markdown image link to a relative path such as images/screen.png.
  Comments like this one are not shown on the page.
-->

![ITG Aurora Delay screen](images/screen.png)

A dedicated Box App inspired by the classic BANANANA EFFECTS AURORA pitch-shift delay. Features a high-contrast yellow interface, direct real-time `FEEDBACK` (`0–110%`) control on the lower encoder, upper-encoder selection/editing across `PITCH`, `TIME`, `CLEAN`, `VOL`, and `STEP`, plus external MIDI CC control including expression-pedal pitch sweeping (`CC #23` / `CC #68`).

## Included audio algorithm

- **ITG Aurora Delay DSP** `0.5.0` (`org.itg.aurora-dsp`) — **must be installed** on your Resona Box alongside this Box App.

> **Important:** Install **ITG Aurora Delay DSP (`0.5.0`)** before launching ITG Aurora Delay (otherwise the footer displays `INSTALL ITG AURORA DSP`). Turning **FEEDBACK** to `100%–110%` triggers cascading self-oscillation (marked in red on the meter and status LED). Clicking (or holding) the upper encoder switches between **SELECT** (`SEL`) and **EDIT** (`EDT`) and saves settings; clicking the lower encoder toggles **BYPASS** (`ON/OFF`).

## Encoder controls

On Resona Box, **upper** refers to Encoder 1 (`SELECTOR`) and **lower** refers to Encoder 2 (`CUSTOMIZE`).

| Mode | Turn upper | Press upper | Hold upper | Turn lower | Press lower | Hold lower |
| --- | --- | --- | --- | --- | --- | --- |
| **PLAY (`SEL`)** | Move focus (`PITCH`, `TIME`, `CLEAN`, `VOL`, `STEP`) | Switch upper knob to **EDIT (`EDT`)** mode | Switch upper knob to **EDIT (`EDT`)** mode | Adjust **FEEDBACK** directly (`0–110%`) | Toggle **BYPASS** (`ACTIVE` ↔ `BYPASS`) + LED | Open **AURORA SETTINGS** menu |
| **PLAY (`EDT`)** | Edit focused parameter value | Save settings & return to **SELECT (`SEL`)** mode | Save settings & return to **SELECT (`SEL`)** mode | Adjust **FEEDBACK** directly (`0–110%`) | Toggle **BYPASS** (`ACTIVE` ↔ `BYPASS`) + LED | Open **AURORA SETTINGS** menu |
| **MENU** | — | — | — | Select row (`SAVE`, `MIDI CH`, `RESET`, `BACK`) or edit `MIDI CH` | Execute selected row / toggle `MIDI CH` edit | Return to **PLAY** |

## Parameters

| Parameter | Range | Step | Default | Description |
| --- | --- | --- | --- | --- |
| **FEEDBACK** | `0%` – `110%` | `1%` | `45%` | Delay regeneration inside pitch loop (`>= 100%` self-oscillates & climbs) |
| **PITCH** | `-12.0` – `+12.0 st` | `1.0 st` (`STEP ON`) / `0.1 st` (`CONT`) | `+12 st` | Pitch shift applied on each repeat |
| **TIME** | `10` – `450 ms` | `1 ms` (fine) / accelerated | `250 ms` | Delay time between pitch-shifted repeats |
| **CLEAN** | `0%` – `100%` | `1%` | `100%` | Dry signal output level |
| **VOL** | `0%` – `100%` | `1%` | `70%` | Wet pitch-delay output level |
| **STEP** | `ON` (`STEP`) / `OFF` (`CONT`) | Toggle | `ON` | Quantize `PITCH` to integer semitones or continuous detune/cents |

## MIDI control

Configure **MIDI CHANNEL** in **AURORA SETTINGS** (`OMNI` by default, or `CH 1`–`CH 16`):

| MIDI CC | Target | Range mapping |
| --- | --- | --- |
| **CC #20** | `CLEAN` | `0–127` → `0%–100%` |
| **CC #21** | `VOL` | `0–127` → `0%–100%` |
| **CC #22** | `TIME` | `0–127` → `10–450 ms` |
| **CC #23 / CC #68** | `PITCH` | `0–127` → `-12.0` to `+12.0 st` (center deadzone `62–66` = `0.0 st`) |

## Changes

- 0.5.1: Added custom ITG hardware boot splash logo (`itg_splash.h`).
- 0.5.0: Initial release with classic yellow UI, startup splash screen, `SEL`/`EDT` upper-knob navigation + click-to-save, direct lower-knob `FEEDBACK` + click-to-bypass, and MIDI CC expression mapping.
