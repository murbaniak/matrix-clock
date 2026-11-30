
#pragma once

#include <cstdint>

namespace BoardConfig
{
    // LED matrix
    constexpr uint8_t MATRIX_WIDTH  = 27;
    constexpr uint8_t MATRIX_HEIGHT = 9;

    constexpr uint16_t PIXEL_COUNT =
        MATRIX_WIDTH * MATRIX_HEIGHT;

    constexpr uint8_t LED_DATA = 23;

    // LED power management
    constexpr uint32_t LED_CURRENT_LIMIT_MA = 8000;

    // I2C - BH1750 and BME280
    constexpr uint8_t I2C_SDA = 21;
    constexpr uint8_t I2C_SCL = 22;

    // LD2410C presence sensor
    constexpr uint8_t RADAR_RX  = 16;
    constexpr uint8_t RADAR_TX  = 17;
    constexpr uint8_t RADAR_OUT = 25;

    constexpr uint32_t RADAR_BAUD = 256000;

    // Physical buttons
    constexpr uint8_t BUTTON_SELECT = 32;
    constexpr uint8_t BUTTON_PLUS   = 33;
    constexpr uint8_t BUTTON_MINUS  = 26;
    constexpr uint8_t BUTTON_SET    = 14;
    constexpr uint8_t BUTTON_AUX    = 13;

    // Serial diagnostics
    constexpr uint32_t SERIAL_BAUD = 115200;
}
