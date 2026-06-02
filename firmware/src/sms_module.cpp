#include "sms_module.h"
#include "config.h"
#include "relay_state.h"
#include "event_log.h"

#include <HTTPClient.h>
#include <WiFi.h>

// ── TinyGSM debug: mirrors every raw AT command/response to Serial ──────────
#define TINY_GSM_DEBUG Serial

// TinyGSM — modem type selected via -DTINY_GSM_MODEM_SIM800 build flag
#define TINY_GSM_MODEM_SIM800
#include <TinyGsmClient.h>

// Hardware serial on UART2 (GPIO 26 TX → SIM RX, GPIO 27 RX ← SIM TX)
HardwareSerial SerialAT(2);
TinyGsm modem(SerialAT);

static bool modemReady = false;

// ---------------------------------------------------------------------------
// Raw AT helper — sends a command and prints the full response
// ---------------------------------------------------------------------------
static void rawAT(const char *cmd, unsigned long timeoutMs = 2000)
{
    Serial.print("[AT>>>] ");
    Serial.println(cmd);
    SerialAT.println(cmd);
    unsigned long start = millis();
    String resp = "";
    while (millis() - start < timeoutMs)
    {
        while (SerialAT.available())
            resp += (char)SerialAT.read();
    }
    resp.trim();
    if (resp.length() > 0)
    {
        Serial.print("[AT<<<] ");
        Serial.println(resp);
    }
    else
    {
        Serial.println("[AT<<<] (no response)");
    }
}

// ---------------------------------------------------------------------------
// Baud-rate autoprobe — SIM800L sometimes boots at 115200 or auto-baud
// ---------------------------------------------------------------------------
static bool probeBaud(uint32_t baud)
{
    Serial.printf("[SMS] Trying baud %lu ...\n", baud);
    SerialAT.end();
    delay(100);
    SerialAT.begin(baud, SERIAL_8N1, MODEM_RX_PIN, MODEM_TX_PIN);
    delay(300);
    SerialAT.println("AT");
    delay(500);
    String resp = "";
    while (SerialAT.available())
        resp += (char)SerialAT.read();
    resp.trim();
    Serial.printf("[SMS]   → \"%s\"\n", resp.c_str());
    return resp.indexOf("OK") >= 0;
}

// ---------------------------------------------------------------------------
// Tutorial-style raw AT handshake (no TinyGSM, just like the lastminuteengineers
// reference sketch). Sends "AT", waits 500 ms, returns true if "OK" is seen.
// ---------------------------------------------------------------------------
static bool rawHandshake()
{
    // drain any stale bytes first
    while (SerialAT.available())
        SerialAT.read();

    SerialAT.println("AT");
    delay(500);
    String resp = "";
    while (SerialAT.available())
        resp += (char)SerialAT.read();
    resp.trim();
    Serial.printf("[SMS]   raw 'AT' → \"%s\"\n", resp.length() ? resp.c_str() : "(nothing)");
    return resp.indexOf("OK") >= 0;
}

// ---------------------------------------------------------------------------
// Init
// ---------------------------------------------------------------------------

bool smsModuleInit()
{
    Serial.println("\n========== SIM800L DEBUG INIT ==========");
    Serial.printf("[SMS] RX_PIN=%d  TX_PIN=%d  PWRKEY_PIN=%d\n",
                  MODEM_RX_PIN, MODEM_TX_PIN, MODEM_PWRKEY_PIN);

    // -----------------------------------------------------------------
    // 0. PWR_KEY pulse — required by many SIM800L mini boards. If your
    //    board has a PWR_KEY pin set MODEM_PWRKEY_PIN in platformio.ini.
    //    The module is OFF until PWR_KEY is held LOW for ~1 second.
    // -----------------------------------------------------------------
#if MODEM_PWRKEY_PIN >= 0
    Serial.printf("[SMS] [0] Pulsing PWR_KEY on GPIO %d ...\n", MODEM_PWRKEY_PIN);
    pinMode(MODEM_PWRKEY_PIN, OUTPUT);
    digitalWrite(MODEM_PWRKEY_PIN, LOW);
    delay(1200); // 1.2 s LOW pulse
    digitalWrite(MODEM_PWRKEY_PIN, HIGH);
    delay(3000); // wait for module to boot
#else
    Serial.println("[SMS] [0] PWRKEY_PIN=-1 (no PWR_KEY pulse). If your board");
    Serial.println("[SMS]      has a PWR_KEY pin, set MODEM_PWRKEY_PIN in platformio.ini!");
    delay(3000); // still give the module time to boot after ESP32 power-on
#endif

    SerialAT.begin(9600, SERIAL_8N1, MODEM_RX_PIN, MODEM_TX_PIN);
    delay(500);

    // -----------------------------------------------------------------
    // 1. Tutorial-style raw AT handshake — 5 attempts, 500 ms each
    //    (mirrors lastminuteengineers.com SIM800L tutorial approach)
    // -----------------------------------------------------------------
    Serial.println("[SMS] [1] Raw AT handshake (tutorial-style, 5 attempts)...");
    bool gotOk = false;
    for (int i = 1; i <= 5; i++)
    {
        Serial.printf("[SMS]   attempt %d/5 ", i);
        if (rawHandshake())
        {
            gotOk = true;
            break;
        }
    }

    // -----------------------------------------------------------------
    // 2. Autobaud probe if 9600 got nothing at all
    // -----------------------------------------------------------------
    if (!gotOk)
    {
        Serial.println("[SMS] [2] No 'OK' at 9600 — probing other baud rates...");
        const uint32_t bauds[] = {115200, 57600, 38400, 19200, 4800};
        for (uint32_t b : bauds)
        {
            if (probeBaud(b))
            {
                Serial.printf("[SMS]  Found at %lu baud. Locking to 9600...\n", b);
                SerialAT.printf("AT+IPR=9600\r\n");
                delay(500);
                SerialAT.end();
                delay(200);
                SerialAT.begin(9600, SERIAL_8N1, MODEM_RX_PIN, MODEM_TX_PIN);
                delay(500);
                gotOk = rawHandshake(); // confirm at 9600
                break;
            }
        }
    }

    if (!gotOk)
    {
        Serial.println("[SMS] ✗ No response on any baud rate.");
        Serial.println("[SMS] Check ALL of the following:");
        Serial.println("[SMS]   1. POWER: SIM800L needs dedicated 3.7-4.2 V, ≥2 A peak");
        Serial.println("[SMS]      (NOT from ESP32 3.3V pin — it cannot supply 2 A!)");
        Serial.println("[SMS]   2. WIRING: SIM800L TX → ESP32 RX_PIN, SIM800L RX ← ESP32 TX_PIN");
        Serial.println("[SMS]   3. PWRKEY: if your board has a PWR_KEY pin,");
        Serial.println("[SMS]      set MODEM_PWRKEY_PIN=<pin> in platformio.ini build_flags");
        Serial.println("[SMS]   4. LED: SIM800L LED should blink every 1 s when searching for network");
        Serial.println("[SMS] SMS disabled.");
        Serial.println("========================================\n");
        return false;
    }

    // -----------------------------------------------------------------
    // 3. TinyGSM init + diagnostics (AT already works, so this should pass)
    // -----------------------------------------------------------------
    Serial.println("[SMS] [3] AT OK — running TinyGSM init + diagnostics...");
    rawAT("AT+CMGF=1"); // text-mode SMS — confirm it works
    rawAT("AT+CCID");   // SIM card ID
    rawAT("AT+CREG?");  // network registration (0,1=home 0,5=roaming)
    rawAT("AT+CSQ");    // signal quality (0-31, 99=unknown/no signal)

    bool initOk = modem.init();
    Serial.printf("[SMS]  TinyGSM init(): %s\n", initOk ? "OK" : "FAILED (will retry)");

    if (!initOk)
    {
        // One more attempt after a short reset
        rawAT("ATZ"); // soft reset
        delay(2000);
        initOk = modem.init();
        Serial.printf("[SMS]  TinyGSM init() retry: %s\n", initOk ? "OK" : "FAILED");
    }

    if (!initOk)
    {
        Serial.println("[SMS] ✗ TinyGSM init failed even though AT works.");
        Serial.println("[SMS]   Possible SIM card issue — check CCID output above.");
        Serial.println("========================================\n");
        return false;
    }

    Serial.print("[SMS]  CCID    : ");
    Serial.println(modem.getSimCCID());
    Serial.print("[SMS]  Operator: ");
    Serial.println(modem.getOperator());
    Serial.print("[SMS]  Signal  : ");
    Serial.println(modem.getSignalQuality());

    rawAT("AT+CMGF=1");             // set text mode for TinyGSM as well
    rawAT("AT+CMGDA=\"DEL READ\""); // clean inbox

    modemReady = true;
    Serial.println("[SMS] ✓ SIM800L ready.");
    Serial.println("========================================\n");
    return true;
}

// ---------------------------------------------------------------------------
// Alert (broadcast to all recipients on immersion)
// ---------------------------------------------------------------------------

// SkySMS HTTP API path
static bool sendSmsAlertViaApi(const String &phone, const String &message)
{
    if (WiFi.status() != WL_CONNECTED)
    {
        Serial.println("[SMS] SkySMS: No STA WiFi connection — alert skipped");
        return false;
    }
    String apiKey = getSkySmsApiKey();
    if (apiKey.length() == 0)
    {
        Serial.println("[SMS] SkySMS: No API key configured — alert skipped");
        return false;
    }

    HTTPClient http;
    http.begin("https://skysms.skyio.site/api/v1/sms/send");
    http.addHeader("Content-Type", "application/json");
    http.addHeader("X-API-Key", apiKey);

    // Build JSON body manually — no ArduinoJson dependency needed
    String body = "{\"phone_number\":\"";
    body += phone;
    body += "\",\"message\":\"";
    body += message;
    body += "\"}";

    int httpCode = http.POST(body);
    bool ok = (httpCode == 200);
    Serial.printf("[SMS] SkySMS to %s: HTTP %d (%s)\n", phone.c_str(), httpCode, ok ? "sent" : "failed");
    http.end();
    return ok;
}

void sendSmsAlert(uint8_t outletIndex)
{
    int count = getSmsRecipientCount();
    if (count == 0)
        return;

    String message = "Alert: Outlet";
    message += String(outletIndex + 1); // 1-based
    message += " is drowned in water";

    if (getSmsProvider() == "api")
    {
        for (int i = 0; i < count; i++)
        {
            String num = getSmsRecipient(i);
            if (num.length() == 0)
                continue;
            sendSmsAlertViaApi(num, message);
        }
    }
    else
    {
        if (!modemReady)
            return;
        for (int i = 0; i < count; i++)
        {
            String num = getSmsRecipient(i);
            if (num.length() == 0)
                continue;
            bool ok = modem.sendSMS(num, message);
            Serial.printf("[SMS] Alert to %s: %s\n", num.c_str(), ok ? "sent" : "failed");
        }
    }

    logEvent(EventType::SMS_ALERT_SENT, (int)outletIndex);
}

// ---------------------------------------------------------------------------
// Provider-aware SMS dispatch (called by workflow.cpp)
// ---------------------------------------------------------------------------

bool dispatchSms(const String &phone, const String &message)
{
    if (getSmsProvider() == "api")
    {
        return sendSmsAlertViaApi(phone, message);
    }
    else
    {
        if (!modemReady)
        {
            Serial.println("[SMS] dispatchSms: modem not ready");
            return false;
        }
        bool ok = modem.sendSMS(phone, message);
        Serial.printf("[SMS] dispatchSms to %s: %s\n", phone.c_str(), ok ? "sent" : "failed");
        return ok;
    }
}

// ---------------------------------------------------------------------------
// Status string builder
// ---------------------------------------------------------------------------

String buildSmsStatus()
{
    String msg = "";
    bool atRisk = false;

    for (uint8_t i = 0; i < NUM_TDS_SENSORS; i++)
    {
        if (i > 0)
            msg += " ";
        msg += "Outlet";
        msg += String(i + 1);
        msg += ": ";
        RelayState state = getRelayState(i);
        if (state == RelayState::NORMAL)
        {
            msg += "ON";
        }
        else
        {
            msg += "OFF";
            atRisk = true;
        }
    }

    msg += " Circuit is ";
    msg += atRisk ? "at risk" : "safe";
    return msg;
}

// ---------------------------------------------------------------------------
// Status reply to a specific recipient
// ---------------------------------------------------------------------------

void sendSmsStatus(const String &recipient)
{
    if (!modemReady)
        return;
    String status = buildSmsStatus();
    bool ok = modem.sendSMS(recipient, status);
    Serial.printf("[SMS] Status to %s: %s\n", recipient.c_str(), ok ? "sent" : "failed");
}

// ---------------------------------------------------------------------------
// Incoming SMS polling (call every ~10s from loop())
// ---------------------------------------------------------------------------

// Reads raw response from SerialAT with timeout.
static String readAtResponse(unsigned long timeoutMs = 2000)
{
    String resp = "";
    unsigned long start = millis();
    while (millis() - start < timeoutMs)
    {
        while (SerialAT.available())
        {
            resp += (char)SerialAT.read();
        }
    }
    return resp;
}

void checkIncomingSms()
{
    if (getSmsProvider() != "simcom")
        return;
    if (!modemReady)
        return;

    // Request list of unread messages
    SerialAT.println("AT+CMGL=\"REC UNREAD\"");
    String resp = readAtResponse(3000);

    if (resp.indexOf("+CMGL:") < 0)
        return; // no unread messages

    // Parse each message entry
    // Format: +CMGL: <index>,"REC UNREAD","<sender>","","<timestamp>"\r\n<body>\r\n
    int pos = 0;
    while (true)
    {
        int cmglPos = resp.indexOf("+CMGL:", pos);
        if (cmglPos < 0)
            break;

        // Extract index (for deletion)
        int idxEnd = resp.indexOf(',', cmglPos + 7);
        String msgIndex = resp.substring(cmglPos + 7, idxEnd);
        msgIndex.trim();

        // Extract sender number (third field, inside quotes)
        int q1 = resp.indexOf('"', cmglPos); // start of "REC UNREAD"
        int q2 = resp.indexOf('"', q1 + 1);  // end of "REC UNREAD"
        int q3 = resp.indexOf('"', q2 + 1);  // start of sender field (skip empty quotes)
        int q4 = resp.indexOf('"', q3 + 1);  // end of sender field
        int q5 = resp.indexOf('"', q4 + 1);  // start of empty field
        int q6 = resp.indexOf('"', q5 + 1);  // end of empty field
        int q7 = resp.indexOf('"', q6 + 1);  // start of timestamp field

        // Sender is between q3+1 and q4
        String sender = resp.substring(q3 + 1, q4);

        // Body is on the next line after the header line
        int lineEnd = resp.indexOf('\n', cmglPos);
        if (lineEnd < 0)
        {
            pos = cmglPos + 1;
            continue;
        }

        int bodyStart = lineEnd + 1;
        int bodyEnd = resp.indexOf('\n', bodyStart);
        if (bodyEnd < 0)
        {
            bodyEnd = resp.length();
        }

        String body = resp.substring(bodyStart, bodyEnd);
        body.trim();

        // Case-insensitive comparison against configured command
        String cmd = getSmsCommand();
        cmd.toUpperCase();
        String bodyUpper = body;
        bodyUpper.toUpperCase();

        if (bodyUpper == cmd && sender.length() > 0)
        {
            sendSmsStatus(sender);
        }

        // Delete the message whether or not it matched (keep inbox clean)
        String delCmd = "AT+CMGD=";
        delCmd += msgIndex;
        SerialAT.println(delCmd);
        delay(300); // brief pause for modem to process

        pos = cmglPos + 1;
    }
}