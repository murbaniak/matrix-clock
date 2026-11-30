
#include "PowerOnSelfTest.h"

using namespace BoardConfig;

// --------------------------------------------------
// Constructor
// --------------------------------------------------

PowerOnSelfTest::PowerOnSelfTest(
    LedStrip& strip,
    const PostConfig& config
)
    : _strip(strip),
      _config(config)
{
}

// --------------------------------------------------
// Colour conversion
// --------------------------------------------------

PixelColor PowerOnSelfTest::makeColor(
    uint8_t r,
    uint8_t g,
    uint8_t b,
    uint8_t w
) const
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
// Matrix coordinate mapping
// --------------------------------------------------

uint16_t PowerOnSelfTest::pixelIndex(
    uint8_t x,
    uint8_t y
) const
{
    if (y % 2 == 0)
    {
        return y * MATRIX_WIDTH + x;
    }

    return y * MATRIX_WIDTH
        + (MATRIX_WIDTH - 1 - x);
}

void PowerOnSelfTest::setPixel(
    uint8_t x,
    uint8_t y,
    PixelColor color
)
{
    if (x >= MATRIX_WIDTH ||
        y >= MATRIX_HEIGHT)
    {
        return;
    }

    _strip.SetPixelColor(
        pixelIndex(x, y),
        color
    );
}

// --------------------------------------------------
// Basic display operations
// --------------------------------------------------

void PowerOnSelfTest::clear()
{
    _strip.ClearTo(makeColor(0, 0, 0));
}

void PowerOnSelfTest::fill(PixelColor color)
{
    _strip.ClearTo(color);
    _strip.Show();
}

// --------------------------------------------------
// Test 1: Colour channels
// --------------------------------------------------

void PowerOnSelfTest::testColorChannels()
{
    const uint8_t b = _config.brightness;
    const uint16_t duration = _config.colorDurationMs;

    Serial.println("[POST] Testing RED");
    fill(makeColor(b, 0, 0));
    delay(duration);

    Serial.println("[POST] Testing GREEN");
    fill(makeColor(0, b, 0));
    delay(duration);

    Serial.println("[POST] Testing BLUE");
    fill(makeColor(0, 0, b));
    delay(duration);

    Serial.println("[POST] Testing WHITE");
    fill(makeColor(0, 0, 0, b));
    delay(duration);
}

// --------------------------------------------------
// Test 2: Corner pixels
// --------------------------------------------------

void PowerOnSelfTest::testCornerPixels()
{
    Serial.println("[POST] Testing matrix corners");

    const uint8_t b = _config.brightness;

    clear();

    // Top-left: red
    setPixel(0, 0,
        makeColor(b, 0, 0));

    // Top-right: green
    setPixel(MATRIX_WIDTH - 1, 0,
        makeColor(0, b, 0));

    // Bottom-left: blue
    setPixel(0, MATRIX_HEIGHT - 1,
        makeColor(0, 0, b));

    // Bottom-right: white
    setPixel(
        MATRIX_WIDTH - 1,
        MATRIX_HEIGHT - 1,
        makeColor(0, 0, 0, b)
    );

    _strip.Show();

    delay(_config.cornerDurationMs);
}

// --------------------------------------------------
// Test 3: Column sweep
// --------------------------------------------------

void PowerOnSelfTest::testColumnSweep()
{
    Serial.println("[POST] Testing column mapping");

    const PixelColor color = makeColor(
        0, 0, 0, _config.brightness
    );

    for (uint8_t x = 0; x < MATRIX_WIDTH; x++)
    {
        clear();

        for (uint8_t y = 0; y < MATRIX_HEIGHT; y++)
        {
            setPixel(x, y, color);
        }

        _strip.Show();

        delay(_config.sweepStepMs);
    }
}

// --------------------------------------------------
// Execute POST
// --------------------------------------------------

void PowerOnSelfTest::run()
{
    if (!_config.enabled)
    {
        Serial.println("[POST] Disabled");
        return;
    }

    const uint32_t startedAt = millis();

    Serial.println();
    Serial.println("============================");
    Serial.println(" MATRIX CLOCK POWER-ON TEST ");
    Serial.println("============================");

#ifdef WOKWI_SIMULATION
    Serial.println("[POST] Target: Wokwi RGB");
#else
    Serial.println("[POST] Target: Physical RGBW");
#endif

    Serial.printf(
        "[POST] Matrix: %u x %u\n",
        MATRIX_WIDTH,
        MATRIX_HEIGHT
    );

    Serial.printf(
        "[POST] Pixels: %u\n",
        PIXEL_COUNT
    );

    Serial.printf(
        "[POST] Brightness: %u/255\n",
        _config.brightness
    );

    if (_config.testColors)
    {
        testColorChannels();
    }

    if (_config.testCorners)
    {
        testCornerPixels();
    }

    if (_config.testSweep)
    {
        testColumnSweep();
    }

    clear();
    _strip.Show();

    Serial.printf(
        "[POST] Sequence completed in %lu ms\n",
        static_cast<unsigned long>(
            millis() - startedAt
        )
    );

    Serial.println("[POST] Visual inspection required");
    Serial.println("============================");
    Serial.println();
}
