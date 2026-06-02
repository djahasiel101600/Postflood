#pragma once
#include <Arduino.h>
#include "tds_sensor.h" // for NUM_TDS_SENSORS

// Logical state of each relay outlet (defined in main.cpp)
enum class RelayState
{
    NORMAL,     // Auto-managed by TDS loop
    LOCKED_OFF, // Tripped by immersion — requires explicit reset
    MANUAL_OFF  // Forced off by user via app
};

// Implemented in main.cpp; returns the current state of relay at index.
RelayState getRelayState(uint8_t index);
