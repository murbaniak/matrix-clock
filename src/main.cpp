
#include <Arduino.h>

#include "BoardConfig.h"

#include "graphics/MatrixColor.h"
#include "graphics/FrameBuffer.h"
#include "graphics/Graphics.h"
#include "graphics/Font5x7.h"
#include "graphics/FontSymbols.h"

#include "display/LedMatrixDriver.h"
#include "diagnostics/PowerOnSelfTest.h"

// --------------------------------------------------
// Application objects
// --------------------------------------------------

FrameBuffer frameBuffer;
Graphics graphics(frameBuffer);

Font5x7 font5x7;

LedMatrixDriver display;

PostConfig postConfig;

PowerOnSelfTest post(
    frameBuffer,
    graphics,
    display,
    postConfig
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
// Display a centered test string
// --------------------------------------------------

void showText(
    const char* text,
    const MatrixColor& color,
    uint32_t durationMs = 2000
)
{
    Serial.printf(
        "[FONT] \"%s\" - width: %ld px\r\n",
        text,
        static_cast<long>(
            graphics.measureText(text)
        )
    );

    graphics.clear();

    graphics.drawTextCentered(
        1,
        text,
        color
    );

    display.show(frameBuffer);

    delay(durationMs);
}

void showTemperature(
    int temperature,
    bool indoor,
    uint32_t durationMs = 3000
)
{
    char text[16];

    snprintf(
        text,
        sizeof(text),
        "%d\xC2\xB0",
        temperature
    );

    const MatrixColor& color = indoor
        ? MatrixColors::IndoorTemperature
        : MatrixColors::OutdoorTemperature;

    const uint32_t symbol = indoor
        ? FontSymbols::House
        : FontSymbols::Tree;

    graphics.clear();

    // Fixed pictogram position
    graphics.drawChar(
        0,
        1,
        symbol,
        color
    );

    // Right-aligned temperature
    graphics.drawTextRight(
        1,
        text,
        color
    );

    display.show(frameBuffer);

    Serial.printf(
        "[TEMP] %s: %s\r\n",
        indoor ? "Indoor" : "Outdoor",
        text
    );

    delay(durationMs);
}

// --------------------------------------------------
// Scrolling text test
// --------------------------------------------------

void testScrollingText()
{
    const char* text =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZ 0123456789";

    const int32_t width =
        graphics.measureText(text);

    Serial.printf(
        "[FONT] Scrolling text: %ld px\r\n",
        static_cast<long>(width)
    );

    for (int32_t x = FrameBuffer::Width;
         x >= -width;
         x--)
    {
        graphics.clear();

        graphics.drawText(
            static_cast<int16_t>(x),
            1,
            text,
            MatrixColors::White
        );

        display.show(frameBuffer);

        delay(75);
    }
}

// --------------------------------------------------
// Text alignment test
// --------------------------------------------------

void testAlignment()
{
    Serial.println("[FONT] Left alignment");

    graphics.clear();

    graphics.drawText(
        0, 1,
        "LEFT",
        MatrixColors::Red
    );

    display.show(frameBuffer);
    delay(2000);

    Serial.println("[FONT] Center alignment");

    graphics.clear();

    graphics.drawTextCentered(
        1,
        "MID",
        MatrixColors::Green
    );

    display.show(frameBuffer);
    delay(2000);

    Serial.println("[FONT] Right alignment");

    graphics.clear();

    graphics.drawTextRight(
        1,
        "END",
        MatrixColors::Blue
    );

    display.show(frameBuffer);
    delay(2000);
}

// --------------------------------------------------
// Application setup
// --------------------------------------------------

void setup()
{
    Serial.begin(BoardConfig::SERIAL_BAUD);

    delay(200);

    Serial.println();
    Serial.println("Matrix Clock starting...");

    initializeHardware();

    post.run();

    graphics.setFont(font5x7);

    Serial.printf(
        "[APP] Font height: %u px\r\n",
        static_cast<unsigned>(
            graphics.getFontHeight()
        )
    );

    Serial.println("[APP] Starting font tests");
}

// --------------------------------------------------
// Temporary font demonstration
// --------------------------------------------------

void loop()
{
    // Static clock
    showText("18:30", MatrixColors::White, 4000);

    // Numeric glyphs
    showText("12:45", MatrixColors::Green);
    showText("06:79", MatrixColors::Cyan);

    // Temperature and UTF-8 degree symbol
    //showText("23\xC2\xB0" "C", MatrixColors::Orange);
    //showText("-5\xC2\xB0" "C", MatrixColors::Blue);

    showTemperature(23, true);
    showTemperature(5, false);
    showTemperature(-5, false);
    showTemperature(-12, false);
    showTemperature(0, false);
    showTemperature(35, false);

    // Humidity
    showText("65%", MatrixColors::Cyan);

    // Uppercase letters
    showText("TEMP", MatrixColors::Yellow);
    showText("WIND", MatrixColors::Green);

    // Automatic uppercase conversion
    showText("test", MatrixColors::Magenta);

    // Text alignment
    testAlignment();

    // All letters and digits
    testScrollingText();
}
