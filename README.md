# Open-Source Low-Cost Potentiostat Firmware

Open-source, low-cost potentiostat firmware for chronoamperometry and electrochemical impedance spectroscopy (EIS) on SAMD21 + LMP91000.

[![Arduino Compile](https://github.com/Andres-F-Molina/LMP91000_SAMD21g_breakout/actions/workflows/arduino-compile.yml/badge.svg)](https://github.com/Andres-F-Molina/LMP91000_SAMD21g_breakout/actions/workflows/arduino-compile.yml)

## Features

- **Chronoamperometry**: Multi-step potential chronoamperometry (default 9 bipolar steps, 0…±792 mV) with configurable steps, gain and sampling rate; register readback check and rail guard
- **Electrochemical Impedance Spectroscopy (EIS)**: Logarithmic frequency sweep (default 1–500 Hz) with |Z| and phase from a least-squares sine fit
- **Low-cost hardware**: Built on commodity Arduino-compatible SAMD21 and TI LMP91000 potentiostat AFE breakout
- **Fast ADC sampling**: SAMD21 ADC prescaler DIV32 (48 MHz / 32 = 1.5 MHz, within the 2.1 MHz ADC clock limit) during EIS
- **Serial data output**: CSV format at 115200 baud via SerialUSB for easy plotting and analysis
- **Python plotting tool**: Included script for real-time data visualization

## Hardware

### Bill of Materials

- **Microcontroller**: SparkFun SAMD21 Mini Breakout (or generic ATSAMD21G18 board)
- **Potentiostat AFE**: Texas Instruments LMP91000 breakout board
- **Electrochemical cell**: 3-electrode setup (CE, RE, WE)

### Wiring / Pinout

| SAMD21 Pin | Connection | Description |
|------------|------------|-------------|
| A0         | DAC output → LMP91000 VREF | External reference / sine excitation (EIS only) |
| D5         | LMP91000 MENB | I2C enable pin (active low) |
| A3         | LMP91000 VOUT | TIA output voltage |
| SDA        | LMP91000 SDA | I2C data line |
| SCL        | LMP91000 SCL | I2C clock line |

**Electrochemical Cell Connections** (via LMP91000):
- CE (Counter Electrode)
- RE (Reference Electrode)
- WE (Working Electrode)

Connect the LMP91000 power and ground to the SAMD21 3.3V and GND pins.

## How It Works

### Chronoamperometry

The chronoamperometry sketch drives MENB (D5, active low), configures the LMP91000 and verifies the register readback, then applies a potential-step sequence (default: 0, +132, +396, +792, 0, −132, −396, −792, 0 mV, 3 s each, internal VREF = 3.3 V). Defaults: TIA gain 14 kΩ, RLoad 10 Ω, internal zero 50 % (1.65 V), 3-lead mode. The zero-current offset is measured during the first 0 mV period and subtracted. If the TIA output stays at an ADC rail the bias is returned to 0 and the run is aborted. Another sequence can be sent over serial without reflashing (see the header of `chronoamperometry.ino`, `RUN ...`).

Output format: `CA,t_ms,step,bias_idx,bias_mV,adc_mean,adc_min,adc_max,vout_V,current_uA`

### Electrochemical Impedance Spectroscopy (EIS)

The LMP91000 has no AC input, so the SAMD21 DAC (A0) drives the LMP91000 **VREF** pin (external reference selected). The cell bias is a fixed fraction of VREF, so a sine on VREF becomes a sine on the cell. Defaults: VREF = 2.4 V + 0.30 V·sin (inside the datasheet 1.5 V–VDD range), bias ±24 % (72 mV pk at the cell), TIA 3.5 kΩ, RLoad 10 Ω, internal zero 50 %, 1–500 Hz at 5 points/decade. At each frequency:

1. **Excitation**: the DAC is refreshed continuously, so VREF is a smooth sine and not a coarse staircase
2. **Two passes**, at +24 % and −24 % bias with identical timing. The internal zero (50 % of VREF) also moves with VREF, so the TIA output is `Vout = z·VREF + G·I`. The ± pair gives `z·VREF = (Pp+Pn)/2` and `G·I = (Pp−Pn)/2`, so `Z = G·(b/z)·(Pp+Pn)/(Pp−Pn)`. This cancels the zero feed-through, DAC gain error and DAC→ADC timing skew. The VREF path on this breakout is also low-pass filtered (see *Frequency limits* and *Known limitations*)
3. **Phasors** come from a 3-parameter least-squares sine fit at the known frequency, using the real sample timestamps. This replaces zero-crossing timing
4. **Auto-ranging**: if the TIA output gets near a rail, the VREF amplitude is halved and the point is repeated
5. **RLoad** (10 Ω, in series with WE) is subtracted from Re(Z)
6. **Output**: `EIS,freq_Hz,Zmag_ohm,phase_deg,Zre_ohm,Zim_ohm,dac_amp_mV,cell_amp_mV,i_amp_uA,n,Ts_us,adc_min,adc_max`

**Frequency limits**: on the reference breakout, VREF is low-pass filtered (the cell amplitude falls to about 50 % at 160 Hz). Results match a 10 kΩ ∥ 0.9 µF dummy cell within about 3 % / 3° from 1 to 160 Hz. Above about 200 Hz there is an extra phase lag (−4° at 200 Hz, −8° at 400 Hz). At 500 Hz and above, with ±50 mV VREF, the excitation at the cell is only about 1–3 mV and the results are not credible.

## Build and Flash

### Prerequisites

- Arduino IDE 1.8+ or arduino-cli
- Arduino SAMD board support: `arduino:samd` (or SparkFun SAMD core for the SparkFun board)
- Vendored LMP91000 library (included in `lib/LMP91000/`)

### Installing the Vendored Library

The repository includes a modified version of the LMP91000 library in `lib/LMP91000/`. Install it using one of these methods:

**Method 1: Manual copy**
```bash
cp -r lib/LMP91000 ~/Documents/Arduino/libraries/
```

**Method 2: arduino-cli with library path**
```bash
arduino-cli compile --fqbn arduino:samd:arduino_zero_native --libraries lib/ chronoamperometry/
```

### Compiling and Uploading

**Using arduino-cli:**

```bash
# Install SAMD core (first time only)
arduino-cli core install arduino:samd

# Link the vendored library
ln -s $(pwd)/lib/LMP91000 ~/Arduino/libraries/LMP91000

# Compile chronoamperometry
arduino-cli compile --fqbn arduino:samd:arduino_zero_native chronoamperometry/

# Compile EIS
arduino-cli compile --fqbn arduino:samd:arduino_zero_native eis/

# Upload (replace PORT with your device, e.g., /dev/ttyACM0 or COM3)
arduino-cli upload -p PORT --fqbn arduino:samd:arduino_zero_native chronoamperometry/
```

**Using Arduino IDE:**

1. Install the Arduino SAMD Boards package via Board Manager
2. Copy `lib/LMP91000` to your Arduino libraries folder
3. Open `chronoamperometry/chronoamperometry.ino` or `eis/eis.ino`
4. Select **Tools → Board → Arduino SAMD Boards → Arduino Zero (Native USB Port)** (`arduino:samd:arduino_zero_native`; the application starts at 0x2000, so do not use `mzero_bl`), or SparkFun SAMD21 Mini if using the SparkFun core
5. Select your serial port under **Tools → Port**
6. Click **Upload**

## Serial Output Format

Both sketches output data at **115200 baud** via **SerialUSB** (native USB CDC).

**Chronoamperometry:**
```
READY
CFG,gain_ohm=14000,zero_pct=50,rload_code=0,dt_ms=100,step_ms=3000
REG,TIACN=0x10,REFCN=0x30,MODECN=0x3,expected_TIACN=0x10,OK
CA,t_ms,step,bias_idx,bias_mV,adc_mean,adc_min,adc_max,vout_V,current_uA
CA,3006,1,1,33.0,2106.75,1844,2388,1.69775,3.2123
...
CA_DONE
```

**EIS:**
```
READY
REG,TIACN=0x8,REFCN=0xB0,MODECN=0x3,OK
EIS,freq_Hz,Zmag_ohm,phase_deg,Zre_ohm,Zim_ohm,dac_amp_mV,cell_amp_mV,i_amp_uA,n,Ts_us,adc_min,adc_max
EIS,1.000,9721.08,-4.17,9695.33,-706.98,300.0,71.671,7.3652,200,25000,1066,1954
...
EIS_DONE
```

Use a serial terminal (e.g., `screen`, PuTTY, Arduino Serial Monitor) or the included Python plotting tool.

## Plotting Data

A Python script is included for real-time data capture and plotting:

**Install dependencies:**
```bash
pip install -r tools/requirements.txt
```

**Plot chronoamperometry data:**
```bash
python tools/plot_serial.py --port /dev/ttyACM0 --mode chrono
```

**Plot EIS data:**
```bash
python tools/plot_serial.py --port /dev/ttyACM0 --mode eis
```

**Plot from a saved CSV file:**
```bash
python tools/plot_serial.py --file data.csv --mode eis
```

## Example Output

Measured on 2026-12-07 with the LMP91000_SAMD21g breakout and a dummy cell: CE and RE shorted, 10 kΩ ∥ 0.9 µF to WE (τ = 9 ms, corner 17.7 Hz). Raw serial logs, reduced CSVs and the analysis script are in [`docs/bench_2026-12-07/`](docs/bench_2026-12-07/).

### Chronoamperometry

Settings: internal VREF 3.3 V, TIA 14 kΩ, RLoad 10 Ω, internal zero 50 %, steps 0 / ±1 / ±4 / ±12 / ±24 % (±33…792 mV), 3 s each, 100 ms sampling.

![Chronoamperometry trace](docs/img/ca_trace.png)

| Bias (mV) | Measured I (µA) | Expected V/(10 kΩ+10 Ω) (µA) | Error |
|---|---|---|---|
| +33 | 3.300 | 3.297 | +0.1 % |
| +132 | 13.266 | 13.187 | +0.6 % |
| +396 | 39.926 | 39.560 | +0.9 % |
| +792 | 79.966 | 79.121 | +1.1 % |
| −132 | −13.268 | −13.187 | +0.6 % |
| −396 | −39.920 | −39.560 | +0.9 % |
| −792 | −79.903 | −79.121 | +1.0 % |

A linear fit of I against V gives R = 9.90 kΩ (−1.0 % from the 10 kΩ nominal). The noise is about 15–20 nA rms. The single points at each step edge are the capacitor charging spike.

### EIS

Settings: VREF = 2.4 V + 0.30 V·sin from A0, ±24 % bias (72 mV pk at the cell), TIA 3.5 kΩ, RLoad 10 Ω (subtracted), 1–400 Hz at 10 points/decade, 5 cycles per point.

![EIS Bode plot](docs/img/eis_bode.png)
![EIS Nyquist plot](docs/img/eis_nyquist.png)

From 1 to 160 Hz the data match the 10 kΩ ∥ 0.9 µF model within about 3 % in |Z| and 3° in phase. A fit over that band gives R = 9.73 kΩ, C = 0.890 µF and f_c = 18.4 Hz (nominal 17.7 Hz). Above about 200 Hz the VREF-path filtering on the breakout adds a phase lag that the method does not remove, so the hollow points are not quantitative.

> **Hardware photo:** placeholder. A photo of the breakout with the dummy cell still needs to be added (planned: `docs/img/hardware.jpg`).

## Known Limitations

Found during the bench validation on 2026-12-07 (dummy cell 10 kΩ ∥ 0.9 µF):

1. **Low-bias ripple (below ~70 mV)**: at small bias the TIA output carries a fast ripple of about ±1–2 µA, but the averaged current is still right. In the 14 kΩ run the spread within a 32-read burst is about 29 LSB (≈ ±1 µA) at 0 mV, against 6–10 LSB at |bias| ≥ 33 mV. In an earlier 120 kΩ run it was about ±1.6 µA at 0, 33 and 66 mV and disappeared at 132 mV. EIS therefore uses ±24 % bias (≈ ±576 mV DC at 2.4 V VREF; AC on VREF is ±0.30 V → ±72 mV at the cell). The cause (for example CE-amplifier stability with the 0.9 µF capacitor) has not been confirmed.
2. **Gain/scale error that grows with bias**: the CA error against V/(10 kΩ + 10 Ω) goes from +0.1 % at 33 mV to +1.1 % at 792 mV, probably from the LMP91000 bias divider or the ADC gain. The fitted CA R (9.90 kΩ) and the EIS R (9.73 kΩ) differ by about 1.8 %.
3. **EIS above ~200 Hz**: the VREF path (A0 → LMP91000 VREF) of this breakout is low-pass filtered (cell amplitude ≈ 50 % at 160 Hz). The ±bias method removes the effect on amplitude but not the extra phase lag: the phase error is −4.4° at 200 Hz and −8.2° at 400 Hz, and |Z| is 25 % low at 400 Hz. Above 500 Hz, with ±50 mV VREF AC, only about 0.7–3 mV reaches the cell and the results are not credible. Quantitative EIS is 1–160 Hz on this board.

## Roadmap

Future enhancements:

- [ ] **Cyclic Voltammetry (CV)**: Triangular potential sweep
- [ ] **Square Wave Voltammetry (SWV)**: Pulsed potential technique for trace analysis
- [ ] **Wireless data logging**: Add Bluetooth module (e.g., HM-10) for remote monitoring
- [ ] **Python real-time plotting**: Web-based dashboard using Plotly or Bokeh
- [ ] **Advanced EIS analysis**: Equivalent circuit fitting in the plotting tool (a Nyquist plot and R∥C fit are in `docs/bench_2026-12-07/analyze_final.py`)
- [ ] **Multi-channel support**: Multiplexed measurements for multiple cells

## How This Was Built

The firmware was originally written by **Andres Molina** for electrochemical sensing research. The code is based on 2019 prototypes that validated fast ADC sampling and voltage error correction for EIS on the SAMD21 platform.

The documentation, CI workflow, code cleanup, and project restructuring were done with the assistance of **Grok Build** to make the repository showcase-ready for public release.

## Bug Fixes and Improvements

The showcase-ready version includes the following bug fixes from the original code:

1. **EIS frequency sweep**: Fixed frequency range from stuck at 10 Hz to a proper logarithmic sweep (1 Hz to 3500 Hz)
2. **TIA gain comment**: Corrected chronoamperometry comment to accurately reflect 3.5 kΩ gain (not 35 kΩ)
3. **ADC resolution**: Made ADC resolution consistent at 12-bit across both sketches (SAMD21 native resolution)
4. **Code cleanup**: Removed unused includes (`MemoryFree.h`, `pgmStrToRAM.h`) and marked unused pin definitions

Bench validation fixes (2026-12-07, dummy cell 10 kΩ ∥ 0.9 µF):

5. **Chronoamperometry MENB**: `setMENB(5)` + `enable()` were never called, so every LMP91000 write was ignored. The sketch now also checks the register readback
6. **EIS external reference**: `setExtRefSource()`, because A0 drives VREF (the internal reference ignored the excitation)
7. **EIS gain index**: `TIA_GAIN[gain]` → `TIA_GAIN[gain-1]` (it doubled |Z|), also in `LMP91000::getGain()`
8. **EIS phase**: zero-crossing timing (which never fired) replaced by a least-squares sine fit and the ±bias two-pass extraction
9. **EIS frequency**: `runEIS()` now takes a `float` frequency (it was an int)
10. **ADC clock**: DIV16 (3 MHz) exceeded the SAMD21 2.1 MHz ADC clock limit; now DIV32 (1.5 MHz)
11. **EIS amplitude**: about 3 mV → 72 mV pk at the cell (VREF ±0.30 V × 24 % bias), with auto-ranging
12. **RLoad comment**: `setRLoad(0)` is 10 Ω (datasheet TIACN RLOAD = 00), not 100 Ω
13. **FQBN**: CI and docs use `arduino:samd:arduino_zero_native`

## License

This project is licensed under the **MIT License**. See [LICENSE](LICENSE) for details.

**Copyright (c) 2025 Andres Molina**

## Third-Party Credits

This project uses a modified version of the **LMP91000 Arduino Library** by Linnes Lab, Purdue University (MIT License). See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for full license text and attribution.

---

**Disclaimer**: This is a research/educational prototype. It is not a certified medical device or validated analytical instrument. Use at your own risk and validate results with reference methods before making decisions based on the data.
