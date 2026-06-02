# Post-Flood Electric Controller — System Flowcharts

These diagrams show how the **Post-Flood Electric Controller (PFEC)** system works —
from the moment the device turns on, to detecting flood water, sending alerts,
and allowing a user to safely restore power through the mobile app.

---

## Diagram 1: System Startup

What the device does step-by-step when it is first powered on.

```mermaid
flowchart TD
    A([Device Powered On]) --> B[Load Saved Settings\nFlood Level, WiFi, Contacts, Security Key]
    B --> C[Initialize Water Sensors]
    C --> D[Initialize Power Relay Module]
    D --> E[Turn OFF All Outlets\nSafety Precaution on Boot]
    E --> F[Set All Outlets to Active State]
    F --> G[Start Device Hotspot\nAddress: 192.168.4.1]
    G --> H{Home WiFi\nCredentials Saved?}
    H -- Yes --> I[Connect to Home WiFi\nin Background]
    H -- No --> J[Run in Hotspot-Only Mode]
    I --> K[Start GSM Module\nfor SMS Alerts]
    J --> K
    K --> L{GSM Module\nResponding?}
    L -- Yes --> M[SMS Alerts Enabled]
    L -- No --> N[SMS Disabled\nSystem Still Works Normally]
    M --> O[Start Web Server\nfor Mobile App Communication]
    N --> O
    O --> P([Begin Monitoring Loop])
```

---

## Diagram 2: Main Monitoring Loop

The device continuously runs this cycle. Three tasks happen at different intervals.

```mermaid
flowchart TD
    A([Loop Starts]) --> B[Handle Remote\nFirmware Update Requests]
    B --> C[Check Reset Button]
    C --> D[Maintain WiFi Connection]
    D --> E{10 Seconds Passed\nfor SMS Check?}
    E -- Yes --> F[Check Inbox for\nNew SMS Messages]
    F --> G{Status Request\nReceived?}
    G -- Yes --> H[Reply with\nCurrent Outlet Status]
    G -- No --> I[Delete Read Messages]
    H --> I
    I --> J{100 ms Passed\nfor Sensor Check?}
    E -- No --> J
    J -- No --> K{1 Second Passed\nfor App Update?}
    J -- Yes --> L[Read All Water Sensors\nSee Diagram 3]
    L --> K
    K -- Yes --> M[Send Live Status\nto Mobile App]
    M --> A
    K -- No --> A
```

---

## Diagram 3: Flood Detection and Outlet Control

This runs for each of the 3 water sensors every 100 milliseconds.

```mermaid
flowchart TD
    A([Check Sensor N]) --> B[Read Water Level\nAverage of 8 Readings]
    B --> C{Current\nOutlet State?}

    C -- Active --> D{Water Level\nAt or Above Limit?}
    D -- No --> E[Keep Outlet ON\nPower Flows Normally]
    E --> Z([Move to Next Sensor])
    D -- Yes --> F[Cut Power to Outlet\nWithin 100 ms]
    F --> G[Lock Outlet in OFF State]
    G --> H[Save Event to Log]
    H --> I[Send SMS Alert\nto All Saved Contacts]
    I --> Z

    C -- Locked OFF --> J[Keep Outlet OFF\nNo Automatic Restore]
    J --> Z

    C -- Manually OFF --> K{Water Level\nAt or Above Limit?}
    K -- No --> L[Keep Outlet OFF]
    L --> Z
    K -- Yes --> M[Escalate to Locked OFF\nSafety Override]
    M --> H
```

---

## Diagram 4: Outlet Power States

Each controlled outlet can only be in one of three states at any given time.

```mermaid
stateDiagram-v2
    state "ACTIVE — Power is ON" as Active
    state "LOCKED OFF — Flood Detected, Power Cut" as LockedOff
    state "MANUALLY OFF — Turned Off by User" as ManuallyOff

    [*] --> Active : Device boots up

    Active --> LockedOff : Water level reaches limit\n(SMS alert sent automatically)
    ManuallyOff --> LockedOff : Water detected while off\n(safety override)

    LockedOff --> Active : User resets the outlet\n(sensor must read safe first)
    ManuallyOff --> Active : User re-enables the outlet\n(sensor must read safe first)

    Active --> ManuallyOff : User forces outlet OFF\nvia mobile app
```

---

## Diagram 5: Reset Button on the Device

The physical button on the device supports two actions depending on how long it is held.

```mermaid
flowchart TD
    A([Button is Pressed]) --> B[Start Counting\nHow Long Button is Held]
    B --> C{Held for\n5 or More Seconds?}

    C -- No — Released Early --> D[Short Press Action]
    D --> E[Restore All Locked Outlets\nBack to Active]
    E --> F[Record Reset Event in Log]
    F --> G([Done])

    C -- Yes — Still Held --> H[Long Press Action]
    H --> I[Reset WiFi to Factory Defaults]
    I --> J[Restore Default Hotspot Name\nPostFlood-AP / postflood123]
    J --> K[Remove Saved Home WiFi]
    K --> L[Restart Device Hotspot]
    L --> G
```

---

## Diagram 6: Full Flood Event — Detection to Recovery

The complete sequence of events from the moment water is detected to full power restoration.

```mermaid
flowchart TD
    A([Flood Water Reaches Outlet Area]) --> B[Water Sensor Detects\nHigh Water Conductivity]
    B --> C{Reading At or Above\nFlood Detection Level?}
    C -- No --> D([Normal Operation Continues])
    C -- Yes --> E[Cut Power to Outlet\nWithin 100 ms]
    E --> F[Lock Outlet in OFF State]
    F --> G[Save Event to System Log]
    G --> H[Send SMS Alert to\nAll Saved Contacts]
    H --> I[Mobile App Shows\nOutlet as LOCKED]
    I --> J([User is Notified via SMS and App])

    J --> K[Flood Water Recedes]
    K --> L[User Replaces\nFlood-Damaged Outlet]
    L --> M{Sensor Reading\nBack Below Safe Level?}
    M -- No --> N[Wait for Area to Dry]
    N --> M
    M -- Yes --> O{How Will User Reset?}

    O -- Via Mobile App --> P[Tap Restore Button\non Home Screen]
    O -- Via Physical Button --> Q[Short Press\nReset Button on Device]

    P --> R[Outlet Returns to ACTIVE]
    Q --> R
    R --> S[Power Restored to Outlet]
    S --> T([Normal Operation Resumes])
```

---

## Diagram 7: Mobile App — Connection and Navigation

How the user connects to the device and navigates the mobile application.

```mermaid
flowchart TD
    A([Open Mobile App]) --> B[Load Saved Device Address\nand Security Key]
    B --> C[Try Connecting to Device]
    C --> D{Device Reachable?}
    D -- Yes --> E[Open Home Screen\nLive Monitoring]
    D -- No --> F[Try Hotspot Address\n192.168.4.1]
    F --> G{Connected via\nDevice Hotspot?}
    G -- Yes --> E
    G -- No --> H[Show Connection Error\nCheck Device Power and WiFi]

    E --> I[View Outlet Status\nand Sensor Readings in Real-Time]
    I --> J{User Action?}

    J -- Restore Outlet --> K[Double Confirmation\nSafety Check Dialog]
    K --> L[Send Restore Command\nto Device]
    L --> I

    J -- Force Outlet OFF --> M[Send Force-Off Command\nto Device]
    M --> I

    J -- Change Flood\nDetection Level --> N[Threshold Screen\nEnter New Value in ppm]
    N --> O[Save New Level to Device]
    O --> I

    J -- Manage SMS\nContacts --> P[Contacts Screen\nAdd or Remove Phone Numbers]
    P --> I

    J -- View Event History --> Q[Event Log Screen\nView Past Flood Events]
    Q --> R{Clear\nLog?}
    R -- Yes --> S[Delete All Log Entries\non Device]
    S --> I
    R -- No --> I

    J -- WiFi Settings --> T[WiFi Setup Screen]
    T --> U[Change Home WiFi\nor Hotspot Settings]
    U --> I
```

---

## Diagram 8: SMS Alert and Incoming Message Handling

How the system sends flood alerts and responds to incoming SMS status requests.

```mermaid
flowchart TD
    A([Flood Detected on Outlet N]) --> B{Any Phone Numbers\nSaved as Contacts?}
    B -- No --> C([No Alert Sent])
    B -- Yes --> D[Compose Message:\nAlert - Outlet N is drowned in water]
    D --> E[Send SMS to Contact 1]
    E --> F{More Contacts\nin the List?}
    F -- Yes --> G[Send SMS to Next Contact]
    G --> F
    F -- No --> H([All Alerts Sent])

    I([Every 10 Seconds]) --> J[Ask GSM Module\nfor Unread Messages]
    J --> K{Any New\nMessages?}
    K -- No --> L([Wait for Next Check])
    K -- Yes --> M{Does Message Match\nthe Status Command?}
    M -- Yes --> N[Build Current Status Reply\nOutlet states and sensor readings]
    N --> O[Send Reply SMS\nto the Sender]
    O --> P[Delete Message\nfrom Inbox]
    P --> L
    M -- No --> P
```
