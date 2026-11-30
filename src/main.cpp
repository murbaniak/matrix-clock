
#include <Arduino.h>

#include "BoardConfig.h"

#include "graphics/MatrixColor.h"
#include "graphics/FrameBuffer.h"
#include "graphics/Graphics.h"
#include "graphics/Font5x7.h"

#include "display/LedMatrixDriver.h"
#include "display/DisplayEngine.h"

#include "diagnostics/PowerOnSelfTest.h"

#include "views/ClockView.h"
#include "views/TemperatureView.h"
#include "views/ScrollingTextView.h"

// --------------------------------------------------
// Graphics subsystem
// --------------------------------------------------

FrameBuffer frameBuffer;

Graphics graphics(frameBuffer);

Font5x7 font5x7;

LedMatrixDriver display;

// --------------------------------------------------
// Power-on self-test
// --------------------------------------------------

PostConfig postConfig;

PowerOnSelfTest post(
    frameBuffer,
    graphics,
    display,
    postConfig
);

// --------------------------------------------------
// Display engine
// --------------------------------------------------

DisplayEngine displayEngine(
    frameBuffer,
    graphics,
    display
);

// --------------------------------------------------
// Application views
// --------------------------------------------------

ClockView clockView(
    18,
    30,
    MatrixColors::White
);

TemperatureView indoorTemperatureView(
    TemperatureSource::Indoor,
    23
);

TemperatureView outdoorTemperatureView(
    TemperatureSource::Outdoor,
    -5
);

ScrollingTextView scrollingTextView(
    "MATRIX CLOCK",
    MatrixColors::Green,
    15
);

// --------------------------------------------------
// Hardware initialization
// --------------------------------------------------

void initializeHardware()
{
    using namespace BoardConfig;

    pinMode(BUTTON_SELECT, INPUT_PULLUP);
    pinMode(BUTTON_PLUS,   INPUT_PULLUP);
    pinMode(BUTTON_MINUS,  INPUT_PULLUP);
    pinMode(BUTTON_SET,    INPUT_PULLUP);
    pinMode(BUTTON_AUX,    INPUT_PULLUP);

    pinMode(RADAR_OUT, INPUT);

    display.begin();

#ifdef WOKWI_SIMULATION
    display.setBrightness(255);
#else
    display.setBrightness(64);
#endif
}

// --------------------------------------------------
// View registration
// --------------------------------------------------

bool registerViews()
{
    return
        displayEngine.addView(
            clockView,
            10000
        )
        &&
        displayEngine.addView(
            indoorTemperatureView,
            4000
        )
        &&
        displayEngine.addView(
            outdoorTemperatureView,
            4000
        )
        &&
        displayEngine.addView(
            scrollingTextView,
            7000
        );
}

// --------------------------------------------------
// Application setup
// --------------------------------------------------

void setup()
{
    Serial.begin(BoardConfig::SERIAL_BAUD);

    delay(200);

    Serial.println();
    Serial.println("========================");
    Serial.println("Matrix Clock starting...");
    Serial.println("========================");

    initializeHardware();

    // POST runs synchronously before the display
    // task takes ownership of the graphics subsystem.
    post.run();

    graphics.setFont(font5x7);

    Serial.printf(
        "[APP] Framebuffer size: %u bytes\r\n",
        static_cast<unsigned>(
            sizeof(FrameBuffer)
        )
    );

    Serial.printf(
        "[APP] Free heap: %lu bytes\r\n",
        static_cast<unsigned long>(
            ESP.getFreeHeap()
        )
    );

    if (!registerViews())
    {
        Serial.println(
            "[APP] ERROR: View registration failed"
        );

        return;
    }

    if (!displayEngine.begin())
    {
        Serial.println(
            "[APP] ERROR: Display engine failed"
        );

        return;
    }

    Serial.println(
        "[APP] Initialization complete"
    );
}

// --------------------------------------------------
// Arduino application loop
// --------------------------------------------------

void loop()
{
    // The display task operates independently.
    // Future application services will be added
    // without accessing the framebuffer directly.

    vTaskDelay(pdMS_TO_TICKS(1000));
}
