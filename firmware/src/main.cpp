
#include <Arduino.h>
#include "tds_sensor.h"
#include "relay_module.h"
#include "relay_state.h"
#include "event_log.h"
#include "config.h"
#include "sms_module.h"
#include "workflow.h"

#include <WiFi.h>
#include <ESPAsyncWebServer.h>
#include <ESPmDNS.h>
#include <ElegantOTA.h>

AsyncWebServer server(80);
AsyncWebSocket ws("/ws");

// Hybrid WiFi state
static volatile bool staConnecting = false;
static volatile bool needsMdnsRestart = false;
static unsigned long lastStaAttemptMs = 0;
static const unsigned long STA_RETRY_INTERVAL_MS = 30000;

// Timing
static unsigned long lastReadTime = 0;
// Poll sensors every 100 ms — 10× faster worst-case detection window compared
// to the previous 1 s interval.  The 8-sample ADC averaging in readTds() adds
// only ~80 µs of overhead per sensor, so the loop finishes well within 1 ms.
static const unsigned long READ_INTERVAL_MS = 100;
// WebSocket / status broadcasts remain at 1 s so connected clients aren't
// flooded with updates at the sensor-poll rate.
static const unsigned long BROADCAST_INTERVAL_MS = 1000;
static unsigned long lastBroadcastTime = 0;

// State for each relay (enum defined in relay_state.h)
RelayState relayStates[NUM_TDS_SENSORS] = {RelayState::NORMAL};

// Getter used by sms_module.cpp (declared in relay_state.h)
RelayState getRelayState(uint8_t index)
{
    if (index >= NUM_TDS_SENSORS)
        return RelayState::NORMAL;
    return relayStates[index];
}

const int RESET_BUTTON_PIN = 25;

// Build the JSON payload shared by /status and WebSocket broadcasts
String buildStatusJson()
{
    String json = "{";
    json += "\"relays\":[";
    for (uint8_t i = 0; i < NUM_TDS_SENSORS; i++)
    {
        if (i > 0)
            json += ",";
        json += (relayStates[i] != RelayState::NORMAL) ? "0" : "1";
    }
    json += "],\"states\":[";
    for (uint8_t i = 0; i < NUM_TDS_SENSORS; i++)
    {
        if (i > 0)
            json += ",";
        if (relayStates[i] == RelayState::NORMAL)
            json += "\"NORMAL\"";
        else if (relayStates[i] == RelayState::LOCKED_OFF)
            json += "\"LOCKED_OFF\"";
        else
            json += "\"MANUAL_OFF\"";
    }
    json += "],\"tds\":[";
    for (uint8_t i = 0; i < NUM_TDS_SENSORS; i++)
    {
        if (i > 0)
            json += ",";
        // Use cached reading — avoids spurious ADC activity from HTTP/WS calls
        // that could interfere with the 100 ms safety-poll loop.
        json += String(getLastTdsReading(i));
    }
    json += "]}";
    return json;
}

// Handle short-press (relay reset) and long-press >=5s (WiFi credential reset)
void checkButton()
{
    static bool lastState = HIGH;
    static unsigned long pressStart = 0;
    static bool longPressHandled = false;

    bool cur = digitalRead(RESET_BUTTON_PIN);

    if (lastState == HIGH && cur == LOW)
    {
        // Press started
        pressStart = millis();
        longPressHandled = false;
    }
    else if (cur == LOW && !longPressHandled && (millis() - pressStart >= 5000))
    {
        // Long press: factory-reset WiFi credentials to defaults
        longPressHandled = true;
        Serial.println("[WIFI RESET] Long press — resetting WiFi credentials to defaults");
        setApCredentials("PostFlood-AP", "postflood123");
        setStaCredentials("", "");
        WiFi.disconnect(true);
        WiFi.softAP(getApSsid().c_str(), getApPassword().c_str());
        Serial.println("[WIFI] AP restarted with default credentials");
    }
    else if (lastState == LOW && cur == HIGH && !longPressHandled)
    {
        // Short press: reset all non-NORMAL relays
        for (uint8_t i = 0; i < NUM_TDS_SENSORS; i++)
        {
            if (relayStates[i] != RelayState::NORMAL)
            {
                relayStates[i] = RelayState::NORMAL;
                logEvent(EventType::RESET_BUTTON, i);
                Serial.printf("[RESET] Relay %d reset via button\n", i + 1);
                fireWorkflow(WorkflowEvent::RESTORED, (int8_t)i, getLastTdsReading(i));
            }
        }
    }

    lastState = cur;
}

void setupHybridWifi()
{
    WiFi.mode(WIFI_AP_STA);

    // AP always starts immediately — reachable at 192.168.4.1 from the start
    WiFi.softAP(getApSsid().c_str(), getApPassword().c_str());
    Serial.print("[AP] Started: ");
    Serial.print(getApSsid());
    Serial.print(" at ");
    Serial.println(WiFi.softAPIP());

    // Connect to external WiFi only if credentials are saved
    String ssid = getStaSsid();
    if (ssid.length() > 0)
    {
        Serial.print("[STA] Connecting to ");
        Serial.println(ssid);
        WiFi.begin(ssid.c_str(), getStaPassword().c_str());
        staConnecting = true;
        lastStaAttemptMs = millis();
    }
    else
    {
        Serial.println("[STA] No credentials configured — AP-only mode");
    }
}

void maintainWifi()
{
    // Restart mDNS on the STA interface after a successful connection
    if (needsMdnsRestart)
    {
        needsMdnsRestart = false;
        MDNS.end();
        if (MDNS.begin("postflood-ctrl"))
        {
            MDNS.addService("postfloodctrl", "tcp", 80);
            Serial.println("[MDNS] Restarted on STA interface");
        }
    }

    // Retry STA connection periodically if credentials are configured but disconnected
    String ssid = getStaSsid();
    if (ssid.length() == 0)
        return;
    if (WiFi.status() == WL_CONNECTED)
        return;
    if (staConnecting)
        return;

    unsigned long now = millis();
    if (now - lastStaAttemptMs >= STA_RETRY_INTERVAL_MS)
    {
        Serial.print("[STA] Retrying connection to ");
        Serial.println(ssid);
        WiFi.begin(ssid.c_str(), getStaPassword().c_str());
        staConnecting = true;
        lastStaAttemptMs = now;
    }
}

void setup()
{
    Serial.begin(115200);
    delay(1000);
    Serial.println("=== Post-Flood Electric Control ===");
    Serial.println("Initializing...");

    loadConfig();
    tdsSensorInit();
    relayModuleInit();

    pinMode(RESET_BUTTON_PIN, INPUT_PULLUP);

    // Start with all relays OFF (power cut) for safety
    allRelaysOff();
    for (uint8_t i = 0; i < NUM_TDS_SENSORS; i++)
    {
        relayStates[i] = RelayState::NORMAL;
    }

    Serial.println("System ready. Monitoring TDS sensors...");

    // --- Hybrid WiFi: AP always on + optional STA ---
    WiFi.onEvent([](WiFiEvent_t event, WiFiEventInfo_t info)
                 {
        if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP)
        {
            Serial.print("[STA] Connected! IP: ");
            Serial.println(WiFi.localIP());
            staConnecting = false;
            needsMdnsRestart = true;
        }
        else if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED)
        {
            Serial.println("[STA] Disconnected from external WiFi");
            staConnecting = false;
        } });
    setupHybridWifi();

    // mDNS — initially on AP interface; restarts on STA IP when connected
    if (MDNS.begin("postflood-ctrl"))
    {
        MDNS.addService("postfloodctrl", "tcp", 80);
        Serial.println("[MDNS] postflood-ctrl.local started");
    }

    // SMS module — non-blocking init; device works normally if modem absent
    smsModuleInit();
    workflowInit();

    // Helper: returns true only when the request carries the correct API key.
    // The mobile app must send the header:  X-API-Key: <value from firmware config.cpp>
    auto isAuthorized = [](AsyncWebServerRequest *request) -> bool
    {
        return request->hasHeader("X-API-Key") &&
               request->header("X-API-Key") == getApiKey();
    };

    // /status — returns relay states, human-readable state strings, and TDS readings
    server.on("/status", HTTP_GET, [isAuthorized](AsyncWebServerRequest *request)
              {
        if (!isAuthorized(request)) { request->send(401, "text/plain", "Unauthorized"); return; }
        request->send(200, "application/json", buildStatusJson()); });

    // /reset — optional form param "relay=N" to reset a single relay; omit for all
    server.on("/reset", HTTP_POST, [isAuthorized](AsyncWebServerRequest *request)
              {
        if (!isAuthorized(request)) { request->send(401, "text/plain", "Unauthorized"); return; }
        if (request->hasParam("relay", true)) {
            int idx = request->getParam("relay", true)->value().toInt();
            if (idx < 0 || idx >= (int)NUM_TDS_SENSORS) { request->send(404, "text/plain", "Invalid relay index"); return; }
            if (relayStates[idx] != RelayState::NORMAL) {
                relayStates[idx] = RelayState::NORMAL;
                logEvent(EventType::RESET_APP, idx);
                fireWorkflow(WorkflowEvent::RESTORED, (int8_t)idx, getLastTdsReading(idx));
            }
        } else {
            for (uint8_t i = 0; i < NUM_TDS_SENSORS; i++) {
                if (relayStates[i] != RelayState::NORMAL) {
                    relayStates[i] = RelayState::NORMAL;
                    logEvent(EventType::RESET_APP, i);
                    fireWorkflow(WorkflowEvent::RESTORED, (int8_t)i, getLastTdsReading(i));
                }
            }
        }
        request->send(200, "text/plain", "OK"); });

    // /relay — manually force a relay on or off
    // POST params: index=N  state=on|off
    // Turning on while sensor >= threshold returns 409 Conflict
    server.on("/relay", HTTP_POST, [isAuthorized](AsyncWebServerRequest *request)
              {
        if (!isAuthorized(request)) { request->send(401, "text/plain", "Unauthorized"); return; }
        if (!request->hasParam("index", true) || !request->hasParam("state", true)) {
            request->send(400, "text/plain", "Missing index or state param"); return;
        }
        int idx = request->getParam("index", true)->value().toInt();
        String state = request->getParam("state", true)->value();
        if (idx < 0 || idx >= (int)NUM_TDS_SENSORS) { request->send(404, "text/plain", "Invalid relay index"); return; }
        if (state == "off") {
            relayStates[idx] = RelayState::MANUAL_OFF;
            setRelay(idx, false);
            logEvent(EventType::RELAY_MANUAL_OFF, idx);
            fireWorkflow(WorkflowEvent::MANUAL_OFF, (int8_t)idx, getLastTdsReading(idx));
            request->send(200, "text/plain", "OK");
        } else if (state == "on") {
            if (readTds(idx) >= getThreshold()) { request->send(409, "text/plain", "Sensor above threshold"); return; }
            relayStates[idx] = RelayState::NORMAL;
            fireWorkflow(WorkflowEvent::RESTORED, (int8_t)idx, getLastTdsReading(idx));
            request->send(200, "text/plain", "OK");
        } else {
            request->send(400, "text/plain", "State must be on or off");
        } });

    // /threshold endpoint: GET to read, POST to set
    server.on("/threshold", HTTP_GET, [isAuthorized](AsyncWebServerRequest *request)
              {
        if (!isAuthorized(request)) { request->send(401, "text/plain", "Unauthorized"); return; }
        request->send(200, "text/plain", String(getThreshold())); });
    server.on("/threshold", HTTP_POST, [isAuthorized](AsyncWebServerRequest *request)
              {
        if (!isAuthorized(request)) { request->send(401, "text/plain", "Unauthorized"); return; }
        if (request->hasParam("value", true)) {
            int newThresh = request->getParam("value", true)->value().toInt();
            setThreshold(newThresh);
            logEvent(EventType::THRESHOLD_CHANGED, newThresh);
            fireWorkflow(WorkflowEvent::THRESHOLD, -1, -1);
            request->send(200, "text/plain", "OK");
        } else {
            request->send(400, "text/plain", "Missing value param");
        } });

    // /log endpoint: GET for log, DELETE to clear
    server.on("/log", HTTP_GET, [isAuthorized](AsyncWebServerRequest *request)
              {
        if (!isAuthorized(request)) { request->send(401, "text/plain", "Unauthorized"); return; }
        EventLogEntry buffer[64];
        size_t count = 0;
        getEventLog(buffer, 64, count);
        String json = "[";
        for (size_t i = 0; i < count; i++) {
            if (i > 0) json += ",";
            json += "{\"ts\":" + String((unsigned long)buffer[i].timestamp) + ",\"type\":" + String((int)buffer[i].type) + ",\"val\":" + String(buffer[i].value) + "}";
        }
        json += "]";
        request->send(200, "application/json", json); });
    server.on("/log", HTTP_DELETE, [isAuthorized](AsyncWebServerRequest *request)
              {
        if (!isAuthorized(request)) { request->send(401, "text/plain", "Unauthorized"); return; }
        clearEventLog();
        request->send(200, "text/plain", "Cleared"); });

    // /ping — no auth; used by app discovery to identify this device on the network
    server.on("/ping", HTTP_GET, [](AsyncWebServerRequest *request)
              { request->send(200, "application/json", "{\"device\":\"PostFloodController\",\"version\":\"1.0\"}"); });

    // / — browser landing page; shows device info and links to useful endpoints
    server.on("/", HTTP_GET, [](AsyncWebServerRequest *request)
              {
        String html = "<!DOCTYPE html><html><head><title>PostFlood Controller</title></head><body>"
                      "<h2>PostFlood Electric Controller</h2>"
                      "<p>Device is online.</p>"
                      "<ul>"
                      "<li><a href='/ping'>/ping</a> — device identity</li>"
                      "<li><a href='/wifi-status'>/wifi-status</a> — WiFi state</li>"
                      "<li><a href='/update'>/update</a> — OTA firmware update</li>"
                      "</ul>"
                      "</body></html>";
        request->send(200, "text/html", html); });

    // Catch-all: return 404 for unregistered paths instead of 500
    server.onNotFound([](AsyncWebServerRequest *request)
                      { request->send(404, "text/plain", "Not found"); });

    // /wifi-status — returns current WiFi state; no auth required
    server.on("/wifi-status", HTTP_GET, [](AsyncWebServerRequest *request)
              {
        bool connected = (WiFi.status() == WL_CONNECTED);
        String json = "{";
        json += "\"sta_connected\":" + String(connected ? "true" : "false") + ",";
        json += "\"sta_ssid\":\"" + (connected ? getStaSsid() : String("")) + "\",";
        json += "\"sta_ip\":\"" + (connected ? WiFi.localIP().toString() : String("")) + "\",";
        json += "\"ap_ip\":\"" + WiFi.softAPIP().toString() + "\",";
        json += "\"ap_ssid\":\"" + getApSsid() + "\"";
        json += "}";
        request->send(200, "application/json", json); });

    // /wifi-sta-config — save external WiFi (STA) credentials and reconnect
    server.on("/wifi-sta-config", HTTP_POST, [isAuthorized](AsyncWebServerRequest *request)
              {
        if (!isAuthorized(request)) { request->send(401, "text/plain", "Unauthorized"); return; }
        if (!request->hasParam("ssid", true)) { request->send(400, "text/plain", "Missing ssid param"); return; }
        String ssid = request->getParam("ssid", true)->value();
        String password = request->hasParam("password", true) ? request->getParam("password", true)->value() : "";
        if (ssid.length() == 0) { request->send(400, "text/plain", "ssid cannot be empty"); return; }
        setStaCredentials(ssid, password);
        WiFi.disconnect(false);
        WiFi.begin(ssid.c_str(), password.c_str());
        staConnecting = true;
        lastStaAttemptMs = millis();
        request->send(200, "text/plain", "OK"); });

    // /wifi-ap-config — update the device's own AP credentials
    server.on("/wifi-ap-config", HTTP_POST, [isAuthorized](AsyncWebServerRequest *request)
              {
        if (!isAuthorized(request)) { request->send(401, "text/plain", "Unauthorized"); return; }
        if (!request->hasParam("ssid", true)) { request->send(400, "text/plain", "Missing ssid param"); return; }
        String ssid = request->getParam("ssid", true)->value();
        String password = request->hasParam("password", true) ? request->getParam("password", true)->value() : "";
        if (ssid.length() == 0) { request->send(400, "text/plain", "ssid cannot be empty"); return; }
        if (password.length() > 0 && password.length() < 8) { request->send(400, "text/plain", "AP password must be at least 8 characters or empty"); return; }
        setApCredentials(ssid, password);
        WiFi.softAP(ssid.c_str(), password.c_str());
        request->send(200, "text/plain", "OK"); });

    // /contacts — manage SMS recipient list
    server.on("/contacts", HTTP_GET, [isAuthorized](AsyncWebServerRequest *request)
              {
        if (!isAuthorized(request)) { request->send(401, "text/plain", "Unauthorized"); return; }
        String json = "[";
        int count = getSmsRecipientCount();
        for (int i = 0; i < count; i++) {
            if (i > 0) json += ",";
            json += "\"" + getSmsRecipient(i) + "\"";
        }
        json += "]";
        request->send(200, "application/json", json); });

    server.on("/contacts", HTTP_POST, [isAuthorized](AsyncWebServerRequest *request)
              {
        if (!isAuthorized(request)) { request->send(401, "text/plain", "Unauthorized"); return; }
        if (!request->hasParam("number", true)) { request->send(400, "text/plain", "Missing number param"); return; }
        String num = request->getParam("number", true)->value();
        if (addSmsRecipient(num)) {
            request->send(200, "text/plain", "Added");
        } else {
            request->send(409, "text/plain", "Duplicate or limit reached");
        } });

    server.on("/contacts", HTTP_DELETE, [isAuthorized](AsyncWebServerRequest *request)
              {
        if (!isAuthorized(request)) { request->send(401, "text/plain", "Unauthorized"); return; }
        if (!request->hasParam("number", true)) { request->send(400, "text/plain", "Missing number param"); return; }
        String num = request->getParam("number", true)->value();
        if (removeSmsRecipient(num)) {
            request->send(200, "text/plain", "Removed");
        } else {
            request->send(404, "text/plain", "Number not found");
        } });

    // /sms-config — configure the incoming SMS command keyword
    server.on("/sms-config", HTTP_GET, [isAuthorized](AsyncWebServerRequest *request)
              {
        if (!isAuthorized(request)) { request->send(401, "text/plain", "Unauthorized"); return; }
        request->send(200, "application/json", "{\"command\":\"" + getSmsCommand() + "\"}"); });

    server.on("/sms-config", HTTP_POST, [isAuthorized](AsyncWebServerRequest *request)
              {
        if (!isAuthorized(request)) { request->send(401, "text/plain", "Unauthorized"); return; }
        if (!request->hasParam("command", true)) { request->send(400, "text/plain", "Missing command param"); return; }
        setSmsCommand(request->getParam("command", true)->value());
        request->send(200, "text/plain", "OK"); });

    // /templates — GET all 5 template slots; POST to save one slot; DELETE to clear one slot
    server.on("/templates", HTTP_GET, [isAuthorized](AsyncWebServerRequest *request)
              {
        if (!isAuthorized(request)) { request->send(401, "text/plain", "Unauthorized"); return; }
        auto esc = [](const String &s) -> String {
            String r = s; r.replace("\\", "\\\\"); r.replace("\"", "\\\""); return r;
        };
        String json = "[";
        for (int i = 0; i < MAX_TEMPLATES; i++) {
            if (i > 0) json += ",";
            SmsTemplate t = getTemplate(i);
            json += "{\"index\":" + String(i) + ",\"name\":\"" + esc(t.name) + "\",\"body\":\"" + esc(t.body) + "\"}";
        }
        json += "]";
        request->send(200, "application/json", json); });

    server.on("/template", HTTP_POST, [isAuthorized](AsyncWebServerRequest *request)
              {
        if (!isAuthorized(request)) { request->send(401, "text/plain", "Unauthorized"); return; }
        if (!request->hasParam("index", true) || !request->hasParam("body", true)) {
            request->send(400, "text/plain", "Missing index or body param"); return;
        }
        int idx = request->getParam("index", true)->value().toInt();
        if (idx < 0 || idx >= MAX_TEMPLATES) { request->send(400, "text/plain", "index must be 0-4"); return; }
        String name = request->hasParam("name", true) ? request->getParam("name", true)->value() : "";
        String body = request->getParam("body", true)->value();
        if (body.length() > 160) { request->send(400, "text/plain", "body exceeds 160 characters"); return; }
        setTemplate(idx, name, body);
        request->send(200, "text/plain", "OK"); });

    server.on("/template", HTTP_DELETE, [isAuthorized](AsyncWebServerRequest *request)
              {
        if (!isAuthorized(request)) { request->send(401, "text/plain", "Unauthorized"); return; }
        if (!request->hasParam("index", true)) { request->send(400, "text/plain", "Missing index param"); return; }
        int idx = request->getParam("index", true)->value().toInt();
        if (idx < 0 || idx >= MAX_TEMPLATES) { request->send(400, "text/plain", "index must be 0-4"); return; }
        clearTemplate(idx);
        request->send(200, "text/plain", "Cleared"); });

    // /workflows — GET all 4 workflow rules; POST to update one
    server.on("/workflows", HTTP_GET, [isAuthorized](AsyncWebServerRequest *request)
              {
        if (!isAuthorized(request)) { request->send(401, "text/plain", "Unauthorized"); return; }
        String json = "[";
        for (int i = 0; i < NUM_WORKFLOW_EVENTS; i++) {
            if (i > 0) json += ",";
            WorkflowRule r = getWorkflow((WorkflowEvent)i);
            json += "{\"event\":\"" + String(WORKFLOW_EVENT_KEYS[i]) + "\",\"enabled\":" +
                    (r.enabled ? "true" : "false") + ",\"template\":" + String(r.templateIndex) + "}";
        }
        json += "]";
        request->send(200, "application/json", json); });

    server.on("/workflow", HTTP_POST, [isAuthorized](AsyncWebServerRequest *request)
              {
        if (!isAuthorized(request)) { request->send(401, "text/plain", "Unauthorized"); return; }
        if (!request->hasParam("event", true) || !request->hasParam("enabled", true) || !request->hasParam("template", true)) {
            request->send(400, "text/plain", "Missing event, enabled, or template param"); return;
        }
        String evtStr = request->getParam("event", true)->value();
        int evtIdx = workflowEventIndex(evtStr);
        if (evtIdx < 0) { request->send(400, "text/plain", "Unknown event"); return; }
        bool enabled = request->getParam("enabled", true)->value() != "0";
        int8_t tmplIdx = (int8_t)request->getParam("template", true)->value().toInt();
        if (tmplIdx < -1 || tmplIdx >= MAX_TEMPLATES) { request->send(400, "text/plain", "template index out of range"); return; }
        setWorkflow((WorkflowEvent)evtIdx, enabled, tmplIdx);
        request->send(200, "text/plain", "OK"); });

    // /sms-provider — GET or POST the active SMS provider ("simcom" or "api")
    server.on("/sms-provider", HTTP_GET, [isAuthorized](AsyncWebServerRequest *request)
              {
        if (!isAuthorized(request)) { request->send(401, "text/plain", "Unauthorized"); return; }
        request->send(200, "application/json", "{\"provider\":\"" + getSmsProvider() + "\"}"); });

    server.on("/sms-provider", HTTP_POST, [isAuthorized](AsyncWebServerRequest *request)
              {
        if (!isAuthorized(request)) { request->send(401, "text/plain", "Unauthorized"); return; }
        if (!request->hasParam("provider", true)) { request->send(400, "text/plain", "Missing provider param"); return; }
        String p = request->getParam("provider", true)->value();
        if (p != "simcom" && p != "api") { request->send(400, "text/plain", "provider must be simcom or api"); return; }
        setSmsProvider(p);
        request->send(200, "text/plain", "OK"); });

    // /skysms-key — write-only; GET returns only whether a key is set (never the key itself)
    server.on("/skysms-key", HTTP_GET, [isAuthorized](AsyncWebServerRequest *request)
              {
        if (!isAuthorized(request)) { request->send(401, "text/plain", "Unauthorized"); return; }
        bool configured = getSkySmsApiKey().length() > 0;
        request->send(200, "application/json", String("{\"configured\":") + (configured ? "true" : "false") + "}"); });

    server.on("/skysms-key", HTTP_POST, [isAuthorized](AsyncWebServerRequest *request)
              {
        if (!isAuthorized(request)) { request->send(401, "text/plain", "Unauthorized"); return; }
        if (!request->hasParam("key", true)) { request->send(400, "text/plain", "Missing key param"); return; }
        String k = request->getParam("key", true)->value();
        if (k.length() == 0) { request->send(400, "text/plain", "key cannot be empty"); return; }
        setSkySmsApiKey(k);
        request->send(200, "text/plain", "OK"); });

    // /relay-names — GET returns all relay names as JSON array, POST sets all names
    server.on("/relay-names", HTTP_GET, [isAuthorized](AsyncWebServerRequest *request)
              {
        if (!isAuthorized(request)) { request->send(401, "text/plain", "Unauthorized"); return; }
        String json = "[";
        for (int i = 0; i < NUM_RELAYS; i++) {
            if (i > 0) json += ",";
            json += "\"" + getRelayName(i) + "\"";
        }
        json += "]";
        request->send(200, "application/json", json); });

    server.on("/relay-names", HTTP_POST, [isAuthorized](AsyncWebServerRequest *request)
              {
        if (!isAuthorized(request)) { request->send(401, "text/plain", "Unauthorized"); return; }
        // Expect params: name0, name1, name2, name3
        String names[NUM_RELAYS];
        bool hasAll = true;
        for (int i = 0; i < NUM_RELAYS; i++) {
            String paramName = "name" + String(i);
            if (!request->hasParam(paramName, true)) {
                hasAll = false;
                break;
            }
            names[i] = request->getParam(paramName, true)->value();
        }
        if (!hasAll) { request->send(400, "text/plain", "Missing name parameters (name0-name3)"); return; }
        setAllRelayNames(names, NUM_RELAYS);
        request->send(200, "text/plain", "OK"); });

    // WebSocket /ws — auth via query param: ws://ip/ws?key=<apikey>
    ws.onEvent([](AsyncWebSocket *server, AsyncWebSocketClient *client,
                  AwsEventType type, void *arg, uint8_t *data, size_t len)
               {
        if (type == WS_EVT_CONNECT) {
            // arg is the AsyncWebServerRequest* of the HTTP upgrade handshake
            AsyncWebServerRequest *request = (AsyncWebServerRequest *)arg;
            String keyParam;
            if (request->hasParam("key")) {
                keyParam = request->getParam("key")->value();
            }
            if (keyParam != getApiKey()) {
                client->close(1008, "Unauthorized");
                Serial.printf("[WS] Client %u rejected — bad key\n", client->id());
            } else {
                Serial.printf("[WS] Client %u connected\n", client->id());
            }
        } else if (type == WS_EVT_DISCONNECT) {
            Serial.printf("[WS] Client %u disconnected\n", client->id());
        } });
    server.addHandler(&ws);

    DefaultHeaders::Instance().addHeader("Access-Control-Allow-Origin", "*");

    // ElegantOTA — browse to http://<ip>/update to upload a new firmware .bin
    ElegantOTA.begin(&server, "admin", "ota-password");

    // OTA Event Callbacks
    ElegantOTA.onStart([]()
                       {
        Serial.println("[OTA] Update started!");
        // Optionally: Turn off relays during update for safety
        for (uint8_t i = 0; i < NUM_TDS_SENSORS; i++) {
            setRelay(i, false);
        } });

    ElegantOTA.onProgress([](size_t current, size_t final)
                          {
        static unsigned long lastPrint = 0;
        unsigned long now = millis();
        // Print progress every 2 seconds to avoid spam
        if (now - lastPrint > 2000) {
            lastPrint = now;
            Serial.printf("[OTA] Progress: %u%%\n", (current * 100) / final);
        } });

    ElegantOTA.onEnd([](bool success)
                     {
        if (success) {
            Serial.println("[OTA] Update successful! Rebooting...");
            delay(1000);
            ESP.restart();
        } else {
            Serial.println("[OTA] Update failed!");
        } });

    server.begin();

    Serial.println("Server started.");
}

void loop()
{
    ElegantOTA.loop();
    checkButton();
    maintainWifi();

    // Check for incoming SMS commands every 10 seconds
    static unsigned long lastSmsCheckTime = 0;
    unsigned long nowMs = millis();
    if (nowMs - lastSmsCheckTime >= 10000)
    {
        lastSmsCheckTime = nowMs;
        checkIncomingSms();
    }

    unsigned long now = millis();
    if (now - lastReadTime < READ_INTERVAL_MS)
        return;
    lastReadTime = now;

    int threshold = getThreshold();

    for (uint8_t i = 0; i < NUM_TDS_SENSORS; i++)
    {
        int tdsValue = readTds(i);
        bool waterPresent = (tdsValue >= threshold);

        if (relayStates[i] == RelayState::NORMAL)
        {
            if (waterPresent)
            {
                relayStates[i] = RelayState::LOCKED_OFF;
                setRelay(i, false);
                logEvent(EventType::IMMERSION_DETECTED, tdsValue);
                logEvent(EventType::RELAY_OFF, i);
                fireWorkflow(WorkflowEvent::FLOOD, (int8_t)i, tdsValue);
                Serial.printf("[ALERT] Sensor %d: %d ppm — Relay %d LOCKED OFF\n", i + 1, tdsValue, i + 1);
            }
            else
            {
                setRelay(i, true);
            }
        }
        else if (relayStates[i] == RelayState::LOCKED_OFF)
        {
            setRelay(i, false);
        }
        else if (relayStates[i] == RelayState::MANUAL_OFF)
        {
            setRelay(i, false);
            // Safety: if immersion is detected while relay is manually off, escalate to LOCKED_OFF
            if (waterPresent)
            {
                relayStates[i] = RelayState::LOCKED_OFF;
                logEvent(EventType::IMMERSION_DETECTED, tdsValue);
                logEvent(EventType::RELAY_OFF, i);
                Serial.printf("[SAFETY] Sensor %d: %d ppm — MANUAL_OFF escalated to LOCKED_OFF\n", i + 1, tdsValue);
            }
        }

        Serial.printf("TDS %d: %d ppm | State: %s\n", i + 1, tdsValue,
                      relayStates[i] == RelayState::NORMAL       ? "NORMAL"
                      : relayStates[i] == RelayState::LOCKED_OFF ? "LOCKED_OFF"
                                                                 : "MANUAL_OFF");
    }

    // Broadcast real-time status to all connected WebSocket clients at 1 s
    // regardless of the 100 ms sensor-poll cadence.
    if (ws.count() > 0 && (now - lastBroadcastTime >= BROADCAST_INTERVAL_MS))
    {
        lastBroadcastTime = now;
        ws.textAll(buildStatusJson());
        ws.cleanupClients();
    }
}
