#!/usr/bin/env python3
"""
Serial data plotter for LMP91000 potentiostat
Reads CSV data from Arduino SerialUSB and plots chronoamperometry or EIS results
"""

import argparse
import sys
import matplotlib.pyplot as plt
import numpy as np

try:
    import serial
    SERIAL_AVAILABLE = True
except ImportError:
    SERIAL_AVAILABLE = False
    print("Warning: pyserial not installed. Use --file mode only.", file=sys.stderr)


def parse_line(line):
    """Return numeric values for a data line, or None.

    Firmware rows are tagged: 'CA,t_ms,step,bias_idx,bias_mV,adc_mean,adc_min,adc_max,vout_V,current_uA'
    -> [bias_mV, current_uA]; 'EIS,freq_Hz,Zmag_ohm,phase_deg,...' -> [freq, |Z|, phase].
    Untagged all-numeric rows (older firmware / saved CSV) are returned as-is."""
    parts = line.strip().split(',')
    try:
        if parts[0] == 'CA':
            return [float(parts[4]), float(parts[9])]
        if parts[0] == 'EIS':
            return [float(parts[1]), float(parts[2]), float(parts[3])]
        if len(parts) >= 2:
            return [float(p) for p in parts]
    except (ValueError, IndexError):
        pass
    return None


def read_serial_data(port, baudrate=115200, timeout=30):
    """Read CSV data from serial port until measurement complete"""
    if not SERIAL_AVAILABLE:
        raise RuntimeError("pyserial is not installed. Install with: pip install pyserial")
    
    ser = serial.Serial(port, baudrate, timeout=timeout)
    print(f"Connected to {port} at {baudrate} baud")
    print("Waiting for data...")
    
    data = []
    try:
        while True:
            line = ser.readline().decode('utf-8', errors='ignore').strip()
            if line:
                print(line)
                values = parse_line(line)
                if values is not None:
                    data.append(values)

                # Check for completion messages (CA_DONE / EIS_DONE)
                if "done" in line.lower() or "complete" in line.lower() or "finished" in line.lower():
                    break
    except KeyboardInterrupt:
        print("\nInterrupted by user")
    finally:
        ser.close()
    
    return data


def read_file_data(filepath):
    """Read CSV data from file"""
    data = []
    with open(filepath, 'r') as f:
        for line in f:
            line = line.strip()
            if not line or line.startswith('#'):
                continue
            values = parse_line(line)
            if values is not None:
                data.append(values)
    return data


def plot_chronoamperometry(data):
    """Plot chronoamperometry data: voltage vs time and current vs time"""
    data = np.array(data)
    
    if data.shape[1] < 2:
        raise ValueError("Chronoamperometry data must have at least 2 columns (voltage, current)")
    
    voltage = data[:, 0]  # mV
    current = data[:, 1]  # uA
    time = np.arange(len(voltage))  # Sample index (can represent time)
    
    fig, (ax1, ax2) = plt.subplots(2, 1, figsize=(10, 8), sharex=True)
    
    # Voltage vs time
    ax1.plot(time, voltage, 'b-', linewidth=1.5)
    ax1.set_ylabel('Applied Voltage (mV)', fontsize=12)
    ax1.set_title('Chronoamperometry Measurement', fontsize=14, fontweight='bold')
    ax1.grid(True, alpha=0.3)
    
    # Current vs time
    ax2.plot(time, current, 'r-', linewidth=1.5)
    ax2.set_xlabel('Sample Index', fontsize=12)
    ax2.set_ylabel('Current (µA)', fontsize=12)
    ax2.grid(True, alpha=0.3)
    
    plt.tight_layout()
    plt.savefig('chronoamperometry_plot.png', dpi=300, bbox_inches='tight')
    print("Plot saved to chronoamperometry_plot.png")
    plt.show()


def plot_eis(data):
    """Plot EIS data: Bode plot (magnitude and phase vs frequency)"""
    data = np.array(data)
    
    if data.shape[1] < 3:
        raise ValueError("EIS data must have 3 columns (freq_Hz, Zmag_ohm, phase_deg)")
    
    freq = data[:, 0]  # Hz
    zmag = data[:, 1]  # Ohm
    phase = data[:, 2]  # degrees
    
    fig, (ax1, ax2) = plt.subplots(2, 1, figsize=(10, 8), sharex=True)
    
    # Magnitude plot
    ax1.semilogx(freq, zmag, 'bo-', linewidth=1.5, markersize=4)
    ax1.set_ylabel('|Z| (Ω)', fontsize=12)
    ax1.set_title('Electrochemical Impedance Spectroscopy (Bode Plot)', fontsize=14, fontweight='bold')
    ax1.grid(True, which='both', alpha=0.3)
    
    # Phase plot
    ax2.semilogx(freq, phase, 'ro-', linewidth=1.5, markersize=4)
    ax2.set_xlabel('Frequency (Hz)', fontsize=12)
    ax2.set_ylabel('Phase (degrees)', fontsize=12)
    ax2.grid(True, which='both', alpha=0.3)
    
    plt.tight_layout()
    plt.savefig('eis_bode_plot.png', dpi=300, bbox_inches='tight')
    print("Plot saved to eis_bode_plot.png")
    plt.show()


def main():
    parser = argparse.ArgumentParser(
        description='Plot serial data from LMP91000 potentiostat measurements'
    )
    parser.add_argument('--port', type=str, help='Serial port (e.g., /dev/ttyACM0 or COM3)')
    parser.add_argument('--mode', type=str, choices=['chrono', 'eis'], required=True,
                        help='Measurement mode: chrono (chronoamperometry) or eis (impedance)')
    parser.add_argument('--file', type=str, help='Read data from file instead of serial port')
    parser.add_argument('--baudrate', type=int, default=115200, help='Serial baudrate (default: 115200)')
    
    args = parser.parse_args()
    
    # Check arguments
    if not args.file and not args.port:
        parser.error("Either --port or --file must be specified")
    
    # Read data
    if args.file:
        print(f"Reading data from file: {args.file}")
        data = read_file_data(args.file)
    else:
        data = read_serial_data(args.port, args.baudrate)
    
    if not data:
        print("Error: No valid data received", file=sys.stderr)
        return 1
    
    print(f"Received {len(data)} data points")
    
    # Plot based on mode
    try:
        if args.mode == 'chrono':
            plot_chronoamperometry(data)
        elif args.mode == 'eis':
            plot_eis(data)
    except Exception as e:
        print(f"Error plotting data: {e}", file=sys.stderr)
        return 1
    
    return 0


if __name__ == '__main__':
    sys.exit(main())
