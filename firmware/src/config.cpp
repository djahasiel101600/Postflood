#include "config.h"
#include <Preferences.h>

static Preferences prefs;

// Runtime cache
static int threshold = 20;
static String smsRecipients[MAX_SMS_RECIPIENTS];
static int recipientCount = 0;
static String smsCommand = "STATUS";

// WiFi credentials cache
static String apSsid;
static String apPassword;
static String staSsid;
static String staPassword;

// SMS provider + SkySMS key cache
static String smsProvider = "simcom";
static String skySmsApiKey = "";

// Relay/Outlet names cache
static String relayNames[NUM_RELAYS];
static const String DEFAULT_RELAY_NAMES[NUM_RELAYS] = {"Relay 1", "Relay 2", "Relay 3", "Relay 4"};

// API key — change this before flashing and enter the same key in the app Settings.
static const char API_KEY[] = "changeme";

// ---------------------------------------------------------------------------
// Persistence helpers
// ---------------------------------------------------------------------------

void loadConfig()
{
    prefs.begin("pfc", /* readOnly= */ false);

    threshold = prefs.getInt("threshold", 20);
    recipientCount = prefs.getInt("phoneCount", 0);
    if (recipientCount > MAX_SMS_RECIPIENTS)
        recipientCount = MAX_SMS_RECIPIENTS;

    for (int i = 0; i < recipientCount; i++)
    {
        char key[10];
        snprintf(key, sizeof(key), "phone%d", i);
        smsRecipients[i] = prefs.getString(key, "");
    }

    smsCommand = prefs.getString("smsCmd", "STATUS");
    smsProvider = prefs.getString("smsProvider", "simcom");
    skySmsApiKey = prefs.getString("skySmsKey", "");

    apSsid = prefs.getString("apSsid", "PostFlood-AP");
    apPassword = prefs.getString("apPass", "postflood123");
    staSsid = prefs.getString("staSsid", "");
    staPassword = prefs.getString("staPass", "");

    // Load relay names (default to "Relay 1", "Relay 2", etc.)
    for (int i = 0; i < NUM_RELAYS; i++)
    {
        char key[12];
        snprintf(key, sizeof(key), "relay%dName", i);
        relayNames[i] = prefs.getString(key, DEFAULT_RELAY_NAMES[i]);
    }

    prefs.end();
}

void saveConfig()
{
    prefs.begin("pfc", false);
    prefs.putInt("threshold", threshold);
    prefs.putInt("phoneCount", recipientCount);
    for (int i = 0; i < recipientCount; i++)
    {
        char key[10];
        snprintf(key, sizeof(key), "phone%d", i);
        prefs.putString(key, smsRecipients[i]);
    }
    prefs.putString("smsCmd", smsCommand);
    prefs.putString("smsProvider", smsProvider);
    prefs.putString("skySmsKey", skySmsApiKey);
    prefs.putString("apSsid", apSsid);
    prefs.putString("apPass", apPassword);
    prefs.putString("staSsid", staSsid);
    prefs.putString("staPass", staPassword);

    // Save relay names
    for (int i = 0; i < NUM_RELAYS; i++)
    {
        char key[12];
        snprintf(key, sizeof(key), "relay%dName", i);
        prefs.putString(key, relayNames[i]);
    }

    prefs.end();
}

// ---------------------------------------------------------------------------
// Threshold
// ---------------------------------------------------------------------------

int getThreshold()
{
    return threshold;
}

void setThreshold(int value)
{
    threshold = value;
    saveConfig();
}

// ---------------------------------------------------------------------------
// API Key
// ---------------------------------------------------------------------------

const char *getApiKey()
{
    return API_KEY;
}

// ---------------------------------------------------------------------------
// SMS Recipients
// ---------------------------------------------------------------------------

int getSmsRecipientCount()
{
    return recipientCount;
}

String getSmsRecipient(int index)
{
    if (index < 0 || index >= recipientCount)
        return "";
    return smsRecipients[index];
}

bool addSmsRecipient(const String &number)
{
    if (recipientCount >= MAX_SMS_RECIPIENTS)
        return false;
    // Reject duplicates
    for (int i = 0; i < recipientCount; i++)
        if (smsRecipients[i] == number)
            return false;
    smsRecipients[recipientCount++] = number;
    saveConfig();
    return true;
}

bool removeSmsRecipient(const String &number)
{
    for (int i = 0; i < recipientCount; i++)
    {
        if (smsRecipients[i] == number)
        {
            // Shift remaining entries left
            for (int j = i; j < recipientCount - 1; j++)
                smsRecipients[j] = smsRecipients[j + 1];
            smsRecipients[--recipientCount] = "";
            saveConfig();
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
// SMS Command
// ---------------------------------------------------------------------------

String getSmsCommand()
{
    return smsCommand;
}

void setSmsCommand(const String &command)
{
    smsCommand = command;
    saveConfig();
}

// ---------------------------------------------------------------------------
// SMS Provider
// ---------------------------------------------------------------------------

String getSmsProvider()
{
    return smsProvider;
}

void setSmsProvider(const String &provider)
{
    smsProvider = provider;
    saveConfig();
}

// ---------------------------------------------------------------------------
// SkySMS API Key
// ---------------------------------------------------------------------------

String getSkySmsApiKey()
{
    return skySmsApiKey;
}

void setSkySmsApiKey(const String &key)
{
    skySmsApiKey = key;
    saveConfig();
}

// ---------------------------------------------------------------------------
// WiFi Credentials
// ---------------------------------------------------------------------------

String getApSsid() { return apSsid; }
String getApPassword() { return apPassword; }

void setApCredentials(const String &ssid, const String &password)
{
    apSsid = ssid;
    apPassword = password;
    saveConfig();
}

String getStaSsid() { return staSsid; }
String getStaPassword() { return staPassword; }

void setStaCredentials(const String &ssid, const String &password)
{
    staSsid = ssid;
    staPassword = password;
    saveConfig();
}

// ---------------------------------------------------------------------------
// Relay Names
// ---------------------------------------------------------------------------

String getRelayName(int index)
{
    if (index < 0 || index >= NUM_RELAYS)
        return "Unknown";
    return relayNames[index];
}

void setRelayName(int index, const String &name)
{
    if (index < 0 || index >= NUM_RELAYS)
        return;
    relayNames[index] = name;
    saveConfig();
}

void setAllRelayNames(const String names[], int count)
{
    for (int i = 0; i < NUM_RELAYS && i < count; i++)
    {
        relayNames[i] = names[i];
    }
    saveConfig();
}
