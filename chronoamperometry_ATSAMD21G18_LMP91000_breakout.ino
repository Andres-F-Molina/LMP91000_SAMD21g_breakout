#include <LMP91000.h>
#include <Wire.h>

#if defined(ARDUINO_ARCH_SAMD)
#define SerialDebugger SerialUSB
#else
#define SerialDebugger Serial
#endif

LMP91000 pStat = LMP91000();
int16_t opVolt = 3300; //milliVolts if working with a 3.3V device
uint8_t resolution = 10; //10-bits

void setup() {
    SerialDebugger.begin(115200);
    while (!SerialDebugger);  // Wait for serial connection
    delay(2000); // Additional delay for stability
    
    SerialDebugger.println("setup() started");
    Wire.begin();
    pStat.standby(); // Triggers the write to Register 0x12 MODECN
    delay(1000);
    SerialDebugger.println("Calling runAmp()...");
    //runAmp(2, 0, 5000, 66, 5000, 250, 5000, 80, 6);
    runAmp(2, 0, 5000, 100, 5000, 200, 5000, 5, 6);
    SerialDebugger.println("runAmp() finished");
}

void loop() {
}

//range = 12 is picoamperes
//range = 9 is nanoamperes
//range = 6 is microamperes
//range = 3 is milliamperes
void runAmp(uint8_t user_gain, int16_t pre_stepV, uint32_t quietTime, int16_t v1,
            uint32_t t1, int16_t v2, uint32_t t2, uint16_t samples, uint8_t range) {
    
    SerialDebugger.println("runAmp() started");
    
    pStat.disableFET();
    pStat.setGain(user_gain);    // Gain = 2 → 35 kΩ. This is the gain in the TIA. This might change 
    pStat.setRLoad(0);           // Rload = 100 Ω. This is the internal resistor between WE and TIA input.
    pStat.setIntRefSource();
    pStat.setIntZ(1);            // 50% Vref
    //pStat.setTwoLead();
    pStat.setThreeLead();       
    pStat.setBias(0);
    
    //SerialDebugger.print("Voltage(mV),Time(ms),RawADC,TIA_Voltage(V),Current(uA)");
    //SerialDebugger.print("Voltage(mV),RawADC,TIA_Voltage(V),Current(uA)");
    SerialDebugger.print("Voltage(mV),Current(uA)");
    SerialDebugger.println(); //
    //SerialDebugger.println(",ManualCurrent(uA)");
    
    int16_t voltageArray[3] = {pre_stepV, v1, v2};
    uint32_t timeArray[3] = {quietTime, t1, t2};
    
    for (uint8_t i = 0; i < 3; i++) {
        uint32_t fs = timeArray[i] / samples;
        voltageArray[i] = determineLMP91000Bias(voltageArray[i]);
        
        if (voltageArray[i] < 0) pStat.setNegBias();
        else pStat.setPosBias();
        
        unsigned long startTime = millis();
        pStat.setBias(abs(voltageArray[i]));
        
        while (millis() - startTime < timeArray[i]) {
            uint16_t rawADC = pStat.getOutput(A3); 
            //uint16_t rawADC = pStat.getOutput(A2);
            float tiaVoltage = (rawADC / 1023.0) * (opVolt / 1000.0);
            int16_t appliedVoltage = (uint16_t)(opVolt * TIA_BIAS[abs(voltageArray[i])] * (voltageArray[i] / abs(voltageArray[i])));
            float manualCurrent = (tiaVoltage / 35.0) * 1000.0; // µA, assuming 35 kΩ
            
            SerialDebugger.print(opVolt * TIA_BIAS[abs(voltageArray[i])]);
            SerialDebugger.print(",");
            //SerialDebugger.print(rawADC);
            //SerialDebugger.print(",");
            //SerialDebugger.print(tiaVoltage, 4);
            //SerialDebugger.print(",");
            SerialDebugger.println(pow(10, range) * pStat.getCurrent(rawADC, opVolt / 1000.0, resolution));
            
            delay(fs);
        }
    }
    
    pStat.setBias(0);
}


signed char determineLMP91000Bias(int16_t voltage) {
    //SerialDebugger.print("DEBUG: determineLMP91000Bias() - Input voltage: "); SerialDebugger.println(voltage);
    signed char polarity = 0;
    if(voltage < 0) polarity = -1;
    else polarity = 1;
    
    int16_t v1 = 0;
    int16_t v2 = 0;
    voltage = abs(voltage);
    
    if(voltage == 0) return 0;
    
    for(int i = 0; i < NUM_TIA_BIAS-1; i++) {
        v1 = opVolt*TIA_BIAS[i];
        v2 = opVolt*TIA_BIAS[i+1];
        
        if(voltage == v1) return polarity*i;
        else if(voltage > v1 && voltage < v2) {
            if(abs(voltage-v1) < abs(voltage-v2)) return polarity*i;
            else return polarity*(i+1);
        }
    }
    return 0;
}