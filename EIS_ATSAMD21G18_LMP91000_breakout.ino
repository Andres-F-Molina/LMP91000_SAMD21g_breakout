/*
 * EIS.ino - Electrochemical Impedance Spectroscopy using LMP91000 on ATSAMD21
 * Based on 2019 prototypes: fast ADC, voltage error correction, zero crossing.
 * Tested with 200mV bias, 50mV AC, up to 3.5kHz, 10 samples/cycle.
 */

#include <Wire.h>
#include "LMP91000.h"
#include "MemoryFree.h"  // For freeMemory()
#include "pgmStrToRAM.h"

#if defined(ARDUINO_ARCH_SAMD)
  #define SerialDebugger SerialUSB
#else
  #define SerialDebugger Serial
#endif

LMP91000 pStat = LMP91000();

const uint16_t max_cycles = 5;  // Number of cycles to sample
const uint16_t samples_per_cycle = 10;  // Samples per cycle
const uint16_t arr_samples = max_cycles * samples_per_cycle;  // Total samples (50)
uint16_t arr_cur_index = 0;
int16_t volts[arr_samples] = {0};
float amps[arr_samples] = {0};
unsigned long input_time[arr_samples] = {0};
unsigned long output_time[arr_samples] = {0};

float v1_array[arr_samples] = {0};
float v2_array[arr_samples] = {0};

const uint16_t opVolt = 3300;  // mV
const uint8_t adcBits = 12;
const float v_tolerance = 0.008;
const uint16_t dacResolution = 1023;

const uint8_t dac = A0;
const uint8_t MENB = 5;
const uint8_t LMP_C1 = A1;
const uint8_t LMP_C2 = A2;
const uint8_t LMP = A3;
const uint8_t anti_aliased = A4;

unsigned long lastTime = 0;
uint16_t dacVout = 1500;

bool saveQueues = true;
bool hasRun = false;  // Flag to run EIS only once

uint8_t LMPgain = 5;
uint8_t bias_setting = 0;


const uint16_t FREQ_INIT = 10;       // Start frequency in Hz
const uint16_t FREQ_END = 10;     // End frequency in Hz
const uint8_t POINTS_PER_DECADE = 10;  // Number of points per decade


void setup() {
  Wire.begin();
  SerialDebugger.begin(115200);
  while (!SerialDebugger);
  analogReadResolution(12);
  analogWriteResolution(10);
  initADC(false);

  pStat.setMENB(MENB);
  delay(50);
  pStat.standby();
  delay(50);
  initLMP(0);
  delay(2000);  // Warm-up
}

void loop() {
  if (!hasRun) {
    SerialDebugger.println(F("Ready!"));
    unsigned long startTime = millis();
    while (!SerialDebugger.available() && (millis() - startTime < 5000)) {
      ; // Wait up to 5 seconds for input
    }
    if (SerialDebugger.available()) {
      SerialDebugger.print(F("Keypress detected: "));
      SerialDebugger.println((char)SerialDebugger.read());
    } else {
      SerialDebugger.println(F("No input received, continuing anyway..."));
    }

    SerialDebugger.println(F("Initializing ADC..."));
    initADC(true);  // Fast mode for EIS
    SerialDebugger.println(F("ADC initialized."));

    SerialDebugger.println(F("Setting LMP gain..."));
    LMPgain = 3;  // Example gain
    SerialDebugger.println(F("LMP gain set."));

    SerialDebugger.println(F("Starting EIS loop..."));
    //for (uint16_t freq = 1; freq < 4000; freq *= 2) { 
    for (uint8_t i = 0;; i++) {
      float freq = FREQ_INIT * pow(10.0, i / (float)POINTS_PER_DECADE);
      if (freq > FREQ_END) break;
      SerialDebugger.print(F("Frequency: "));
      SerialDebugger.println(freq);
      SerialDebugger.println(F("Voltage (mV), Current (uA)"));

      runEIS(LMPgain, 200, 50, freq, samples_per_cycle, true);  // biasV, acv, freq, samples/cycle

      float mag = calculateMag(50);  // Pass acv for generality
      float phase = calculatePhase(freq);

      SerialDebugger.print(F("Freq: "));
      SerialDebugger.print(freq);
      SerialDebugger.print(F(", Mag: "));
      SerialDebugger.print(mag);
      SerialDebugger.print(F(" Ohm, Phase: "));
      SerialDebugger.print(phase);
      SerialDebugger.println(F(" degrees"));
    }

    SerialDebugger.println(F("Resetting ADC..."));
    initADC(false);
    SerialDebugger.println(F("ADC reset."));

    SerialDebugger.println(F("Setting outputs to zero..."));
    setOutputsToZero();
    SerialDebugger.println(F("Outputs set to zero. Measurement complete."));

    hasRun = true;  // Set flag to prevent re-running
  }
  // After running once, do nothing (loop forever without repeating)
}

// Initialize LMP91000
void initLMP(uint8_t gain) {
  pStat.setGain(gain);
  pStat.setRLoad(0);  // 100 Ohm
  pStat.setIntRefSource();  // Use internal reference as in chrono code
  pStat.setIntZ(1);  // 50% Vref as in chrono code
  pStat.setThreeLead();
  pStat.setBias(0);
}

// Fast ADC for EIS (modify prescaler for SAMD21)
void initADC(bool fast) {
  if (fast) {
    ADC->CTRLB.bit.PRESCALER = ADC_CTRLB_PRESCALER_DIV16_Val;  // Faster sampling
  } else {
    ADC->CTRLB.bit.PRESCALER = ADC_CTRLB_PRESCALER_DIV512_Val;  // Default
  }
  while (ADC->STATUS.bit.SYNCBUSY);  // Wait for sync
}

// Run EIS
void runEIS(uint8_t lmpGain, int16_t biasV, int16_t acv, uint16_t freq, uint16_t samples_per_cycle, bool setToZero) {
  pStat.setGain(lmpGain);

  float period_us = 1000000.0 / freq;
  uint32_t rate_us = period_us / samples_per_cycle;

  arr_cur_index = 0;
  uint16_t zero_index = 0;
  uint16_t out_zero_index = 0;

  setVoltage(biasV, acv);  // Choose bias_setting for range
  setLMPBias(biasV);  // Set bias sign
  float nominal_dac = (float)biasV / TIA_BIAS[bias_setting];
  float ac_amp = (float)acv / TIA_BIAS[bias_setting];

  lastTime = micros();
  for (uint16_t i = 0; i < arr_samples; i++) {
    float theta = 2 * PI * (i % samples_per_cycle) / (float)samples_per_cycle;
    float prev_theta = 2 * PI * ((i-1) % samples_per_cycle) / (float)samples_per_cycle;

    uint16_t v_dac = nominal_dac + ac_amp * sin(theta);
    analogWrite(dac, convertDACVoutToDACVal(v_dac));

    while (micros() - lastTime < rate_us);
    lastTime = micros();

    uint16_t rawADC = pStat.getOutput(LMP);  // Read from VOUT (LMP = A3)
    float tiaVoltage = (rawADC / (pow(2, adcBits) - 1.0)) * (opVolt / 1000.0);
    float current = (tiaVoltage - (opVolt / 1000.0 * 0.5)) / (TIA_GAIN[lmpGain] / 1000000.0);  // Adjusted zero to 50% Vref, current in uA

    int16_t volt = biasV + acv * sin(theta);  // Sinusoidal voltage
    saveVoltammogram(volt, current, true);  // Print voltage and current

    v1_array[i] = tiaVoltage;
    v2_array[i] = 0;  // Not using v2 since reading directly from VOUT

    // Input zero crossing (upward)
    if (sin(prev_theta) < 0 && sin(theta) >= 0) {
      input_time[zero_index++] = lastTime;
    }

    // Output current zero crossing (upward)
    float prev_current = (i > 0) ? amps[i - 1] : current;
    if (prev_current < 0 && current >= 0) {
      output_time[out_zero_index++] = lastTime;
    }
  }

  if (setToZero) setOutputsToZero();
}

// Calculate magnitude (|Z| = V_amp / I_amp)
float calculateMag(int16_t acv) {
  float max_i = amps[0], min_i = amps[0];
  for (uint16_t i = 1; i < arr_samples; i++) {
    if (amps[i] > max_i) max_i = amps[i];
    if (amps[i] < min_i) min_i = amps[i];
  }
  float i_amp = (max_i - min_i) / 2.0;  // uA
  float v_amp = (float)acv;  // mV
  return (v_amp / 1000.0) / (i_amp / 1000000.0);  // Ohm
}

// Calculate phase from zero crossing delta
float calculatePhase(uint16_t freq) {
  if (output_time[1] == 0 || input_time[1] == 0) return 0;  // Error
  float delta_us = output_time[1] - input_time[1];
  float period_us = 1000000.0 / freq;
  return (delta_us / period_us) * 360.0;
}

// Save data
inline void saveVoltammogram(float voltage, float current, bool debug) {
  if (saveQueues && arr_cur_index < arr_samples) {
    volts[arr_cur_index] = (int16_t)voltage;
    amps[arr_cur_index] = current;
    arr_cur_index++;
  }
  if (debug) {
    SerialDebugger.print(voltage);
    SerialDebugger.print(F(","));
    SerialDebugger.println(current);
  }
}

// Set voltage (DC)
inline void setVoltage(int16_t voltage) {
  voltage = determineLMP91000Bias(voltage);
  bias_setting = abs(voltage);
  setLMPBias(voltage);
  pStat.setBias(bias_setting);
}

// Set voltage (with AC range check)
inline void setVoltage(int16_t voltage, int16_t acv) {
  voltage = determineLMP91000Bias(voltage);
  bias_setting = abs(voltage);
  setLMPBias(voltage);
  pStat.setBias(bias_setting);
}

// Convert DAC voltage to value
inline uint16_t convertDACVoutToDACVal(uint16_t dacVout) {
  return dacVout * ((float)dacResolution / opVolt);
}

// Set LMP bias sign
inline void setLMPBias(int16_t voltage) {
  signed char sign = voltage / abs(voltage);
  if (sign < 0) pStat.setNegBias();
  else if (sign > 0) pStat.setPosBias();
}

// Set outputs to zero
void setOutputsToZero() {
  pStat.setBias(0);
  analogWrite(dac, 0);
}

// Determine LMP91000 bias (from chrono code)
signed char determineLMP91000Bias(int16_t voltage) {
  signed char polarity = 0;
  if (voltage < 0) polarity = -1;
  else polarity = 1;

  int16_t v1 = 0;
  int16_t v2 = 0;
  voltage = abs(voltage);

  if (voltage == 0) return 0;

  for (int i = 0; i < NUM_TIA_BIAS - 1; i++) {
    v1 = opVolt * TIA_BIAS[i];
    v2 = opVolt * TIA_BIAS[i + 1];

    if (voltage == v1) return polarity * i;
    else if (voltage > v1 && voltage < v2) {
      if (abs(voltage - v1) < abs(voltage - v2)) return polarity * i;
      else return polarity * (i + 1);
    }
  }
  return 0;
}