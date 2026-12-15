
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

    // Shared I2C bus and profile-selected BH1750 address
    constexpr uint8_t I2C_SDA = 21;
    constexpr uint8_t I2C_SCL = 22;
    constexpr uint32_t I2C_FREQUENCY_HZ = 100000;
    constexpr uint16_t I2C_TIMEOUT_MS = 20;
    constexpr uint8_t BH1750_ADDRESS = 0x23; // Set to 0x5C with ADDR high.
    static_assert(BH1750_ADDRESS == 0x23 || BH1750_ADDRESS == 0x5C);

#ifdef WOKWI_SIMULATION
    constexpr uint8_t AMBIENT_SIM_LEVEL = 34;
    constexpr uint8_t AMBIENT_SIM_FAULT = 35;
    constexpr uint8_t PRESENCE_SIM_LEVEL = 18;
    constexpr uint8_t PRESENCE_SIM_FAULT = 19;
    constexpr uint8_t TEMPERATURE_SIM_LEVEL = 36;
    constexpr uint8_t TEMPERATURE_SIM_FAULT = 27;
#ifdef MATRIX_TEMP_COLOUR_FIXTURE
    constexpr uint8_t OUTDOOR_TEMPERATURE_SIM_LEVEL = 39; // VN, ADC1
    constexpr uint8_t OUTDOOR_TEMPERATURE_SIM_FAULT = 4;
#endif
#else
    constexpr uint8_t MAX6675_SCK = 18;
    constexpr uint8_t MAX6675_SO = 19;
    constexpr uint8_t MAX6675_CS = 27;
#endif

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
