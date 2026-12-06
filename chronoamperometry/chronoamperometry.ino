#include <LMP91000.h>
#include <Wire.h>

#if defined(ARDUINO_ARCH_SAMD)
#define SerialDebugger SerialUSB
#else
#define SerialDebugger Serial
#endif

// =========================
// === CONFIGURATION ===
// =========================

// --- System Settings ---
const int16_t OP_VOLTAGE_MV = 3300;        // Operating voltage in millivolts
const uint8_t ADC_RESOLUTION_BITS = 12;    // ADC resolution (bits) - SAMD21 supports 12-bit
const uint32_t SERIAL_BAUD_RATE = 115200;  // Baud rate for serial communication
const uint16_t STARTUP_DELAY_MS = 2000;    // Delay after startup
const uint16_t STANDBY_DELAY_MS = 1000;    // Delay after standby

// --- Hardware Pin Configuration ---
const uint8_t PIN_TIA_OUTPUT = A3;   // Analog input from potentiostat

// --- runAmp Parameters ---
const uint8_t DEFAULT_USER_GAIN = 2;       // TIA gain setting (2 → 3.5 kΩ, see TIA_GAIN[1])
const int16_t DEFAULT_PRE_STEP_V = 0;      // Initial voltage step
const uint32_t DEFAULT_QUIET_TIME_MS = 5000;
const int16_t DEFAULT_V1_MV = 100;
const uint32_t DEFAULT_T1_MS = 5000;
const int16_t DEFAULT_V2_MV = 200;
const uint32_t DEFAULT_T2_MS = 5000;
const uint16_t DEFAULT_SAMPLES = 5;
const uint8_t DEFAULT_RANGE_EXP = 6;       // Current range exponent (e.g., 6 = microamps)

// --- TIA Range Reference ---
// range = 12 → picoamperes
// range = 9  → nanoamperes
// range = 6  → microamperes
// range = 3  → milliamperes

// =========================
// === GLOBAL OBJECTS ===
// =========================
LMP91000 pStat = LMP91000();

// ====================================================
// === MAIN SETUP =====================================
// ====================================================
void setup() {
    SerialDebugger.begin(SERIAL_BAUD_RATE);
    while (!SerialDebugger);
    delay(STARTUP_DELAY_MS);

    SerialDebugger.println("setup() started");
    
    // Set ADC resolution for SAMD21
    analogReadResolution(ADC_RESOLUTION_BITS);
    
    Wire.begin();
    pStat.standby();
    delay(STANDBY_DELAY_MS);
    SerialDebugger.println("Calling runAmp()...");
    runAmp(DEFAULT_USER_GAIN, DEFAULT_PRE_STEP_V, DEFAULT_QUIET_TIME_MS,
           DEFAULT_V1_MV, DEFAULT_T1_MS, DEFAULT_V2_MV,
           DEFAULT_T2_MS, DEFAULT_SAMPLES, DEFAULT_RANGE_EXP);
    SerialDebugger.println("runAmp() finished");
}


void loop() {
}

// ====================================================
// === FUNCTION DEFINITIONS ===========================
// ====================================================

void runAmp(uint8_t user_gain, int16_t pre_stepV, uint32_t quietTime, int16_t v1,
            uint32_t t1, int16_t v2, uint32_t t2, uint16_t samples, uint8_t range) {
    
    SerialDebugger.println("runAmp() started");
    
    // --- Configure LMP91000 ---
    pStat.disableFET();
    pStat.setGain(DEFAULT_USER_GAIN);      // Set TIA gain ------ TIA_GAIN[] = {2750,3500,7000,14000,35000,120000,350000}; index 2 (array[1]) = 3.5 kΩ
    pStat.setRLoad(0);             // Set Rload = 100 Ω
    pStat.setIntRefSource();       // Use internal reference
    pStat.setIntZ(1);              // Set internal zero to 50% Vref
    pStat.setThreeLead();          // Use 3-electrode configuration
    pStat.setBias(0);              // Initialize bias to 0
    
    SerialDebugger.println("Voltage(mV),Current(uA)");
    
    // --- Prepare voltage and time sequences ---
    int16_t voltageArray[3] = { pre_stepV, v1, v2 };
    uint32_t timeArray[3]   = { quietTime, t1, t2 };
    
    // --- Loop through each voltage step ---
    for (uint8_t i = 0; i < 3; i++) {
        uint32_t fs = timeArray[i] / samples;   // Sampling interval
        voltageArray[i] = determineLMP91000Bias(voltageArray[i]);
        
        if (voltageArray[i] < 0) pStat.setNegBias();
        else pStat.setPosBias();
        
        unsigned long startTime = millis();
        pStat.setBias(abs(voltageArray[i]));
        
        // --- Sampling loop ---
        while (millis() - startTime < timeArray[i]) {
            uint16_t rawADC = pStat.getOutput(PIN_TIA_OUTPUT); 
            float tiaVoltage = (rawADC / (pow(2, ADC_RESOLUTION_BITS) - 1.0)) * (OP_VOLTAGE_MV / 1000.0);
            int16_t appliedVoltage = (uint16_t)(OP_VOLTAGE_MV * TIA_BIAS[abs(voltageArray[i])] * (voltageArray[i] / abs(voltageArray[i])));
            
            SerialDebugger.print(OP_VOLTAGE_MV * TIA_BIAS[abs(voltageArray[i])]);
            SerialDebugger.print(",");
            SerialDebugger.println(pow(10, range) * pStat.getCurrentUpdated(rawADC, OP_VOLTAGE_MV / 1000.0, ADC_RESOLUTION_BITS, TIA_GAIN[DEFAULT_USER_GAIN-1]));
            
            delay(fs);
        }
    }
    
    pStat.setBias(0); // Reset bias at the end
}

signed char determineLMP91000Bias(int16_t voltage) {
    signed char polarity = (voltage < 0) ? -1 : 1;
    voltage = abs(voltage);
    
    if (voltage == 0) return 0;
    
    int16_t v1 = 0;
    int16_t v2 = 0;
    
    for (int i = 0; i < NUM_TIA_BIAS - 1; i++) {
        v1 = OP_VOLTAGE_MV * TIA_BIAS[i];
        v2 = OP_VOLTAGE_MV * TIA_BIAS[i + 1];
        
        if (voltage == v1) return polarity * i;
        else if (voltage > v1 && voltage < v2) {
            if (abs(voltage - v1) < abs(voltage - v2))
                return polarity * i;
            else
                return polarity * (i + 1);
        }
    }
    return 0;
}
