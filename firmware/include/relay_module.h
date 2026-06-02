#ifndef RELAY_MODULE_H
#define RELAY_MODULE_H

#include <Arduino.h>

void relayModuleInit();
void setRelay(uint8_t relayIndex, bool state);
void allRelaysOn();
void allRelaysOff();

#endif
