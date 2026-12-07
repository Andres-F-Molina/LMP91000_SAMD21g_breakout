#!/usr/bin/env python3
"""Mac-side bench runner: flash + capture CA and EIS. Usage: python3 bench_run.py ca|eis"""
import serial, glob, time, sys, subprocess, os
D = os.path.expanduser('~/lmp_bench/results_2026-12-07')
FQBN = 'arduino:samd:arduino_zero_native'
def port():
    for _ in range(40):
        ps = sorted(glob.glob('/dev/cu.usbmodem*'))
        if ps: return ps[0]
        time.sleep(0.5)
    raise SystemExit('NO PORT')
def flash(binf):
    r = subprocess.run(['arduino-cli', 'upload', '-p', port(), '--fqbn', FQBN, '-i', binf], capture_output=True, text=True)
    print(r.stdout[-600:], r.stderr[-600:]); assert r.returncode == 0, 'upload failed'
    time.sleep(3)
def session(cmds, done, out, tmo, kick=False):
    p = port(); ser = None
    for _ in range(20):
        try: ser = serial.Serial(p, 115200, timeout=1); break
        except Exception: time.sleep(0.5)
    f = open(out, 'w'); t0 = time.time(); q = list(cmds); running = False
    if kick: time.sleep(1); ser.write((q.pop(0) + '\n').encode())
    while time.time() - t0 < tmo:
        l = ser.readline().decode(errors='ignore').strip()
        if not l: continue
        f.write('%.3f,%s\n' % (time.time() - t0, l))
        if not l.startswith('RAW'): print(l)
        if l == 'READY' and q: ser.write((q.pop(0) + '\n').encode()); running = True
        elif l == done:
            if q: time.sleep(0.5); ser.write((q.pop(0) + '\n').encode())
            else: break
    f.close(); ser.close()
mode = sys.argv[1]
if mode in ('ca','all'):
    flash(D + '/bin_chronoamperometry/chronoamperometry.ino.bin')
    # A: 120k, zero 20%, 10 ohm, 100 ms, 5 s/step: 0,+33,+66,+132,0 mV
    # B: 35k, zero 50%, 0,+132,+198,-132,-198,0 mV (polarity + linearity check)
    session(['RUN 4 1 0 100 3000 10 0 1 3 7 13 0 -3 -7 -13 0'], 'CA_DONE', D + '/ca_ee.csv', 120)
if mode in ('eis','all'):
    flash(D + '/bin_eis/eis.ino.bin')
    session(['EIS 2 1 13 2400 300 1 500 5 5 1', 'EIS 2 1 13 2400 50 501 2000 5 5 1'], 'EIS_DONE', D + '/eis_ee.csv', 600)
if mode == 'eis_rep':   # board already running eis.ino; repeatability at 10 points/decade
    session(['EIS 2 1 13 2400 300 1 500 10 5 1', 'EIS 2 1 13 2400 300 1 500 10 5 1'], 'EIS_DONE', D + '/eis_ee_rep.csv', 900, kick=True)
if mode == 'eis_v2':    # smooth-DAC firmware: main sweep 1-500 Hz @ 10 ppd, then 0.05 V VREF AC 500-2000 Hz
    flash(D + '/bin_eis/eis.ino.bin')
    session(['EIS 2 1 13 2400 300 1 500 10 5 1', 'EIS 2 1 13 2400 50 501 2000 5 5 1'], 'EIS_DONE', D + '/eis_v2.csv', 900)
