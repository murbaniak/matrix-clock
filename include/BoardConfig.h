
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

    // Power configuration
    constexpr uint32_t PSU_VOLTAGE_MV = 5000;
    constexpr uint32_t PSU_CURRENT_MA = 10000;

    // Estimated LED current consumption
    constexpr uint16_t LED_RED_CURRENT_MA   = 20;
    constexpr uint16_t LED_GREEN_CURRENT_MA = 20;
    constexpr uint16_t LED_BLUE_CURRENT_MA  = 20;
    constexpr uint16_t LED_WHITE_CURRENT_MA = 20;

    constexpr uint16_t LED_IDLE_CURRENT_MA = 1;

    // Brightness configuration
    constexpr uint8_t LED_MIN_BRIGHTNESS = 0;
    constexpr uint8_t LED_MAX_BRIGHTNESS = 255;

    #ifdef WOKWI_SIMULATION
    constexpr uint8_t LED_DEFAULT_BRIGHTNESS = 255;
    #else
    constexpr uint8_t LED_DEFAULT_BRIGHTNESS = 64;
    #endif

    constexpr uint32_t LED_BRIGHTNESS_TRANSITION_MS = 500;
    constexpr uint32_t LED_FRAME_REFRESH_INTERVAL_MS = 1000;

}
