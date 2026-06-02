#include "tds_sensor.h"

static const uint8_t TDS_PINS[NUM_TDS_SENSORS] = {
    TDS_1_PIN,
    TDS_2_PIN,
    TDS_3_PIN};
static const int THRESHOLD = TDS_THRESHOLD;

// Cached averaged readings — updated only by readTds(); read by getLastTdsReading().
static int lastTdsValue[NUM_TDS_SENSORS] = {0};

void tdsSensorInit()
{
    for (uint8_t i = 0; i < NUM_TDS_SENSORS; i++)
    {
        pinMode(TDS_PINS[i], INPUT);
        // Configure each ADC pin for the full 0–3.3 V range on ESP32.
        // ADC_11db attenuates the input so the full supply rail maps to 4095.
        // Without this the default 0 dB attenuation clips at ~1 V, giving false
        // high readings at moderate water-conductivity levels.
        analogSetPinAttenuation(TDS_PINS[i], ADC_11db);
        Serial.println("TDS sensor " + String(i + 1) + " initialized on pin " + String(TDS_PINS[i]));
    }
}

int readTds(uint8_t sensorIndex)
{
    if (sensorIndex >= NUM_TDS_SENSORS)
    {
        return 0;
    }

    // Average TDS_ADC_SAMPLES readings to reduce ESP32 ADC noise.
    // The ESP32 ADC is inherently noisy (±5–10% non-linearity); averaging
    // 8 samples reduces the RMS noise contribution by ~65% (factor of 1/√8).
    uint32_t sum = 0;
    for (uint8_t s = 0; s < TDS_ADC_SAMPLES; s++)
    {
        sum += analogRead(TDS_PINS[sensorIndex]);
    }
    int averaged = (int)(sum / TDS_ADC_SAMPLES);

    lastTdsValue[sensorIndex] = averaged;
    return averaged;
}

int getLastTdsReading(uint8_t sensorIndex)
{
    if (sensorIndex >= NUM_TDS_SENSORS)
    {
        return 0;
    }
    return lastTdsValue[sensorIndex];
}

bool isWaterDetected(int tdsValue)
{
    return tdsValue >= THRESHOLD;
}
