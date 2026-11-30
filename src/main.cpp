
#include <Arduino.h>

#include "BoardConfig.h"
#include "diagnostics/PowerOnSelfTest.h"

using namespace BoardConfig;

// --------------------------------------------------
// Hardware instances
// --------------------------------------------------

LedStrip strip(PIXEL_COUNT, LED_DATA);

PostConfig postConfig;
PowerOnSelfTest post(strip, postConfig);

// --------------------------------------------------
// Hardware initialization
// --------------------------------------------------

void initializeHardware()
{
    pinMode(BUTTON_SELECT, INPUT_PULLUP);
    pinMode(BUTTON_PLUS,   INPUT_PULLUP);
    pinMode(BUTTON_MINUS,  INPUT_PULLUP);
    pinMode(BUTTON_SET,    INPUT_PULLUP);
    pinMode(BUTTON_AUX,    INPUT_PULLUP);

    pinMode(RADAR_OUT, INPUT);

    strip.Begin();

    strip.ClearTo(PixelColor(0));
    strip.Show();
}

// --------------------------------------------------
// Application initialization
// --------------------------------------------------

void setup()
{
    Serial.begin(SERIAL_BAUD);

    delay(200);

    Serial.println();
    Serial.println("Matrix Clock starting...");

    initializeHardware();

    // Execute power-on self-test
    post.run();

    // Future application initialization:
    // - Graphics engine
    // - Display engine
    // - Button manager
    // - Sensor services
    // - WiFi
    // - NTP
    // - Application controller

    Serial.println("[APP] Initialization complete");
    Serial.println("[APP] Ready");
}

// --------------------------------------------------
// Main application loop
// --------------------------------------------------

void loop()
{
    // Future application processing

    delay(10);
}
