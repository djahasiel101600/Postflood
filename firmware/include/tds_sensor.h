#ifndef TDS_SENSOR_H
#define TDS_SENSOR_H

#include <Arduino.h>

#define NUM_TDS_SENSORS 3

// Number of ADC samples averaged per readTds() call.
// 8 samples reduces RMS noise by ~65% (1/√8) with negligible time cost.
#define TDS_ADC_SAMPLES 8

void tdsSensorInit();

// Reads TDS_ADC_SAMPLES raw ADC values, returns their integer average,
// and caches the result for getLastTdsReading().
int readTds(uint8_t sensorIndex);

// Returns the last averaged reading obtained by readTds() without touching
// the ADC. Safe to call from HTTP handlers and WebSocket callbacks.
int getLastTdsReading(uint8_t sensorIndex);

bool isWaterDetected(int tdsValue);

#endif
