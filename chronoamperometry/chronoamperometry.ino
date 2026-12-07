/*
 * chronoamperometry.ino - Potential-step chronoamperometry with the LMP91000 on ATSAMD21
 *
 * Bench-validated 2026-12-07 on the LMP91000_SAMD21g breakout with a dummy cell
 * (CE+RE shorted, 10 kOhm || 0.9 uF): see docs/bench_2026-12-07/ and the README section "Example Output".
 *
 * Fixes vs. the previous version:
 *  - MENB (D5, active LOW) is now configured with setMENB() and driven LOW; before,
 *    every I2C write was ignored and the cell was never biased.
 *  - LMP91000 register readback is printed and checked after configuration.
 *  - setRLoad(0) is 10 Ohm (LMP91000 datasheet, TIACN RLOAD = 00), not 100 Ohm.
 *  - Current zero is calibrated from the 0 mV quiet period (removes TIA/ADC offset).
 *  - Rail guard: if the TIA output stays within ~1% of 0 V or VDD for two consecutive
 *    samples (after a short blanking window: each potential step charges the cell
 *    capacitance through RLOAD, tau = (R||RLOAD)*C ~ 9 us, a spike that briefly rails
 *    the TIA at any gain), the bias is set back to 0 and the run stops instead of
 *    reporting clipped (wrong) currents.
 *
 * Serial (SerialUSB, 115200). At start the sketch prints "READY" and waits up to
 * 10 s for an optional command line, otherwise it runs the defaults below:
 *   RUN <gainCode> <zeroCode> <rloadCode> <dt_ms> <step_ms> <nSteps> <biasIdx1> ... <biasIdxN>
 *     gainCode : 1..7 -> 2.75k,3.5k,7k,14k,35k,120k,350k Ohm
 *     zeroCode : 0..2 -> internal zero 20%,50%,67% of VREF
 *     rloadCode: 0..3 -> 10,33,50,100 Ohm
 *     biasIdx  : signed index into TIA_BIAS (0,1,2,4,6,8,...,24 % of VREF); e.g. 3 = +4%, -3 = -4%
 *   VREF is the internal reference (= VDD = 3.3 V), so 1% = 33 mV.
 * Output rows:
 *   CA,t_ms,step,bias_idx,bias_mV,adc_mean,adc_min,adc_max,vout_V,current_uA
 */
#include <LMP91000.h>
#include <Wire.h>

#if defined(ARDUINO_ARCH_SAMD)
#define SerialDebugger SerialUSB
#else
#define SerialDebugger Serial
#endif

// --- System ---
const float    VDD_V = 3.3;                 // internal VREF = VDD = ADC full scale (ratiometric)
const uint8_t  ADC_BITS = 12;
const uint16_t ADC_FS = 4095;
const uint32_t SERIAL_BAUD_RATE = 115200;

// --- Pins ---
const uint8_t PIN_MENB = 5;                 // LMP91000 MENB, active LOW
const uint8_t PIN_TIA_OUTPUT = A3;          // LMP91000 VOUT

// --- Defaults (sized for a ~10 kOhm || 0.9 uF dummy cell; all steps 0..+/-24% in range) ---
// I_ss = Vbias/(R+RLOAD) = 3.30 uA per 1% bias; at 14 kOhm Vout = 1.65 V +/- 1.11 V worst case.
uint8_t  gainCode  = 4;                     // 14 kOhm
uint8_t  zeroCode  = 1;                     // internal zero 50% -> 1.65 V, symmetric for +/- bias
uint8_t  rloadCode = 0;                     // 10 Ohm
uint32_t dtMs      = 100;                   // sample period
uint32_t stepMs    = 5000;                  // duration of each potential step
const uint8_t MAX_STEPS = 16;
int8_t   steps[MAX_STEPS] = {0, 3, 7, 13, 0, -3, -7, -13, 0};   // 0,+132,+396,+792,0,-132,-396,-792,0 mV
uint8_t  nSteps    = 9;
const uint16_t OVERSAMPLE = 32;             // ADC reads averaged per reported sample
const uint16_t RAIL_LO = 41, RAIL_HI = 4054;   // ~1% of full scale
const uint32_t RAIL_BLANK_MS = 5;            // ignore the step-edge charging spike (tau = (R||RLOAD)*C ~ 9 us)
const uint32_t STEP_SETTLE_US = 1000;        // first sample >= 1 ms after a step (>100 tau)

LMP91000 pStat = LMP91000();

void configureLMP() {
  pStat.setMENB(PIN_MENB);
  pStat.enable();                           // MENB LOW -> I2C interface active
  delay(10);
  pStat.standby();
  pStat.disableFET();
  pStat.setGain(gainCode);
  pStat.setRLoad(rloadCode);                // 0 -> 10 Ohm (datasheet TIACN RLOAD=00)
  pStat.setIntRefSource();                  // VREF = VDD
  pStat.setIntZ(zeroCode);
  pStat.setBias(0);
  pStat.setPosBias();
  pStat.setThreeLead();
  delay(50);
}

bool checkRegisters() {
  uint8_t tia = pStat.read(LMP91000_TIACN_REG);
  uint8_t ref = pStat.read(LMP91000_REFCN_REG);
  uint8_t mode = pStat.read(LMP91000_MODECN_REG);
  uint8_t expTia = (gainCode << 2) | rloadCode;
  bool ok = (tia == expTia) && ((ref & 0xE0) == (zeroCode << 5)) && ((mode & 0x07) == 0x03);
  SerialDebugger.print("REG,TIACN=0x"); SerialDebugger.print(tia, HEX);
  SerialDebugger.print(",REFCN=0x");   SerialDebugger.print(ref, HEX);
  SerialDebugger.print(",MODECN=0x");  SerialDebugger.print(mode, HEX);
  SerialDebugger.print(",expected_TIACN=0x"); SerialDebugger.print(expTia, HEX);
  SerialDebugger.println(ok ? ",OK" : ",FAIL");
  return ok;
}

void readAvg(float &mean, uint16_t &mn, uint16_t &mx) {
  uint32_t s = 0; mn = ADC_FS; mx = 0;
  for (uint16_t i = 0; i < OVERSAMPLE; i++) {
    uint16_t v = pStat.getOutput(PIN_TIA_OUTPUT);
    s += v; if (v < mn) mn = v; if (v > mx) mx = v;
  }
  mean = s / (float)OVERSAMPLE;
}

void applyBias(int8_t idx) {
  if (idx < 0) pStat.setNegBias(); else pStat.setPosBias();
  pStat.setBias(abs(idx));
}

void runAmp() {
  const double gainOhm = TIA_GAIN[gainCode - 1];   // setGain(code) -> TIA_GAIN[code-1]
  SerialDebugger.print("CFG,gain_ohm="); SerialDebugger.print(gainOhm, 0);
  SerialDebugger.print(",zero_pct="); SerialDebugger.print(TIA_ZERO[zeroCode] * 100, 0);
  SerialDebugger.print(",rload_code="); SerialDebugger.print(rloadCode);
  SerialDebugger.print(",dt_ms="); SerialDebugger.print(dtMs);
  SerialDebugger.print(",step_ms="); SerialDebugger.println(stepMs);
  if (!checkRegisters()) { SerialDebugger.println("ERROR,LMP91000 register readback mismatch (check MENB/I2C)"); return; }

  float zeroV = VDD_V * TIA_ZERO[zeroCode];   // nominal; replaced by the measured quiet-period value
  float zeroAcc = 0; uint32_t zeroN = 0; bool zeroCal = false;
  SerialDebugger.println("CA,t_ms,step,bias_idx,bias_mV,adc_mean,adc_min,adc_max,vout_V,current_uA");
  uint32_t t0 = millis();
  for (uint8_t s = 0; s < nSteps; s++) {
    int8_t idx = steps[s];
    if (abs(idx) >= NUM_TIA_BIAS) { SerialDebugger.println("ERROR,bias index out of range"); break; }
    applyBias(idx);
    float biasMv = (idx < 0 ? -1 : 1) * TIA_BIAS[abs(idx)] * VDD_V * 1000.0;
    if (s > 0 && steps[s - 1] == 0 && zeroN > 0 && !zeroCal) { zeroV = zeroAcc / zeroN; zeroCal = true;
      SerialDebugger.print("ZERO,measured_V="); SerialDebugger.println(zeroV, 4); }
    delayMicroseconds(STEP_SETTLE_US);
    uint32_t ts = millis();
    bool railed = false; uint8_t railCount = 0;
    while (millis() - ts < stepMs) {
      uint32_t tn = millis();
      float m; uint16_t mn, mx; readAvg(m, mn, mx);
      float vout = m * VDD_V / ADC_FS;
      if (idx == 0 && !zeroCal && millis() - ts > stepMs / 2) { zeroAcc += vout; zeroN++; }
      float iuA = (vout - zeroV) / gainOhm * 1e6;
      SerialDebugger.print("CA,"); SerialDebugger.print(tn - t0); SerialDebugger.print(",");
      SerialDebugger.print(s); SerialDebugger.print(","); SerialDebugger.print(idx); SerialDebugger.print(",");
      SerialDebugger.print(biasMv, 1); SerialDebugger.print(","); SerialDebugger.print(m, 2); SerialDebugger.print(",");
      SerialDebugger.print(mn); SerialDebugger.print(","); SerialDebugger.print(mx); SerialDebugger.print(",");
      SerialDebugger.print(vout, 5); SerialDebugger.print(","); SerialDebugger.println(iuA, 4);
      if (millis() - ts > RAIL_BLANK_MS && (mn <= RAIL_LO || mx >= RAIL_HI)) {
        if (++railCount >= 2) { railed = true; break; }
      } else railCount = 0;
      while (millis() - tn < dtMs);
    }
    if (railed) {
      pStat.setBias(0);
      SerialDebugger.println("RAIL,TIA output at ADC limit -> bias set to 0, run aborted (lower gain or bias)");
      break;
    }
  }
  pStat.setBias(0);
}

bool readCommand(uint32_t timeoutMs) {
  String line = "";
  uint32_t t = millis();
  while (millis() - t < timeoutMs) {
    while (SerialDebugger.available()) {
      char c = SerialDebugger.read();
      if (c == '\n' || c == '\r') {
        if (line.startsWith("RUN")) {
          int v[6 + MAX_STEPS]; int n = 0; int pos = 3;
          while (n < 6 + MAX_STEPS) {
            while (pos < (int)line.length() && line[pos] == ' ') pos++;
            if (pos >= (int)line.length()) break;
            int e = line.indexOf(' ', pos); if (e < 0) e = line.length();
            v[n++] = line.substring(pos, e).toInt(); pos = e;
          }
          if (n >= 7 && v[0] >= 1 && v[0] <= 7 && v[1] >= 0 && v[1] <= 2 && v[2] >= 0 && v[2] <= 3) {
            gainCode = v[0]; zeroCode = v[1]; rloadCode = v[2]; dtMs = v[3]; stepMs = v[4];
            nSteps = min(v[5], n - 6); if (nSteps > MAX_STEPS) nSteps = MAX_STEPS;
            for (uint8_t i = 0; i < nSteps; i++) steps[i] = v[6 + i];
            return true;
          }
          SerialDebugger.println("ERROR,bad RUN command");
        }
        line = "";
      } else line += c;
    }
  }
  return false;
}

void setup() {
  SerialDebugger.begin(SERIAL_BAUD_RATE);
  while (!SerialDebugger);
  analogReadResolution(ADC_BITS);
  Wire.begin();
  SerialDebugger.println("READY");
  readCommand(10000);
  configureLMP();
  runAmp();
  SerialDebugger.println("CA_DONE");
}

void loop() {
  // Further runs without reflashing: send another RUN line.
  if (readCommand(1000)) { configureLMP(); runAmp(); SerialDebugger.println("CA_DONE"); }
}
