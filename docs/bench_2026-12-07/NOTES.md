# Bench notes: LMP91000 + SAMD21 breakout, 2026-12-07

**Board:** `arduino:samd:arduino_zero_native` (the application starts at 0x2000, so do not use `mzero_bl`).
**Dummy cell:** CE and RE shorted, R ∥ 0.9 µF to WE. Nominal R ≈ 10 kΩ, τ = 9 ms, RC corner 17.7 Hz.
**Branch:** `fix/ca-eis-bench`.

## Files

| File | Content |
|---|---|
| `ca_serial_log.csv` | Raw SerialUSB log of the CA run (host timestamp in column 1) |
| `ca_trace.csv` | CA rows: `t_ms,step,bias_idx,bias_mV,adc_mean,adc_min,adc_max,vout_V,current_uA` |
| `ca_steps.csv` | Per-step means, expected current, error and inferred R |
| `eis_serial_log.csv` | Raw SerialUSB log of the EIS sweeps, including `RAW` sample dumps (sweep 1 = ±300 mV VREF, 1–400 Hz; sweep 2 = ±50 mV VREF, 500–2000 Hz) |
| `eis.csv` | EIS result rows of both sweeps |
| `analyze_final.py` | Reproduces the numbers below and the plots in `docs/img/` (needs numpy, scipy, matplotlib). It rewrites `docs/img/*.png`, and the files can differ byte-wise between matplotlib versions |
| `bench_run.py` | macOS bench runner (flashes prebuilt bins from `~/lmp_bench/results_2026-12-07/bin_*` and captures serial). Diagnostic tool, not needed to build |

## Settings used

- **CA:** internal VREF 3.3 V, TIA 14 kΩ, RLoad 10 Ω, INT_Z 50 %, 3-lead. Steps 0, +33, +132, +396, +792, 0, −132, −396, −792, 0 mV, 3 s each, 100 ms sampling. Zero-bias offset subtracted from the first 0 mV period.
- **EIS:** external VREF from A0 = 2.4 V + 0.30 V·sin, ±24 % bias (72 mV pk at the cell), TIA 3.5 kΩ, RLoad 10 Ω (subtracted from Re(Z)), INT_Z 50 %. Sweep 1–400 Hz at 10 points/decade, 5 cycles/point, ±bias two-pass + least-squares sine fit. Second sweep 501–2000 Hz with ±50 mV VREF AC.

## Results

- **CA:** linear fit I vs V → R_cell = 9.90 kΩ (−1.0 % vs 10 kΩ nominal). Per-step error vs V/(10 kΩ + 10 Ω): +0.1 % (33 mV), +0.6 % (±132 mV), +0.9 % (±396 mV), +1.1 % / +1.0 % (±792 mV). Noise ≈ 15–20 nA rms at ≥132 mV.
- **EIS:** R∥C fit over 1–160 Hz → R = 9.73 kΩ, C = 0.890 µF, f_c = 18.4 Hz (nominal 17.7 Hz). From 1 to 160 Hz: within about 3 % in |Z| and 3° in phase of the 10 kΩ ∥ 0.9 µF model. Above ~200 Hz there is an extra phase lag from the VREF-path low-pass (−4.4° at 200 Hz, −8.2° at 400 Hz). Above 500 Hz (sweep 2) the cell excitation is only ~0.7–3 mV and the results are not credible.

## Known limitations

1. Fast ripple of ~±1–2 µA at low bias (0 mV in the 14 kΩ run; 0–66 mV in an earlier 120 kΩ run, gone at 132 mV). Averages are unaffected; cause not confirmed.
2. Scale error grows with bias: +0.1 % → +1.1 % from 33 to 792 mV.
3. EIS above ~200 Hz limited by the VREF-path low-pass.
