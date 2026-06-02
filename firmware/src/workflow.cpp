#include "workflow.h"
#include "config.h"
#include "relay_state.h"
#include "sms_module.h"
#include "event_log.h"
#include <Preferences.h>

// Import relay name function from config
extern String getRelayName(int index);

// ---------------------------------------------------------------------------
// Static storage
// ---------------------------------------------------------------------------

const char *const WORKFLOW_EVENT_KEYS[NUM_WORKFLOW_EVENTS] = {
    "flood", "restored", "manual_off", "threshold"};

static SmsTemplate templates[MAX_TEMPLATES];
static WorkflowRule workflows[NUM_WORKFLOW_EVENTS];

// ---------------------------------------------------------------------------
// Default data — written to NVS once on first boot
// ---------------------------------------------------------------------------

static void writeDefaults(Preferences &prefs)
{
    // Templates
    prefs.putString("t0n", "Flood Alert");
    prefs.putString("t0b", "ALERT: Outlet {{outlet}} is flooded! TDS: {{tds}} ppm. Power cut off.");
    prefs.putString("t1n", "Outlet Restored");
    prefs.putString("t1b", "Outlet {{outlet}} has been restored. TDS: {{tds}} ppm.");
    prefs.putString("t2n", "Manual Off");
    prefs.putString("t2b", "Outlet {{outlet}} was manually turned off via the app.");
    prefs.putString("t3n", "Threshold Changed");
    prefs.putString("t3b", "Flood detection threshold changed to {{threshold}} ppm.");
    prefs.putString("t4n", "");
    prefs.putString("t4b", "");

    // Workflow rules — only FLOOD enabled by default
    prefs.putBool("w0e", true);
    prefs.putChar("w0t", 0);
    prefs.putBool("w1e", false);
    prefs.putChar("w1t", 1);
    prefs.putBool("w2e", false);
    prefs.putChar("w2t", 2);
    prefs.putBool("w3e", false);
    prefs.putChar("w3t", 3);

    prefs.putBool("wfInit", true);
    Serial.println("[WF] Defaults written");
}

// ---------------------------------------------------------------------------
// Init
// ---------------------------------------------------------------------------

void workflowInit()
{
    Preferences prefs;
    prefs.begin("pfcwf", false);

    if (!prefs.getBool("wfInit", false))
        writeDefaults(prefs);

    // Load templates
    for (int i = 0; i < MAX_TEMPLATES; i++)
    {
        char kn[5], kb[5];
        snprintf(kn, sizeof(kn), "t%dn", i);
        snprintf(kb, sizeof(kb), "t%db", i);
        templates[i].name = prefs.getString(kn, "");
        templates[i].body = prefs.getString(kb, "");
    }

    // Load workflow rules
    for (int i = 0; i < NUM_WORKFLOW_EVENTS; i++)
    {
        char ke[5], kt[5];
        snprintf(ke, sizeof(ke), "w%de", i);
        snprintf(kt, sizeof(kt), "w%dt", i);
        workflows[i].enabled = prefs.getBool(ke, false);
        workflows[i].templateIndex = (int8_t)prefs.getChar(kt, -1);
    }

    prefs.end();
    Serial.println("[WF] Workflow system ready");
}

// ---------------------------------------------------------------------------
// Template accessors
// ---------------------------------------------------------------------------

SmsTemplate getTemplate(int index)
{
    if (index < 0 || index >= MAX_TEMPLATES)
        return {"", ""};
    return templates[index];
}

bool setTemplate(int index, const String &name, const String &body)
{
    if (index < 0 || index >= MAX_TEMPLATES)
        return false;
    if (body.length() > 160)
        return false;

    templates[index].name = name;
    templates[index].body = body;

    Preferences prefs;
    prefs.begin("pfcwf", false);
    char kn[5], kb[5];
    snprintf(kn, sizeof(kn), "t%dn", index);
    snprintf(kb, sizeof(kb), "t%db", index);
    prefs.putString(kn, name);
    prefs.putString(kb, body);
    prefs.end();
    return true;
}

void clearTemplate(int index)
{
    if (index < 0 || index >= MAX_TEMPLATES)
        return;
    templates[index] = {"", ""};
    Preferences prefs;
    prefs.begin("pfcwf", false);
    char kn[5], kb[5];
    snprintf(kn, sizeof(kn), "t%dn", index);
    snprintf(kb, sizeof(kb), "t%db", index);
    prefs.putString(kn, "");
    prefs.putString(kb, "");
    prefs.end();
}

// ---------------------------------------------------------------------------
// Workflow rule accessors
// ---------------------------------------------------------------------------

WorkflowRule getWorkflow(WorkflowEvent event)
{
    int i = (int)event;
    if (i < 0 || i >= NUM_WORKFLOW_EVENTS)
        return {false, -1};
    return workflows[i];
}

void setWorkflow(WorkflowEvent event, bool enabled, int8_t templateIndex)
{
    int i = (int)event;
    if (i < 0 || i >= NUM_WORKFLOW_EVENTS)
        return;
    workflows[i].enabled = enabled;
    workflows[i].templateIndex = templateIndex;

    Preferences prefs;
    prefs.begin("pfcwf", false);
    char ke[5], kt[5];
    snprintf(ke, sizeof(ke), "w%de", i);
    snprintf(kt, sizeof(kt), "w%dt", i);
    prefs.putBool(ke, enabled);
    prefs.putChar(kt, templateIndex);
    prefs.end();
}

int workflowEventIndex(const String &key)
{
    for (int i = 0; i < NUM_WORKFLOW_EVENTS; i++)
        if (key == WORKFLOW_EVENT_KEYS[i])
            return i;
    return -1;
}

// ---------------------------------------------------------------------------
// Template resolution — replaces {{placeholder}} tokens at runtime
// ---------------------------------------------------------------------------

static String resolveTemplate(const String &body, int8_t outletIndex, int contextValue)
{
    String result = body;

    // {{outlet}} - outlet number (1-based)
    if (outletIndex >= 0)
        result.replace("{{outlet}}", String(outletIndex + 1));
    else
        result.replace("{{outlet}}", "--");

    // {{outlet_name}} - custom outlet name
    if (outletIndex >= 0)
        result.replace("{{outlet_name}}", getRelayName(outletIndex));
    else
        result.replace("{{outlet_name}}", "--");

    // {{tds}}
    if (contextValue >= 0)
        result.replace("{{tds}}", String(contextValue));
    else
        result.replace("{{tds}}", "--");

    // {{threshold}}
    result.replace("{{threshold}}", String(getThreshold()));

    // {{state}}
    if (outletIndex >= 0)
    {
        RelayState rs = getRelayState((uint8_t)outletIndex);
        String stateStr;
        if (rs == RelayState::NORMAL)
            stateStr = "ON";
        else if (rs == RelayState::LOCKED_OFF)
            stateStr = "OFF-Flooded";
        else
            stateStr = "OFF-Manual";
        result.replace("{{state}}", stateStr);
    }
    else
    {
        result.replace("{{state}}", "--");
    }

    return result;
}

// ---------------------------------------------------------------------------
// Fire a workflow event
// ---------------------------------------------------------------------------

void fireWorkflow(WorkflowEvent event, int8_t outletIndex, int contextValue)
{
    int i = (int)event;
    if (i < 0 || i >= NUM_WORKFLOW_EVENTS)
        return;

    WorkflowRule &rule = workflows[i];
    if (!rule.enabled)
        return;
    if (rule.templateIndex < 0 || rule.templateIndex >= MAX_TEMPLATES)
        return;

    SmsTemplate &tmpl = templates[rule.templateIndex];
    if (tmpl.body.length() == 0)
        return;

    String resolved = resolveTemplate(tmpl.body, outletIndex, contextValue);
    Serial.printf("[WF] Firing event %s — \"%s\"\n", WORKFLOW_EVENT_KEYS[i], resolved.c_str());

    int count = getSmsRecipientCount();
    for (int j = 0; j < count; j++)
    {
        String num = getSmsRecipient(j);
        if (num.length() == 0)
            continue;
        dispatchSms(num, resolved);
    }

    logEvent(EventType::SMS_ALERT_SENT, i);
}
