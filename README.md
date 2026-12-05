# Matrix Clock


An ESP32-based smart LED matrix clock built using C++, PlatformIO and the Arduino framework. The project aims to provide a configurable, extensible clock with environmental sensing, network services and an interactive user interface.
## Project status

Step 26.3 completed manual Wokwi validation. Views support configurable alignment,
clipping, and once, loop, or bounce scrolling of oversized text and composite glyph
content. Schema 5 exposes speed, delays, and loop gap in both firmware profiles.
[Configuration guide](docs/CONFIGURATION.md#content-presentation)

Step 26.4 is complete and manually validated in Wokwi, including saved brightness
restoration after an AUX software reboot. Manual brightness uses five-percentage-point
steps from 5% to 100%. Automatic correction uses a 20% to 200% grid in ten-point
increments, with a 100% default. Both values are stored independently, and the
feedback overlay shows the same sun icon and the selected percentage in either mode. The settings menu
preceded ambient light measurement. Presence-driven inactivity is available in Step 30.2. [Roadmap](docs/ROADMAP.md)

Step 27.1 is complete and manually validated in Wokwi. The physical settings menu
covers Display, Views, Time, Sensors and System. Open it with SELECT long press or SET short
press when brightness feedback is clear. Schema 7 adds menu appearance and inactivity
settings. Step 27.2 is complete and manually validated. It adds reusable draft editors,
read-only information, and confirmed actions. Confirmed settings apply at runtime and save after five seconds of inactivity.
Steps 27.3 and 27.3.1 are complete. All 42 manual Wokwi checks passed. The
production settings menu includes Restart and protected Factory Reset. Schema 9
uses one AUTO, MANUAL or OFF mode per view, and both clock formats use the same
stationary numeric layout. [Menu controls](docs/DEVELOPMENT.md#settings-menu-checks)

Step 27.4 is complete for the current development stage. Physical hardware
validation remains outstanding. [Review report](docs/STEP_27_4_REVIEW.md)

Step 28 completed ambient light measurement and recovery, with manual Wokwi
acceptance. Step 29 uses those measurements for automatic brightness. The shared
sun overlay in Step 29.2 passed all four manual acceptance tests.

Step 30.1 completed LD2410C presence acquisition over UART and Wokwi switch
controls. All eight manual Wokwi acceptance tests passed.
Step 30.2 dims or blanks the display after sustained absence while keeping the clock
and its background services running.
[Ambient light configuration](docs/CONFIGURATION.md#ambient-light-sensor)

## Project features and plans
- 27 × 9 addressable RGBW LED matrix (243 pixels).
- Custom 5 × 7 bitmap fonts, scrolling text and display animations.
- Wi-Fi connectivity and NTP time synchronization.
- Ambient temperature and light measurements.
- Automatic display brightness and presence-based activation.
- Local weather information and Google Calendar integration.
- Physical controls: SELECT, PLUS, MINUS, SET and optional AUX.
- Persistent user settings and configurable display modes.
- Wokwi simulation for firmware development and testing.
Target hardware
Component	Description
ESP32-WROOM-32	30-pin development board
SK6812 RGBW	27 × 9 addressable LED matrix
BH1750	I2C ambient light sensor
MAX6675	Planned K-type thermocouple interface for indoor temperature in Step 31
HLK-LD2410C	24 GHz human presence radar
Push buttons	Four or five momentary switches
Power supply	Regulated 5 V DC, 10 A
74AHCT125	Proposed LED data logic-level shifter


Software architecture
The intended architecture separates application logic, graphics rendering, hardware drivers and network services. FreeRTOS tasks and event queues coordinate display updates, sensor readings and user input. A hardware-independent framebuffer and bitmap font engine support reusable graphics and animation logic. NeoPixelBus drives the LED matrix. The shared content renderer and scroller can serve views and overlays. [Architecture](docs/ARCHITECTURE.md#display)
Development environment
- Visual Studio Code
- PlatformIO IDE
- Arduino framework for ESP32
- C++
- Wokwi VS Code extension for simulation
Getting started
Clone the repository:
git clone https://github.com/murbaniak/matrix-clock.git
cd matrix-clock
Open the project in Visual Studio Code with the PlatformIO extension installed. PlatformIO resolves dependencies declared in platformio.ini.

Build the firmware:
pio run
To upload to a compatible connected ESP32 and open the serial monitor:
pio run -t upload
pio device monitor
Check the board configuration and GPIO assignments before connecting external hardware.
Simulation
Build with `pio run -e esp32dev_wokwi`, then select **Wokwi: Start Simulator** in VS Code. Wokwi models the RGB matrix output. See the [development guide](docs/DEVELOPMENT.md).
Configuration and security
Keep Wi-Fi passwords, API keys, OAuth credentials, tokens and personal configuration outside version control. Do not commit secrets to this repository.
Scope
This repository covers the open-source firmware and associated software documentation. Mechanical designs, enclosure models and manufacturing files are outside its scope and are not licensed by this repository.
License
The software in this repository is licensed under the MIT License.

Copyright (c) 2026 Maciej Urbaniak.
