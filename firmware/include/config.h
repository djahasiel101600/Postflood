#pragma once
#include <Arduino.h>

#define MAX_SMS_RECIPIENTS 10

void loadConfig();
void saveConfig();

int getThreshold();
void setThreshold(int value);

// Returns the API key that the mobile app must supply via the X-API-Key header.
const char *getApiKey();

// SMS recipients (phone numbers, e.g. "+639XXXXXXXXX")
int getSmsRecipientCount();
String getSmsRecipient(int index);
bool addSmsRecipient(const String &number);    // false if already at max or duplicate
bool removeSmsRecipient(const String &number); // false if not found

// Command string a recipient can SMS to trigger a status reply
String getSmsCommand();
void setSmsCommand(const String &command);

// SMS provider: "simcom" (SIM800L hardware) or "api" (SkySMS HTTP API)
String getSmsProvider();
void setSmsProvider(const String &provider);

// SkySMS API key — stored in NVS; never returned to clients via HTTP (write-only)
String getSkySmsApiKey();
void setSkySmsApiKey(const String &key);

// WiFi credentials (stored in NVS)
String getApSsid();
String getApPassword();
void setApCredentials(const String &ssid, const String &password);

String getStaSsid();
String getStaPassword();
void setStaCredentials(const String &ssid, const String &password);

// Relay/Outlet names (customizable labels for each outlet)
#define NUM_RELAYS 4
String getRelayName(int index);                         // Returns name for outlet 0-3
void setRelayName(int index, const String &name);       // Set custom name
void setAllRelayNames(const String names[], int count); // Bulk update
