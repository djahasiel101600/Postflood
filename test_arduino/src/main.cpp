#include <SoftwareSerial.h>
#include <Arduino.h>

// RX, TX
SoftwareSerial sim800(10, 11);

void testAT()
{
    Serial.println("Sending AT...");
    sim800.print("AT\r\n");

    delay(1000);

    while (sim800.available())
    {
        Serial.write(sim800.read());
    }
}

void setup()
{
    Serial.begin(9600); // Serial Monitor
    sim800.begin(9600); // SIM800L default baud

    Serial.println("Initializing SIM800L...");
    delay(3000);

    testAT();
}

void loop()
{
    // Forward SIM800L response to Serial Monitor
    if (sim800.available())
    {
        Serial.write(sim800.read());
    }

    // Send manual commands from Serial Monitor
    if (Serial.available())
    {
        sim800.write(Serial.read());
    }
}
