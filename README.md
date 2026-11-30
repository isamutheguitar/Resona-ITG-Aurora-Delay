# Resona-ITG-Aurora-Delay

<p align="left">
  <img src="box/images/cover.jpg" alt="ITG Aurora Delay Cover" width="220" />
  <img src="box/images/screen.png" alt="ITG Aurora Delay Box App" width="409" />
</p>

Feedback-loop pitch-shift delay **DSP Sound Module** and **Resona Box App** (BANANANA AURORA style) for the **LIVTRA Resona Box**.

Places a PSOLA / dual-tap pitch shifter inside the delay feedback loop alongside a ~4 kHz warming low-pass filter and `tanh` soft limiter, producing cascading octave climbs, shimmering pitch tails, and smooth tape-like self-oscillation above 100% feedback—complete with a high-contrast yellow Box UI and MIDI expression pitch control.

---

## Repository Structure

```text
Resona-ITG-Aurora-Delay/
├── dsp/       # Sound Module (org.itg.aurora-dsp v0.5.0)
├── box/       # Companion Box App (org.itg.aurora-box v0.5.1)
└── LICENSE    # GNU General Public License v3.0
```

- **DSP Sound Module (`dsp/`)**: See [`dsp/README.md`](dsp/README.md) for standalone parameter mappings (`BYPASS`, `FEEDBACK`, `PITCH`, `TIME`, `CLEAN`, `VOL`, `PITCH STEP`).
- **Box App (`box/`)**: See [`box/README.md`](box/README.md) for direct encoder controls, `SEL` / `EDT` workflow, and MIDI CC assignments (`CC #20–#23` / `CC #68`).

---

## Building from Source

Requires **LIVTRA Creator Lab (`resona-lab`)** with SDK Platform API 1 (`RBX1` target):

```powershell
# 1. Build DSP Sound Module (.rpk)
cd dsp
resona-lab build .
resona-lab pack build .

# 2. Build Companion Box App (.rpk)
cd ../box
resona-lab app build .
```

Install `org-itg-aurora-dsp.rpk` onto your Resona Box alongside `org-itg-aurora-box.rpk`.

---

## License

This project is licensed under the **GNU General Public License v3.0 (GPL-3.0)** — see [`LICENSE`](LICENSE) for the complete license text.
Built against the [Resona SDK](https://github.com/LIVTRA-Audio/resona-sdk) (GPL-3.0).
