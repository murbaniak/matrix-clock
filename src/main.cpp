
#include <Arduino.h>

#include "BoardConfig.h"

#include "graphics/MatrixColor.h"
#include "graphics/FrameBuffer.h"
#include "graphics/Graphics.h"

#include "display/LedMatrixDriver.h"

#include "diagnostics/PowerOnSelfTest.h"

// --------------------------------------------------
// Application objects
// --------------------------------------------------

FrameBuffer frameBuffer;
Graphics graphics(frameBuffer);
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
// Graphics test 1: Shapes
// --------------------------------------------------

void testShapes()
{
    Serial.println("[GRAPHICS] Shapes");

    graphics.clear();

    graphics.drawRect(
        1, 1, 7, 7,
        MatrixColors::Red
    );

    graphics.fillRect(
        10, 1, 7, 7,
        MatrixColors::Green
    );

    graphics.drawLine(
        19, 1, 25, 7,
        MatrixColors::Blue
    );

    display.show(frameBuffer);
}

// --------------------------------------------------
// Graphics test 2: Lines
// --------------------------------------------------

void testLines()
{
    Serial.println("[GRAPHICS] Lines");

    graphics.clear();

    graphics.drawHorizontalLine(
        0, 0, 27,
        MatrixColors::Red
    );

    graphics.drawHorizontalLine(
        0, 8, 27,
        MatrixColors::Blue
    );

    graphics.drawVerticalLine(
        13, 0, 9,
        MatrixColors::Green
    );

    graphics.drawLine(
        0, 0, 26, 8,
        MatrixColors::White
    );

    display.show(frameBuffer);
}

// --------------------------------------------------
// Graphics test 3: Clipping
// --------------------------------------------------

void testClipping()
{
    Serial.println("[GRAPHICS] Clipping");

    graphics.clear();

    graphics.fillRect(
        -3, -3, 8, 8,
        MatrixColors::Yellow
    );

    graphics.fillRect(
        23, 5, 8, 8,
        MatrixColors::Cyan
    );

    graphics.drawHorizontalLine(
        9, 4, 9,
        MatrixColors::Magenta
    );

    // These writes must be safely ignored.
    graphics.drawPixel(-1, 0, MatrixColors::Red);
    graphics.drawPixel(27, 0, MatrixColors::Red);
    graphics.drawPixel(0, 9, MatrixColors::Red);

    display.show(frameBuffer);
}

// --------------------------------------------------
// Graphics test 4: Colour rendering
// --------------------------------------------------

void testMatrixColors()
{
    Serial.println("[GRAPHICS] Colours");

    graphics.clear();

    const MatrixColor MatrixColors[] =
    {
        MatrixColors::Red,
        MatrixColors::Green,
        MatrixColors::Blue,
        MatrixColors::White,
        MatrixColors::Yellow,
        MatrixColors::Cyan,
        MatrixColors::Magenta
    };

    for (uint8_t i = 0; i < 7; i++)
    {
        graphics.fillRect(
            i * 4,
            0,
            4,
            FrameBuffer::Height,
            MatrixColors[i]
        );
    }

    display.show(frameBuffer);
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

    Serial.println("[APP] Initialization complete");

    Serial.printf(
        "[APP] Framebuffer size: %u bytes\n",
        static_cast<unsigned>(sizeof(FrameBuffer))
    );

    Serial.println("[APP] Starting graphics tests");
}

// --------------------------------------------------
// Temporary graphics demonstration
// --------------------------------------------------

void loop()
{
    testShapes();
    delay(3000);

    testLines();
    delay(3000);

    testClipping();
    delay(3000);

    testMatrixColors();
    delay(3000);
}
