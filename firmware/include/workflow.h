#pragma once
#include <Arduino.h>

#define MAX_TEMPLATES 5
#define NUM_WORKFLOW_EVENTS 4

// Events that can trigger an automated SMS notification
enum class WorkflowEvent
{
    FLOOD = 0,      // Water detected on an outlet
    RESTORED = 1,   // Outlet turned back on after flood or manual-off
    MANUAL_OFF = 2, // Outlet forced off via the app
    THRESHOLD = 3   // Flood detection threshold changed
};

// Human-readable key strings for each event (e.g. "flood") — index matches enum value
extern const char *const WORKFLOW_EVENT_KEYS[NUM_WORKFLOW_EVENTS];

struct SmsTemplate
{
    String name; // Short label shown in the app
    String body; // Message body, may contain {{placeholders}}
};

struct WorkflowRule
{
    bool enabled;
    int8_t templateIndex; // 0-4 = template slot; -1 = no template selected
};

// Initialize workflow system: loads from NVS, writes factory defaults on first boot.
// Call once after loadConfig() in setup().
void workflowInit();

// Template CRUD
SmsTemplate getTemplate(int index);
bool setTemplate(int index, const String &name, const String &body); // false if invalid
void clearTemplate(int index);

// Workflow rule CRUD
WorkflowRule getWorkflow(WorkflowEvent event);
void setWorkflow(WorkflowEvent event, bool enabled, int8_t templateIndex);

// Convert event key string ("flood", "restored", …) → event index, or -1 if not found
int workflowEventIndex(const String &key);

// Fire a workflow: resolve the template body with runtime values and send SMS to all recipients.
//   outletIndex  : 0-based outlet number (pass -1 for events not tied to a specific outlet)
//   contextValue : TDS reading for relay events; -1 if not applicable
void fireWorkflow(WorkflowEvent event, int8_t outletIndex, int contextValue);
