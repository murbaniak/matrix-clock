# Matrix Clock


An ESP32-based smart LED matrix clock built using C++, PlatformIO and the Arduino framework. The project aims to provide a configurable, extensible clock with environmental sensing, network services and an interactive user interface.
## Project status

BOW-01 LED matrix test and BOW-04 immediate display ON/OFF are closed with
functional and Wokwi acceptance. The read-only architecture review is next.
[Checkpoint results](docs/PROJECT_STATUS.md#bow-01-and-bow-04-checkpoint) ·
[Execution order](docs/ROADMAP.md#integrated-checkpoint-and-next-work)

Steps 33–37 and 38.1–38.3 are complete within their accepted software and
Wokwi scope. Step 38 is complete and the
[software candidate](docs/RELEASE_CANDIDATE.md) is accepted for commissioning.
Physical hardware has arrived and assembly is in progress.
[Step 32 commissioning](docs/HARDWARE.md#step-32-commissioning-order) remains
open. See the [roadmap](docs/ROADMAP.md) and [acceptance history](docs/PROJECT_STATUS.md).

## Features

- Live matrix power estimates and system diagnostics, with global brightness
  and gamma controls in the Web editor.

- ESP32 clock with a 27 × 9 addressable matrix, physical GRBW output and Wokwi GRB simulation.
- Time, date, indoor and outdoor temperature, and configurable TextView with scrolling and solid or animated backgrounds.
- NTP synchronization, Open-Meteo Weather and runtime location configuration.
- Ambient-light brightness control and presence-based dimming, blanking and wake.
- Physical settings, Wi-Fi setup and authenticated REST and web administration in Production Basic for trusted intranets.
- Schema 25 configuration in LittleFS and application credentials in NVS. Supported restart and confirmed factory reset.
- SELECT, PLUS, MINUS and SET controls, plus configurable AUX gestures.
- LED matrix test in System → Administration, immediate display ON/OFF in
  Display → General, and a shared status bar across the five Web UI pages.

[Future enhancements](docs/ROADMAP.md#future-bow) are outside the initial release.
Google Calendar integration is indefinitely deferred.

Target hardware
Component	Description
ESP32-WROOM-32	30-pin development board
SK6812 RGBW	27 × 9 addressable LED matrix
BH1750	I2C ambient light sensor
MAX6675	K-type thermocouple interface for indoor temperature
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

Build Production Basic with `pio run -e esp32dev`. Use the matching
Production LittleFS image and follow the
[serial deployment and recovery instructions](docs/DEVELOPMENT.md#production-deployment-and-recovery).
Simulation
Build with `pio run -e esp32dev_wokwi`, then select **Wokwi: Start Simulator** in VS Code. Wokwi models the RGB matrix output. See the [development guide](docs/DEVELOPMENT.md).
Configuration and security
Keep Wi-Fi passwords, API keys, OAuth credentials, tokens and personal configuration outside version control. Do not commit secrets to this repository.
Scope
This repository covers the open-source firmware and associated software documentation. Mechanical designs, enclosure models and manufacturing files are outside its scope and are not licensed by this repository.
License
The software in this repository is licensed under the MIT License.

Copyright (c) 2026 Maciej Urbaniak.
