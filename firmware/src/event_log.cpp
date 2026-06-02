#include "event_log.h"

// Simple in-memory log for demonstration (replace with EEPROM/flash for production)
#define MAX_LOG_ENTRIES 64
static EventLogEntry logBuffer[MAX_LOG_ENTRIES];
static size_t logCount = 0;

void logEvent(EventType type, int value)
{
    if (logCount < MAX_LOG_ENTRIES)
    {
        logBuffer[logCount++] = {type, millis(), value};
    }
}

void getEventLog(EventLogEntry *buffer, size_t maxEntries, size_t &outCount)
{
    outCount = (logCount < maxEntries) ? logCount : maxEntries;
    for (size_t i = 0; i < outCount; ++i)
    {
        buffer[i] = logBuffer[i];
    }
}

void clearEventLog()
{
    logCount = 0;
}
