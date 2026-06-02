/**
 * SIM800L Simple AT Test for PlatformIO
 * Sends "AT" and waits for "OK"
 *
 * Wiring:
 *   SIM800L TXD --> ESP32 GPIO16 (RX)
 *   SIM800L RXD <-- ESP32 GPIO17 (TX)
 *   SIM800L GND  --- ESP32 GND
 *   SIM800L 5VIN <-- External 5V/2A supply
 */

#include <Arduino.h>

// Define your pins here (change if different)
#define MODEM_RX 16 // ESP32 RX <- SIM800L TXD
#define MODEM_TX 17 // ESP32 TX -> SIM800L RXD

HardwareSerial SerialAT(2); // Use UART2 on ESP32

void setup()
{
    Serial.begin(115200);
    delay(1000);

    Serial.println("\n=== SIM800L AT Command Test ===");
    Serial.println("Sending 'AT' - waiting for 'OK'...\n");

    // Initialize UART to SIM800L
    SerialAT.begin(9600, SERIAL_8N1, MODEM_RX, MODEM_TX);
    delay(500);

    // Clear buffer
    while (SerialAT.available())
    {
        SerialAT.read();
    }

    // Send AT command
    SerialAT.println("AT");
    delay(1000); // Wait for response

    // Read and print response
    String response = "";
    while (SerialAT.available())
    {
        response += (char)SerialAT.read();
    }

    // Show what we got
    Serial.print("Response: ");
    Serial.println(response);

    // Check result
    if (response.indexOf("OK") >= 0)
    {
        Serial.println("\n✅ SUCCESS! Modem responding correctly");
    }
    else
    {
        Serial.println("\n❌ FAILED! No 'OK' response");
        Serial.println("\nTroubleshooting:");
        Serial.println("  1. Check external 5V/2A power to SIM800L");
        Serial.println("  2. Verify common ground between boards");
        Serial.println("  3. Check TX/RX pins are correct");
        Serial.println("  4. Ensure SIM card is inserted");
    }
}

void loop()
{
    // Optional: manual AT command passthrough for testing
    if (Serial.available())
    {
        SerialAT.write(Serial.read());
    }
    if (SerialAT.available())
    {
        Serial.write(SerialAT.read());
    }
}