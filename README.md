# Open-Source Low-Cost Potentiostat Firmware

Open-source, low-cost potentiostat firmware for chronoamperometry and electrochemical impedance spectroscopy (EIS) on SAMD21 + LMP91000.

[![Arduino Compile](https://github.com/OWNER/REPO/workflows/Arduino%20Compile/badge.svg)](https://github.com/OWNER/REPO/actions)

## Features

- **Chronoamperometry**: Three-step potential chronoamperometry with configurable voltages and sampling rates
- **Electrochemical Impedance Spectroscopy (EIS)**: Frequency sweep from 1 Hz to 3.5 kHz with Bode plot output (magnitude and phase)
- **Low-cost hardware**: Built on commodity Arduino-compatible SAMD21 and TI LMP91000 potentiostat AFE breakout
- **Fast ADC sampling**: SAMD21 ADC prescaler set to DIV16 for high-speed EIS measurements (10 samples per cycle)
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
| A0         | DAC output | Sine wave + DC bias generation (EIS only) |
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

The chronoamperometry sketch applies a 3-step potential sequence (default: 0 mV → 100 mV → 200 mV, 5 seconds each) and measures the resulting current at the working electrode. The LMP91000's TIA gain is set to 3.5 kΩ (index 2), and the internal zero is set to 50% Vref.

Output format: `Voltage(mV),Current(µA)`

### Electrochemical Impedance Spectroscopy (EIS)

The EIS sketch sweeps frequency logarithmically from 1 Hz to 3.5 kHz (10 points per decade). At each frequency:

1. **Sine wave generation**: The SAMD21 DAC (A0) outputs a sine wave at the target frequency with a DC bias (default: 200 mV bias + 50 mV AC amplitude)
2. **Fast ADC sampling**: The ADC prescaler is set to DIV16 for high-speed sampling (10 samples per cycle)
3. **Current measurement**: The TIA output voltage at A3 is sampled and converted to current using the configured TIA gain
4. **Impedance calculation**:
   - **Magnitude |Z|**: Calculated from the ratio of AC voltage amplitude to AC current amplitude
   - **Phase**: Calculated from the time delay between voltage and current zero crossings
5. **Output**: CSV format `freq_Hz,Zmag_ohm,phase_deg`

**Frequency limits**: The firmware has been tested up to 3.5 kHz at 10 samples per cycle. Higher frequencies may require adjustments to the sampling strategy.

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
arduino-cli compile --fqbn arduino:samd:mzero_bl --libraries lib/ chronoamperometry/
```

### Compiling and Uploading

**Using arduino-cli:**

```bash
# Install SAMD core (first time only)
arduino-cli core install arduino:samd

# Link the vendored library
ln -s $(pwd)/lib/LMP91000 ~/Arduino/libraries/LMP91000

# Compile chronoamperometry
arduino-cli compile --fqbn arduino:samd:mzero_bl chronoamperometry/

# Compile EIS
arduino-cli compile --fqbn arduino:samd:mzero_bl eis/

# Upload (replace PORT with your device, e.g., /dev/ttyACM0 or COM3)
arduino-cli upload -p PORT --fqbn arduino:samd:mzero_bl chronoamperometry/
```

**Using Arduino IDE:**

1. Install the Arduino SAMD Boards package via Board Manager
2. Copy `lib/LMP91000` to your Arduino libraries folder
3. Open `chronoamperometry/chronoamperometry.ino` or `eis/eis.ino`
4. Select **Tools → Board → Arduino SAMD Boards → Arduino M0 Pro (Native USB Port)** (or SparkFun SAMD21 Mini if using SparkFun core)
5. Select your serial port under **Tools → Port**
6. Click **Upload**

## Serial Output Format

Both sketches output data at **115200 baud** via **SerialUSB** (native USB CDC).

**Chronoamperometry:**
```
Voltage(mV),Current(uA)
0.00,0.123
0.00,0.145
...
```

**EIS:**
```
Starting EIS sweep...
freq_Hz,Zmag_ohm,phase_deg
1.00,1234.5,-12.3
1.26,1210.2,-11.8
...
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

### Chronoamperometry

TODO: Add a photo of the hardware setup and a measured current vs. time trace.

![Hardware setup placeholder](docs/img/TODO_hardware_photo.jpg)
![Chronoamperometry trace placeholder](docs/img/TODO_chrono_trace.png)

### EIS

TODO: Add a measured Bode plot (magnitude and phase vs. frequency).

![EIS Bode plot placeholder](docs/img/TODO_eis_bode.png)

## Roadmap

Future enhancements:

- [ ] **Cyclic Voltammetry (CV)**: Triangular potential sweep
- [ ] **Square Wave Voltammetry (SWV)**: Pulsed potential technique for trace analysis
- [ ] **Wireless data logging**: Add Bluetooth module (e.g., HM-10) for remote monitoring
- [ ] **Python real-time plotting**: Web-based dashboard using Plotly or Bokeh
- [ ] **Advanced EIS analysis**: Equivalent circuit fitting and Nyquist plot support
- [ ] **Multi-channel support**: Multiplexed measurements for multiple cells

## How This Was Built

The firmware was originally written by **Andres Molina** for electrochemical sensing research. The code is based on 2019 prototypes that validated fast ADC sampling, voltage error correction, and zero-crossing phase detection for EIS on the SAMD21 platform.

The documentation, CI workflow, code cleanup, and project restructuring were done with the assistance of **Grok Build** to make the repository showcase-ready for public release.

## Bug Fixes and Improvements

The showcase-ready version includes the following bug fixes from the original code:

1. **EIS frequency sweep**: Fixed frequency range from stuck at 10 Hz to a proper logarithmic sweep (1 Hz to 3500 Hz)
2. **TIA gain comment**: Corrected chronoamperometry comment to accurately reflect 3.5 kΩ gain (not 35 kΩ)
3. **ADC resolution**: Made ADC resolution consistent at 12-bit across both sketches (SAMD21 native resolution)
4. **Code cleanup**: Removed unused includes (`MemoryFree.h`, `pgmStrToRAM.h`) and marked unused pin definitions

## License

This project is licensed under the **MIT License**. See [LICENSE](LICENSE) for details.

**Copyright (c) 2025 Andres Molina**

## Third-Party Credits

This project uses a modified version of the **LMP91000 Arduino Library** by Linnes Lab, Purdue University (MIT License). See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for full license text and attribution.

---

**Disclaimer**: This is a research/educational prototype. It is not a certified medical device or validated analytical instrument. Use at your own risk and validate results with reference methods before making decisions based on the data.
