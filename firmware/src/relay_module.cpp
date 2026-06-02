#include "relay_module.h"

static const uint8_t RELAY_PINS[] = {
    RELAY_1_PIN,
    RELAY_2_PIN,
    RELAY_3_PIN,
    RELAY_4_PIN};
static const uint8_t NUM_RELAYS = 4;

// Most relay modules are active-LOW (LOW = ON, HIGH = OFF)
static const uint8_t RELAY_ON = LOW;
static const uint8_t RELAY_OFF = HIGH;

void relayModuleInit()
{
    for (uint8_t i = 0; i < NUM_RELAYS; i++)
    {
        pinMode(RELAY_PINS[i], OUTPUT);
        digitalWrite(RELAY_PINS[i], RELAY_OFF);
    }
    Serial.println("4-channel relay module initialized");
}

void setRelay(uint8_t relayIndex, bool state)
{
    if (relayIndex >= NUM_RELAYS)
    {
        return;
    }
    digitalWrite(RELAY_PINS[relayIndex], state ? RELAY_ON : RELAY_OFF);
}

void allRelaysOn()
{
    for (uint8_t i = 0; i < NUM_RELAYS; i++)
    {
        digitalWrite(RELAY_PINS[i], RELAY_ON);
    }
}

void allRelaysOff()
{
    for (uint8_t i = 0; i < NUM_RELAYS; i++)
    {
        digitalWrite(RELAY_PINS[i], RELAY_OFF);
    }
}
