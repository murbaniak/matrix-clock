# Architecture

Matrix Clock is standalone ESP32 Arduino firmware built with PlatformIO. [main.cpp](../src/main.cpp) assembles hardware, events, display, configuration and services.

## Startup and task ownership

1. Initialize hardware and run the power-on self-test synchronously.
2. Basic builds initialize the event queue and subscriptions, register views, mount storage and initialize credentials. Extended and Full Wokwi builds register views, run regressions once and wait for reset before starting application tasks.
3. Load and apply the configuration, start services and the display engine, and print the Basic startup health report. Arduino's loop then sleeps.

| Owner | Core | Responsibility |
| --- | --- | --- |
| [DisplayEngine](../src/display/DisplayEngine.cpp) | 1 | Drain application events, dispatch to listeners, update display state and render |
| [WiFiService](../src/services/WiFiService.cpp) | 0 | Manage connectivity and publish Wi-Fi state |
| [DateTimeService](../src/services/DateTimeService.cpp) | 0 | Handle time synchronization and publish clock state |

[AppEvents](../src/app/AppEvents.h) defines application messages. [EventQueue](../src/events/EventQueue.cpp) is the cross-task handoff. [EventDispatcher](../src/events/EventDispatcher.cpp) handles subscriptions and delivery in the display context after startup. Keep cross-task producers on the queue and preserve existing event policies.

## Display

[ViewRegistry](../src/display/ViewRegistry.cpp) resolves configured names. [DisplaySequence](../src/display/DisplaySequence.cpp) controls rotation while the display engine coordinates modal views. Time, date, indoor and outdoor temperature, and scrolling text have view implementations. Temperature views consume data when supplied. The checked-in startup has no sensor service supplying live measurements.

Views draw through [Graphics](../src/graphics/Graphics.cpp) into a [FrameBuffer](../src/graphics/FrameBuffer.cpp) using the 5 × 7 font. The display controller coordinates brightness and output. The brightness controller interpolates changes, and the power limiter estimates current before [LedMatrixDriver](../src/display/LedMatrixDriver.cpp) sends pixels through NeoPixelBus. POST uses the graphics path before handing ownership to the display task. The display task continues to report frame rate, stack headroom, brightness and power limiting from its own state. The Basic startup report reads system, storage and service status without reading driver state.
