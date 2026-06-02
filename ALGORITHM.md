# Post-Flood Electric Controller — System Algorithm

## Overview

The system automatically cuts power to electrical outlets when it detects flood water,
sends SMS alerts, and allows remote monitoring and control via an Android app.

**Hardware components:**

- ESP32 microcontroller
- 3× TDS (water conductivity) sensors → detect flood water
- 4-channel relay module → control electrical outlets
- SIM800L GSM modem → send/receive SMS
- Reset button → manual relay restore or factory WiFi reset

---

## Part 1: Firmware (Hardware)

### 1.1 Startup / `setup()`

```
BEGIN SETUP
  Load saved config from flash memory (threshold, API key, WiFi credentials, SMS contacts)
  Initialize TDS sensors (set ADC pins, configure full voltage range)
  Initialize relay module (set all 4 relay pins as OUTPUT)
  Turn ALL relays OFF                     ← safety-first: power is cut on boot
  Set all relay states to NORMAL
  Configure reset button pin (INPUT with pull-up)

  Start WiFi in AP+STA hybrid mode:
    Always start the device's own hotspot (AP) immediately
      → reachable at 192.168.4.1 from the start
    IF saved external WiFi credentials exist:
      Begin connecting to external WiFi (STA) in background
    ELSE:
      Run in AP-only mode

  Start mDNS (device discoverable as "postflood-ctrl.local")
  Initialize SIM800L modem:
    Pulse PWR_KEY to power on the module
    Probe baud rate (try 9600, then 115200, 57600, 38400, 19200, 4800)
    IF no response on any baud rate:
      Log error, disable SMS (system continues without SMS)
    ELSE:
      Set text-mode SMS (AT+CMGF=1)
      Clear read messages from inbox
      Mark modem as ready

  Register HTTP API endpoints (see Section 1.3)
  Register WebSocket endpoint at /ws
  Start web server on port 80
  Start OTA (over-the-air firmware update) service at /update
END SETUP
```

---

### 1.2 Main Loop / `loop()`

The loop runs continuously and handles three independent timing tracks:

```
BEGIN LOOP (runs forever)

  Handle OTA update requests (non-blocking)
  Check reset button state (see Section 1.4)
  Maintain WiFi connection (see Section 1.5)

  ── SMS Check (every 10 seconds) ────────────────────────────────────────────
  IF 10 seconds have elapsed since last SMS check:
    Poll SIM800L for unread SMS messages
    FOR each unread message:
      IF message body matches the configured SMS command keyword:
        Reply to sender with current relay/sensor status
      Delete the message from modem inbox

  ── Sensor Poll (every 100 ms) ──────────────────────────────────────────────
  IF 100 ms have elapsed since last sensor read:
    Read current threshold from config
    FOR each TDS sensor (0, 1, 2):
      tdsValue ← average of 8 ADC readings from that sensor pin
      waterDetected ← (tdsValue >= threshold)

      SWITCH relay state:
        CASE NORMAL:
          IF waterDetected:
            Set relay state → LOCKED_OFF
            Turn relay OFF (cut power to outlet)
            Log event: IMMERSION_DETECTED with tdsValue
            Log event: RELAY_OFF with sensor index
            Send SMS alert to all saved contacts:
              Message: "Alert: Outlet N is drowned in water"
          ELSE:
            Turn relay ON (power flows normally)

        CASE LOCKED_OFF:
          Keep relay OFF (cannot be re-enabled automatically)

        CASE MANUAL_OFF:
          Keep relay OFF
          IF waterDetected:              ← escalate: flood found while manually off
            Set relay state → LOCKED_OFF
            Log event: IMMERSION_DETECTED
            Log event: RELAY_OFF

  ── WebSocket Broadcast (every 1 second) ────────────────────────────────────
  IF any WebSocket clients are connected AND 1 second has elapsed:
    Build JSON status payload:
      { relays: [1/0, ...], states: ["NORMAL"/"LOCKED_OFF"/"MANUAL_OFF", ...],
        tds: [val1, val2, val3] }
    Broadcast payload to all connected WebSocket clients
    Clean up disconnected clients

END LOOP
```

---

### 1.3 HTTP API Endpoints

All endpoints except `/ping`, `/wifi-status`, and `/` require the header `X-API-Key: <key>`.

| Endpoint           | Method | Action                                                                        |
| ------------------ | ------ | ----------------------------------------------------------------------------- |
| `/ping`            | GET    | Returns device identity (no auth needed — used for discovery)                 |
| `/status`          | GET    | Returns current relay states, state strings, and TDS readings as JSON         |
| `/reset`           | POST   | Resets all (or one) LOCKED_OFF/MANUAL_OFF relay(s) back to NORMAL             |
| `/relay`           | POST   | Manually force a relay ON or OFF (turns ON only if sensor is below threshold) |
| `/threshold`       | GET    | Returns the current TDS threshold value                                       |
| `/threshold`       | POST   | Sets a new TDS threshold value                                                |
| `/log`             | GET    | Returns the in-memory event log as JSON                                       |
| `/log`             | DELETE | Clears the event log                                                          |
| `/contacts`        | GET    | Returns the list of SMS recipient phone numbers                               |
| `/contacts`        | POST   | Adds a phone number to the SMS recipient list                                 |
| `/contacts`        | DELETE | Removes a phone number from the SMS recipient list                            |
| `/sms-config`      | GET    | Returns the configured incoming SMS command keyword                           |
| `/sms-config`      | POST   | Updates the SMS command keyword                                               |
| `/wifi-status`     | GET    | Returns current AP and STA WiFi state (no auth needed)                        |
| `/wifi-sta-config` | POST   | Saves external WiFi credentials and begins reconnecting                       |
| `/wifi-ap-config`  | POST   | Changes the device's own hotspot SSID and password                            |
| `/update`          | GET    | OTA firmware update page (browser-based)                                      |

---

### 1.4 Reset Button Logic

```
BEGIN checkButton() (called every loop iteration)

  Read current button pin state (LOW = pressed, HIGH = released)

  IF button just pressed (HIGH → LOW transition):
    Record press start time
    Clear long-press flag

  IF button is held AND held for >= 5 seconds AND long-press not yet handled:
    ── Long Press: Factory WiFi Reset ─────────────────────────────────────
    Set long-press handled flag
    Reset AP credentials to defaults ("PostFlood-AP" / "postflood123")
    Clear saved external WiFi (STA) credentials
    Restart hotspot with default credentials

  IF button just released (LOW → HIGH) AND long-press was NOT triggered:
    ── Short Press: Relay Restore ─────────────────────────────────────────
    FOR each relay:
      IF relay state is NOT NORMAL:
        Set relay state → NORMAL
        Log event: RESET_BUTTON

END checkButton()
```

---

### 1.5 WiFi Maintenance

```
BEGIN maintainWifi() (called every loop iteration)

  IF STA just connected (flag set by WiFi event callback):
    Restart mDNS so the device is discoverable on the external network

  IF external WiFi credentials are configured
  AND device is currently disconnected
  AND not already attempting to connect
  AND 30 seconds have passed since last attempt:
    Begin reconnecting to external WiFi

END maintainWifi()
```

---

### 1.6 Relay State Machine

Each relay has exactly one of three states:

```
NORMAL      → Relay ON (power flows); auto-control active
LOCKED_OFF  → Relay OFF; locked by flood detection; requires explicit reset
MANUAL_OFF  → Relay OFF; turned off by user via app or API

Transitions:
  NORMAL      ──[sensor >= threshold]──► LOCKED_OFF  (sends SMS alert)
  MANUAL_OFF  ──[sensor >= threshold]──► LOCKED_OFF  (safety escalation)
  LOCKED_OFF  ──[app/button reset]────► NORMAL       (only if sensor < threshold)
  MANUAL_OFF  ──[app re-enable]───────► NORMAL       (only if sensor < threshold)
  NORMAL      ──[app force-off]───────► MANUAL_OFF
```

---

## Part 2: Android App (Software)

### 2.1 App Startup & Device Discovery

```
BEGIN App Launch

  Load saved device IP and API key from secure storage
    IF no IP saved: use default "http://192.168.1.18"
    IF no API key saved: use default "changeme"

  FUNCTION resolveDeviceIP():
    Try connecting to stored IP via /ping
    IF response matches PostFloodController:
      Use stored IP
    ELSE try fallback AP address (http://192.168.4.1):
      IF successful:
        Save AP address as new stored IP
        Use AP address
      ELSE:
        Return stored IP (let the screen show the connection error)

END App Launch
```

---

### 2.2 Home Screen (Real-Time Monitoring)

```
BEGIN HomeScreen

  On screen focus:
    Fetch current threshold from device
    Fetch relay custom names from local storage
    Open WebSocket connection to ws://<device-ip>/ws?key=<api-key>

  WebSocket lifecycle:
    ON connect:
      Mark status as "connected"
    ON message received:
      Parse JSON: { relays, states, tds }
      Update displayed relay cards and sensor bars
    ON disconnect / error:
      Mark status as "reconnecting"
      Wait 5 seconds, then attempt to reconnect
    ON screen blur (leave screen):
      Close WebSocket, cancel reconnect timer

  Display for each relay (0–3):
    Card color: GREEN if NORMAL, RED if LOCKED_OFF or MANUAL_OFF
    Status label: "ACTIVE" | "LOCKED" | "FORCED OFF"
    IF LOCKED:
      Show warning: "Replace convenience outlet before restoring power"
      Show "Restore" button (disabled if sensor still above threshold)
    IF FORCED OFF:
      Show "Re-enable" button (disabled if sensor still above threshold)
    IF NORMAL:
      Show "Force Off" button

  Display for each TDS sensor (0–2):
    Show raw value in ppm
    Show progress bar: GREEN < 80% of threshold, ORANGE 80–99%, RED >= threshold

  User actions:
    Restore relay:
      POST /reset with relay index
      Wait for next WebSocket update
    Force relay off:
      POST /relay with index and state=off
    Re-enable relay:
      POST /relay with index and state=on
      IF device returns 409 (sensor above threshold): show error

END HomeScreen
```

---

### 2.3 Threshold Screen

```
BEGIN ThresholdScreen

  On load:
    GET /threshold → display current value in ppm

  User enters a new value (0–2000 ppm):
    Validate: must be a whole number within range
    Show color-coded bar: GREEN (low) → ORANGE (medium) → RED (high)
    On "Save Threshold":
      POST /threshold with value
      IF success: update displayed current value
      IF error: show error message (timeout, unauthorized, etc.)

END ThresholdScreen
```

---

### 2.4 Contacts Screen (SMS Recipients)

```
BEGIN ContactsScreen

  On screen focus:
    GET /contacts → load list of phone numbers
    GET /sms-config → load configured SMS command keyword

  Display list of saved phone numbers
    Each row has a "Remove" button:
      DELETE /contacts with phone number

  Add new number form:
    User enters phone number (e.g. "+639XXXXXXXXX")
    On "Add":
      POST /contacts with number
      IF 409 (duplicate or max reached): show error
      ELSE: refresh contacts list

  SMS Command section:
    User edits the command keyword
    On "Save Command":
      POST /sms-config with command string

  (Optional) Device Discovery:
    Scan local network for devices responding to /ping
    Show discovered IPs for selection

END ContactsScreen
```

---

### 2.5 Wi-Fi Setup Screen

```
BEGIN WiFiSetupScreen

  On load:
    GET /wifi-status → display current AP and STA connection info
      (AP IP, AP SSID, STA IP, STA SSID, connected yes/no)
    If device unreachable on stored IP, fall back to 192.168.4.1

  External WiFi (STA) section:
    User enters home/office WiFi SSID and password
    On "Save & Connect":
      Validate SSID is not empty
      POST /wifi-sta-config with ssid and password
      Device begins connecting (may take several seconds)

  Device Hotspot (AP) section:
    User enters new hotspot name and password
    On "Save Hotspot Settings":
      Validate SSID not empty, password >= 8 chars or empty
      POST /wifi-ap-config with ssid and password
      Device restarts its hotspot with new credentials

END WiFiSetupScreen
```

---

### 2.6 Event Log Screen

```
BEGIN LogScreen

  On load:
    GET /log → retrieve array of event entries
    Display in reverse-chronological order (most recent first)

  Each log entry shows:
    Event type icon and label:
      💧 Immersion Detected  (type 0)
      ⚡ Relay Cut Off       (type 1)
      📱 Reset via App       (type 2)
      🔘 Reset via Button    (type 3)
      ⚙️ Threshold Changed   (type 4)
      🔒 Relay Forced Off    (type 5)
    Uptime timestamp (time since device last booted)
    Value: sensor index (for relay events) or new ppm value (for threshold event)

  "Clear Log" button:
    DELETE /log → wipe all entries on device

END LogScreen
```

---

### 2.7 Reset Screen

```
BEGIN ResetScreen

  "Restore All Relays" button triggers a two-step confirmation:

  Step 1 — Confirm intent:
    Alert: "This will re-enable all locked-off relays.
            Only proceed once flood water has receded and it is safe to restore power."
    Options: [Cancel] [Continue]

  Step 2 — Outlet replacement check:
    Alert: "Have the flood-damaged outlet(s) already been replaced?
            It is unsafe to restore power through a flood-damaged outlet."
    Options: [Cancel] [Yes, Proceed]

  IF user confirms both steps:
    POST /reset (no relay param → resets all)
    Show success or error message

END ResetScreen
```

---

## Part 3: End-to-End Flood Event Flow

```
1. DETECTION
   Sensor N reads TDS value >= threshold (flood water present)

2. AUTOMATIC RESPONSE (firmware, within 100 ms)
   Relay N state → LOCKED_OFF
   Outlet N power is cut immediately
   Event logged: IMMERSION_DETECTED, RELAY_OFF

3. SMS ALERT (firmware, within ~1 second)
   SIM800L sends: "Alert: Outlet N is drowned in water"
   to all saved phone numbers

4. APP NOTIFICATION (within 1 second)
   Home screen WebSocket receives updated status
   Relay card turns RED and shows "LOCKED" label
   Warning message shown: "Replace convenience outlet before restoring power"

5. RECOVERY (manual, after flood recedes)
   User physically replaces the flood-damaged outlet
   User confirms sensor is below threshold (sensor bar shown on Home screen)
   User resets relay via:
     a. App: Restore button on Home screen, OR Reset screen (double confirmation)
     b. Physical button: short press on device

6. RESTORATION
   Relay N state → NORMAL
   Outlet N power is restored
   Event logged: RESET_APP or RESET_BUTTON
   Home screen card returns to GREEN "ACTIVE"
```
