#pragma once
#include <Arduino.h>

// Initialize the SIM800L modem (must be called after WiFi setup).
// Returns true if the modem responded; false if it could not be reached
// within the retry window (device still boots normally without SMS).
bool smsModuleInit();

// Send "Alert: OutletN is drowned in water" to all stored recipients.
// outletIndex is 0-based (displayed as 1-based in the message).
void sendSmsAlert(uint8_t outletIndex);

// Build a human-readable status string, e.g.:
//   "Outlet1: ON Outlet2: OFF Outlet3: ON Circuit is safe"
String buildSmsStatus();

// Send the status string to a single phone number.
void sendSmsStatus(const String &recipient);

// Poll for unread SMS; if body matches the configured command (case-insensitive),
// reply with the current status and delete the message.
void checkIncomingSms();

// Provider-aware SMS dispatch — calls SkySMS HTTP API or SIM800L based on config.
// Used by workflow.cpp as the single send point. Returns true on success.
bool dispatchSms(const String &phone, const String &message);
