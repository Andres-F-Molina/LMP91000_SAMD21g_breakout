/*
 * eis.ino - Electrochemical Impedance Spectroscopy with the LMP91000 on ATSAMD21
 *
 * Excitation: the SAMD21 DAC (A0) drives the LMP91000 VREF pin, so the sketch selects
 * the EXTERNAL reference (setExtRefSource). The cell bias is a fixed fraction of VREF
 * (bias index, e.g. 2% or 4%), so a sine on VREF gives a sine on the cell:
 *     Vcell(t) = bias% * VREF(t)
 * while the TIA output is    Vout(t) = zero% * VREF(t) + G * I(t).
 *
 * Measurement per frequency (two passes, identical DAC waveform and timing, bias of
 * opposite sign, b = bias%, z = zero%):
 *   Pp = z*VREF + G*I(+b),   Pn = z*VREF - G*I(+b)      (phasors of Vout)
 *   z*VREF = (Pp+Pn)/2,      G*I = (Pp-Pn)/2,   Vcell = b*VREF
 *   Z = Vcell / I = G * (b/z) * (Pp+Pn)/(Pp-Pn)
 * The +/- pair cancels DAC gain error, the zero% feed-through and the DAC->ADC time
 * skew, and avoids the 0% bias state, which shows a ~+/-2 uA ripple on this board.
 * Limitation (bench 2026-12-07): the VREF path is low-pass filtered and adds a phase
 * lag above ~200 Hz (-4 deg at 200 Hz, -8 deg at 400 Hz), so the valid band is 1-160 Hz.
 * Phasors are obtained with a 3-parameter least-squares sine fit (offset, cos, sin) at
 * the known frequency using the real sample timestamps (replaces zero-crossing timing,
 * which never fired). RLOAD (10 Ohm, in series with WE) is subtracted from Re(Z).
 *
 * Amplitude: the old code produced ~3 mV at the cell. Now VREF = 2.4 V + 0.30 V*sin
 * (inside the datasheet 1.5 V..VDD range) with a 24% bias -> 72 mV pk at the cell. If the TIA output clips, the amplitude is
 * halved and the point is repeated (auto-ranging; needed above the RC corner).
 *
 * ADC: GCLK0 = 48 MHz. DIV16 -> 3 MHz exceeds the SAMD21 ADC clock limit (2.1 MHz), so
 * the fast mode uses DIV32 (1.5 MHz) with a short sampling time (LMP91000 VOUT is a
 * low-impedance op-amp output). The DAC is refreshed continuously (every loop pass),
 * not once per ADC sample, so the excitation is a smooth sine rather than a staircase.
 *
 * Serial (SerialUSB 115200): prints "READY", waits 10 s for an optional line
 *   EIS <gainCode> <zeroCode> <biasIdx> <vcenter_mV> <ampMax_mV> <f_start> <f_end> <ppd> <cycles> <raw>
 * Output: EIS,freq_Hz,Zmag_ohm,phase_deg,Zre_ohm,Zim_ohm,dac_amp_mV,cell_amp_mV,i_amp_uA,n,Ts_us,adc_min,adc_max
 *         (+ RAW,pass(p|n),freq,i,t_us,dac,adc lines when raw=1)
 */
#include <Wire.h>
#include "LMP91000.h"

#if defined(ARDUINO_ARCH_SAMD)
  #define SerialDebugger SerialUSB
#else
  #define SerialDebugger Serial
#endif

LMP91000 pStat = LMP91000();

const uint8_t dac = A0;     // drives LMP91000 VREF
const uint8_t MENB = 5;     // LMP91000 MENB (active LOW)
const uint8_t LMP = A3;     // LMP91000 VOUT

const float opVolt_mV = 3300.0;
const uint16_t dacResolution = 1023;

// --- Defaults, sized for a 10 kOhm || 0.9 uF dummy cell (corner 17.7 Hz) ---
uint8_t  LMPgain    = 2;      // gain code 2 -> 3.5 kOhm
uint8_t  zeroCode   = 1;      // 50% of VREF (room for +/- bias)
uint8_t  biasIdx    = 13;     // +/-24% of VREF -> 72 mV pk at the cell for 300 mV on VREF
float    vCenter_mV = 2400;
float    ampMax_mV  = 300;    // DAC (VREF) amplitude: VREF 2.1..2.7 V (datasheet 1.5 V..VDD)
float    FREQ_INIT  = 1.0;
float    FREQ_END   = 500.0;    // 1 kHz rails at 300 mV; use ~50 mV VREF AC above 500 Hz
uint8_t  POINTS_PER_DECADE = 5;
uint8_t  CYCLES     = 5;
bool     dumpRaw    = true;

const double RLOAD_OHM = 10.0;       // setRLoad(0)
const uint16_t SPC_TARGET = 40;      // samples per cycle (fewer at high f)
const uint32_t TS_MIN_US  = 50;      // fastest sample period
const uint16_t MAX_SAMPLES = 400;
const uint16_t CLIP_LO = 150, CLIP_HI = 3945;   // keep TIA output >~0.12 V from the rails (linear region)

uint32_t tbuf[MAX_SAMPLES];
uint16_t ybuf[MAX_SAMPLES];
uint16_t dbuf[MAX_SAMPLES];
int16_t  sineTab[256];

struct Phasor { float re, im, off; uint16_t mn, mx; };

void initLMP(uint8_t gain) {
  pStat.setMENB(MENB);
  pStat.enable();
  delay(10);
  pStat.standby();
  pStat.disableFET();
  pStat.setGain(gain);
  pStat.setRLoad(0);          // 10 Ohm (LMP91000 datasheet, TIACN RLOAD = 00)
  pStat.setExtRefSource();    // A0 DAC drives VREF
  pStat.setIntZ(zeroCode);
  pStat.setPosBias();
  pStat.setBias(0);
  pStat.setThreeLead();
}

// Fast ADC for EIS. GCLK0 = 48 MHz: DIV16 = 3 MHz would exceed the 2.1 MHz max.
void initADC(bool fast) {
  if (fast) {
    analogRead(LMP);                                   // let the core set pin mux / MUXPOS
    ADC->CTRLA.bit.ENABLE = 0; while (ADC->STATUS.bit.SYNCBUSY);
    ADC->CTRLB.bit.PRESCALER = ADC_CTRLB_PRESCALER_DIV32_Val;   // 1.5 MHz
    ADC->SAMPCTRL.reg = 4;
    while (ADC->STATUS.bit.SYNCBUSY);
    ADC->INPUTCTRL.bit.MUXPOS = g_APinDescription[LMP].ulADCChannelNumber;
    while (ADC->STATUS.bit.SYNCBUSY);
    ADC->CTRLA.bit.ENABLE = 1; while (ADC->STATUS.bit.SYNCBUSY);
    fastRead(); // discard first conversion
  } else {
    ADC->CTRLA.bit.ENABLE = 0; while (ADC->STATUS.bit.SYNCBUSY);
    ADC->CTRLB.bit.PRESCALER = ADC_CTRLB_PRESCALER_DIV512_Val;  // core default
    ADC->SAMPCTRL.reg = 0x3f;
    while (ADC->STATUS.bit.SYNCBUSY);
  }
}

inline uint16_t fastRead() {
  ADC->SWTRIG.bit.START = 1;
  while (!ADC->INTFLAG.bit.RESRDY);
  return ADC->RESULT.reg;
}

inline void dacWrite(uint16_t code) {
  DAC->DATA.reg = code & 0x3FF;
  while (DAC->STATUS.bit.SYNCBUSY);
}

inline uint16_t mvToDac(float mv) {
  float c = mv * dacResolution / opVolt_mV;
  if (c < 0) c = 0; if (c > dacResolution) c = dacResolution;
  return (uint16_t)(c + 0.5);
}

// One pass: DAC sine on VREF at freq (float!), sample VOUT, fit phasor.
uint16_t runEIS(float freq, float amp_mV, int8_t bias, uint32_t &ts_us, Phasor &p) {
  if (bias < 0) pStat.setNegBias(); else pStat.setPosBias();
  pStat.setBias(abs(bias));
  float period_us = 1e6 / freq;
  ts_us = (uint32_t)(period_us / SPC_TARGET);
  if (ts_us < TS_MIN_US) ts_us = TS_MIN_US;
  uint16_t n = (uint16_t)(CYCLES * period_us / ts_us);
  if (n > MAX_SAMPLES) n = MAX_SAMPLES;
  // phase accumulator: idx = ((t*K) >> 40), K = f * 2^48 / 1e6 (8-bit table index)
  uint64_t K = (uint64_t)(freq * 281474976.710656);   // 2^48/1e6
  uint16_t dc = mvToDac(vCenter_mV);
  dacWrite(dc);
  delay(150);                                          // DC settle (tau = RC ~ 9 ms)
  uint32_t settle = (uint32_t)period_us;              // one extra cycle before recording
  uint32_t t0 = micros();
  uint16_t code = dc;
  // pre-cycle
  while (micros() - t0 < settle) {
    uint32_t dt = micros() - t0;
    uint8_t idx = (uint8_t)(((uint64_t)dt * K) >> 40);
    dacWrite(mvToDac(vCenter_mV + amp_mV * sineTab[idx] / 32767.0));
  }
  t0 += settle;
  // The DAC is updated as fast as the loop runs (~every 20-40 us), independent of the
  // ADC sample period, so VREF (and the cell voltage) is a quasi-continuous sine. With a
  // coarse staircase (one DAC step per ADC sample) the capacitor current flows only in
  // the step spikes, which a sample taken at the end of each step never sees, so the
  // phase was wrong at low frequency and erratic at some sample periods.
  uint16_t i = 0;
  while (i < n) {
    uint32_t t = micros();
    uint32_t dt = t - t0;
    if (dt >= (uint32_t)i * ts_us) {
      ybuf[i] = fastRead();
      tbuf[i] = dt;
      dbuf[i] = code;
      i++;
    }
    uint8_t idx = (uint8_t)(((uint64_t)(micros() - t0) * K) >> 40);
    code = mvToDac(vCenter_mV + amp_mV * sineTab[idx] / 32767.0);
    dacWrite(code);
  }
  dacWrite(dc);
  fitPhasor(freq, n, p);
  return n;
}

// 3-parameter LSQ sine fit y = a + b cos(wt) + c sin(wt); phasor = b - j c
void fitPhasor(float freq, uint16_t n, Phasor &p) {
  double S[3][3] = {{0}}, B[3] = {0};
  p.mn = 4095; p.mx = 0;
  double w = 2 * PI * freq * 1e-6;
  for (uint16_t i = 0; i < n; i++) {
    double th = w * tbuf[i];
    double v[3] = {1.0, cos(th), sin(th)};
    double y = ybuf[i] * opVolt_mV / 4095.0;
    if (ybuf[i] < p.mn) p.mn = ybuf[i]; if (ybuf[i] > p.mx) p.mx = ybuf[i];
    for (int r = 0; r < 3; r++) { B[r] += v[r] * y; for (int c = 0; c < 3; c++) S[r][c] += v[r] * v[c]; }
  }
  // Gaussian elimination
  for (int k = 0; k < 3; k++) {
    for (int r = k + 1; r < 3; r++) {
      double f = S[r][k] / S[k][k];
      for (int c = k; c < 3; c++) S[r][c] -= f * S[k][c];
      B[r] -= f * B[k];
    }
  }
  double x[3];
  for (int r = 2; r >= 0; r--) { double s = B[r]; for (int c = r + 1; c < 3; c++) s -= S[r][c] * x[c]; x[r] = s / S[r][r]; }
  p.off = x[0]; p.re = x[1]; p.im = -x[2];   // mV
}

void dumpPass(const char *tag, float freq, uint16_t n) {
  if (!dumpRaw) return;
  for (uint16_t i = 0; i < n; i++) {
    SerialDebugger.print("RAW,"); SerialDebugger.print(tag); SerialDebugger.print(",");
    SerialDebugger.print(freq, 3); SerialDebugger.print(","); SerialDebugger.print(i); SerialDebugger.print(",");
    SerialDebugger.print(tbuf[i]); SerialDebugger.print(","); SerialDebugger.print(dbuf[i]); SerialDebugger.print(",");
    SerialDebugger.println(ybuf[i]);
  }
}

void measurePoint(float freq) {
  const double G = TIA_GAIN[LMPgain - 1];    // fixed: was TIA_GAIN[LMPgain] (2x |Z| error)
  float amp = ampMax_mV;
  Phasor pp, pn; uint32_t ts; uint16_t n; bool clipped;
  while (true) {
    n = runEIS(freq, amp, -(int8_t)biasIdx, ts, pn);
    bool okn = pn.mn > CLIP_LO && pn.mx < CLIP_HI;
    if (okn || amp < 25) {
      dumpPass("n", freq, n);
      runEIS(freq, amp, biasIdx, ts, pp);
      clipped = !(okn && pp.mn > CLIP_LO && pp.mx < CLIP_HI);
      if (!clipped || amp < 25) { dumpPass("p", freq, n); break; }
    }
    amp *= 0.5;                                // auto-range on TIA clipping
  }
  // Z = G * (b/z) * (Pp+Pn)/(Pp-Pn)
  double k = G * TIA_BIAS[biasIdx] / TIA_ZERO[zeroCode];
  double sr = pp.re + pn.re, si = pp.im + pn.im;     // 2*z*VREF
  double dr = pp.re - pn.re, di = pp.im - pn.im;     // 2*G*I
  double den = dr * dr + di * di;
  double zr = k * (sr * dr + si * di) / den, zi = k * (si * dr - sr * di) / den;
  zr -= RLOAD_OHM;                               // cell impedance only
  double mag = sqrt(zr * zr + zi * zi), ph = atan2(zi, zr) * 180.0 / PI;
  double vcell = TIA_BIAS[biasIdx] / TIA_ZERO[zeroCode] * 0.5 * sqrt(sr * sr + si * si);  // mV
  double iamp = 0.5 * sqrt(den) / G * 1000.0;                                              // uA
  uint16_t mn = min(pp.mn, pn.mn), mx = max(pp.mx, pn.mx);
  SerialDebugger.print("EIS,"); SerialDebugger.print(freq, 3); SerialDebugger.print(",");
  SerialDebugger.print(mag, 2); SerialDebugger.print(","); SerialDebugger.print(ph, 2); SerialDebugger.print(",");
  SerialDebugger.print(zr, 2); SerialDebugger.print(","); SerialDebugger.print(zi, 2); SerialDebugger.print(",");
  SerialDebugger.print(amp, 1); SerialDebugger.print(","); SerialDebugger.print(vcell, 3); SerialDebugger.print(",");
  SerialDebugger.print(iamp, 4); SerialDebugger.print(","); SerialDebugger.print(n); SerialDebugger.print(",");
  SerialDebugger.print(ts); SerialDebugger.print(","); SerialDebugger.print(mn); SerialDebugger.print(",");
  SerialDebugger.print(mx); SerialDebugger.println(clipped ? ",CLIPPED" : "");
}

bool readCommand(uint32_t timeoutMs) {
  String line = ""; uint32_t t = millis();
  while (millis() - t < timeoutMs) {
    while (SerialDebugger.available()) {
      char c = SerialDebugger.read();
      if (c == '\n' || c == '\r') {
        if (line.startsWith("EIS")) {
          float v[10]; int n = 0; int pos = 3;
          while (n < 10) {
            while (pos < (int)line.length() && line[pos] == ' ') pos++;
            if (pos >= (int)line.length()) break;
            int e = line.indexOf(' ', pos); if (e < 0) e = line.length();
            v[n++] = line.substring(pos, e).toFloat(); pos = e;
          }
          if (n == 10 && v[0] >= 1 && v[0] <= 7 && v[1] >= 0 && v[1] <= 2 && v[2] >= 1 && v[2] < NUM_TIA_BIAS) {
            LMPgain = v[0]; zeroCode = v[1]; biasIdx = v[2]; vCenter_mV = v[3]; ampMax_mV = v[4];
            FREQ_INIT = v[5]; FREQ_END = v[6]; POINTS_PER_DECADE = v[7]; CYCLES = v[8]; dumpRaw = v[9] != 0;
            return true;
          }
          SerialDebugger.println("ERROR,bad EIS command");
        }
        line = "";
      } else line += c;
    }
  }
  return false;
}

void sweep() {
  initLMP(LMPgain);
  uint8_t tia = pStat.read(LMP91000_TIACN_REG), ref = pStat.read(LMP91000_REFCN_REG), mode = pStat.read(LMP91000_MODECN_REG);
  bool ok = tia == ((LMPgain << 2) | 0) && (ref & 0xE0) == (0x80 | (zeroCode << 5)) && (mode & 7) == 3;
  SerialDebugger.print("REG,TIACN=0x"); SerialDebugger.print(tia, HEX); SerialDebugger.print(",REFCN=0x");
  SerialDebugger.print(ref, HEX); SerialDebugger.print(",MODECN=0x"); SerialDebugger.print(mode, HEX);
  SerialDebugger.println(ok ? ",OK" : ",FAIL");
  if (!ok) { SerialDebugger.println("ERROR,LMP91000 register readback mismatch"); return; }
  SerialDebugger.print("CFG,gain_ohm="); SerialDebugger.print(TIA_GAIN[LMPgain - 1], 0);
  SerialDebugger.print(",zero_pct="); SerialDebugger.print(TIA_ZERO[zeroCode] * 100, 0);
  SerialDebugger.print(",bias_pct="); SerialDebugger.print(TIA_BIAS[biasIdx] * 100, 0);
  SerialDebugger.print(",vref_center_mV="); SerialDebugger.print(vCenter_mV, 0);
  SerialDebugger.print(",dac_amp_max_mV="); SerialDebugger.print(ampMax_mV, 0);
  SerialDebugger.println(",rload_ohm=10");
  initADC(true);
  SerialDebugger.println("EIS,freq_Hz,Zmag_ohm,phase_deg,Zre_ohm,Zim_ohm,dac_amp_mV,cell_amp_mV,i_amp_uA,n,Ts_us,adc_min,adc_max");
  for (uint16_t i = 0;; i++) {
    float freq = FREQ_INIT * pow(10.0, i / (float)POINTS_PER_DECADE);
    if (freq > FREQ_END * 1.0001) break;
    measurePoint(freq);
  }
  initADC(false);
  pStat.setBias(0);
  dacWrite(mvToDac(vCenter_mV));
  SerialDebugger.println("EIS_DONE");
}

void setup() {
  SerialDebugger.begin(115200);
  while (!SerialDebugger);
  analogReadResolution(12);
  analogWriteResolution(10);
  for (int i = 0; i < 256; i++) sineTab[i] = (int16_t)(32767 * sin(2 * PI * i / 256.0));
  Wire.begin();
  analogWrite(dac, mvToDac(vCenter_mV));   // VREF must be valid before selecting ext ref
  delay(50);
  SerialDebugger.println("READY");
  readCommand(10000);
  sweep();
}

void loop() {
  if (readCommand(1000)) sweep();
}
