
#include <Arduino.h>
#include <NeoPixelBus.h>

// --------------------------------------------------
// Hardware configuration
// --------------------------------------------------

constexpr uint8_t MATRIX_WIDTH  = 27;
constexpr uint8_t MATRIX_HEIGHT = 9;
constexpr uint16_t PIXEL_COUNT  = MATRIX_WIDTH * MATRIX_HEIGHT;

constexpr uint8_t LED_DATA_PIN = 23;

#ifdef WOKWI_SIMULATION
    constexpr uint8_t BRIGHTNESS = 255;
#else
    constexpr uint8_t BRIGHTNESS = 32;
#endif

// --------------------------------------------------
// RGB / RGBW driver selection
// --------------------------------------------------

#ifdef WOKWI_SIMULATION

using PixelFeature = NeoGrbFeature;
using PixelColor = RgbColor;

#else

using PixelFeature = NeoGrbwFeature;
using PixelColor = RgbwColor;

#endif

NeoPixelBus<PixelFeature, NeoEsp32Rmt0800KbpsMethod>
    strip(PIXEL_COUNT, LED_DATA_PIN);

// --------------------------------------------------
// Colour conversion
// --------------------------------------------------

PixelColor makeColor(
    uint8_t r,
    uint8_t g,
    uint8_t b,
    uint8_t w = 0)
{
#ifdef WOKWI_SIMULATION

    return RgbColor(
        min(255, r + w),
        min(255, g + w),
        min(255, b + w)
    );

#else

    return RgbwColor(r, g, b, w);

#endif
}

// --------------------------------------------------
// Button configuration
// --------------------------------------------------

struct Button
{
    uint8_t pin;
    const char* name;

    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint8_t w;

    bool rawState = HIGH;
    bool stableState = HIGH;
    uint32_t changedAt = 0;
};

Button buttons[] =
{
    {32, "SELECT", 0, 0, BRIGHTNESS, 0},
    {33, "PLUS",   0, BRIGHTNESS, 0, 0},
    {26, "MINUS",  BRIGHTNESS, 0, 0, 0},
    {14, "SET",    BRIGHTNESS, BRIGHTNESS, 0, 0},
    {13, "AUX",    0, 0, 0, BRIGHTNESS}
};

constexpr uint32_t DEBOUNCE_MS = 30;

// --------------------------------------------------
// Matrix coordinate mapping
// --------------------------------------------------

uint16_t pixelIndex(uint8_t x, uint8_t y)
{
    if (y % 2 == 0)
    {
        return y * MATRIX_WIDTH + x;
    }

    return y * MATRIX_WIDTH
        + (MATRIX_WIDTH - 1 - x);
}

void setPixel(uint8_t x, uint8_t y, PixelColor color)
{
    if (x >= MATRIX_WIDTH || y >= MATRIX_HEIGHT)
        return;

    strip.SetPixelColor(pixelIndex(x, y), color);
}

void clearMatrix()
{
    strip.ClearTo(makeColor(0, 0, 0));
}

void fillMatrix(PixelColor color)
{
    strip.ClearTo(color);
    strip.Show();
}

// --------------------------------------------------
// Test 1: Colour channels
// --------------------------------------------------

void testColors()
{
    Serial.println("TEST 1: Colour channels");

    Serial.println("RED");
    fillMatrix(makeColor(BRIGHTNESS, 0, 0));
    delay(1000);

    Serial.println("GREEN");
    fillMatrix(makeColor(0, BRIGHTNESS, 0));
    delay(1000);

    Serial.println("BLUE");
    fillMatrix(makeColor(0, 0, BRIGHTNESS));
    delay(1000);

    Serial.println("WHITE");
    fillMatrix(makeColor(0, 0, 0, BRIGHTNESS));
    delay(1000);

    clearMatrix();
    strip.Show();
    delay(500);
}

// --------------------------------------------------
// Test 2: Matrix orientation
// --------------------------------------------------

void testCorners()
{
    Serial.println("TEST 2: Matrix corners");

    clearMatrix();

    // Top-left: red
    setPixel(0, 0,
        makeColor(BRIGHTNESS, 0, 0));

    // Top-right: green
    setPixel(MATRIX_WIDTH - 1, 0,
        makeColor(0, BRIGHTNESS, 0));

    // Bottom-left: blue
    setPixel(0, MATRIX_HEIGHT - 1,
        makeColor(0, 0, BRIGHTNESS));

    // Bottom-right: white
    setPixel(MATRIX_WIDTH - 1, MATRIX_HEIGHT - 1,
        makeColor(0, 0, 0, BRIGHTNESS));

    strip.Show();
    delay(3000);

    clearMatrix();
    strip.Show();
}

// --------------------------------------------------
// Test 3: Pixel addressing
// --------------------------------------------------

void testPixelMapping()
{
    Serial.println("TEST 3: Pixel mapping");

    for (uint8_t y = 0; y < MATRIX_HEIGHT; y++)
    {
        for (uint8_t x = 0; x < MATRIX_WIDTH; x++)
        {
            clearMatrix();

            setPixel(x, y,
                makeColor(0, 0, 0, BRIGHTNESS));

            strip.Show();
            delay(25);
        }
    }

    clearMatrix();
    strip.Show();
}

// --------------------------------------------------
// Test 4: Physical buttons
// --------------------------------------------------

void testButtons()
{
    const uint32_t now = millis();

    for (auto& button : buttons)
    {
        const bool state = digitalRead(button.pin);

        if (state != button.rawState)
        {
            button.rawState = state;
            button.changedAt = now;
        }

        if (now - button.changedAt < DEBOUNCE_MS)
            continue;

        if (button.rawState == button.stableState)
            continue;

        button.stableState = button.rawState;

        if (button.stableState == LOW)
        {
            Serial.printf(
                "Button %s PRESSED (GPIO %u)\n",
                button.name,
                button.pin
            );

            fillMatrix(makeColor(
                button.r,
                button.g,
                button.b,
                button.w
            ));
        }
        else
        {
            Serial.printf(
                "Button %s RELEASED\n",
                button.name
            );

            clearMatrix();
            strip.Show();
        }
    }
}

// --------------------------------------------------
// Arduino entry points
// --------------------------------------------------

void setup()
{
    Serial.begin(115200);
    delay(500);

    Serial.println();
    Serial.println("==========================");
    Serial.println("MATRIX CLOCK HARDWARE TEST");
    Serial.println("==========================");

#ifdef WOKWI_SIMULATION
    Serial.println("Target: Wokwi RGB");
#else
    Serial.println("Target: Physical RGBW");
#endif

    Serial.printf("Matrix: %u x %u\n",
        MATRIX_WIDTH, MATRIX_HEIGHT);

    Serial.printf("Pixels: %u\n", PIXEL_COUNT);

    for (auto& button : buttons)
    {
        pinMode(button.pin, INPUT_PULLUP);
    }

    strip.Begin();
    clearMatrix();
    strip.Show();

    testColors();
    testCorners();
    testPixelMapping();

    Serial.println("TEST 4: Buttons");
    Serial.println("Waiting for button presses...");
}

void loop()
{
    testButtons();
    delay(5);
}
