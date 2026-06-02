#pragma once
#include <Arduino.h>

// Event types for logging
enum class EventType
{
    IMMERSION_DETECTED,
    RELAY_OFF,
    RESET_APP,
    RESET_BUTTON,
    THRESHOLD_CHANGED,
    RELAY_MANUAL_OFF,
    SMS_ALERT_SENT
};

struct EventLogEntry
{
    EventType type;
    uint32_t timestamp;
    int value; // Optional: e.g., TDS value or new threshold
};

void logEvent(EventType type, int value = 0);
void getEventLog(EventLogEntry *buffer, size_t maxEntries, size_t &outCount);
void clearEventLog();
