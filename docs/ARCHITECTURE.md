# Architecture

Matrix Clock is standalone ESP32 Arduino firmware built with PlatformIO. [main.cpp](../src/main.cpp) assembles hardware, events, display, configuration and services.

## Startup and task ownership

1. Initialize hardware and run the power-on self-test synchronously.
2. Basic builds initialize the event queue and subscriptions, register views, mount storage and initialize credentials. Extended and Full Wokwi builds register views, run regressions once and wait for reset before starting application tasks.
3. Load and apply the configuration, start services and the display engine, start ButtonService after the display task is running, and print the Basic startup health report. Arduino's loop owns configuration transactions and accepts resolved-location messages.

| Owner | Core | Responsibility |
| --- | --- | --- |
| [DisplayEngine](../src/display/DisplayEngine.cpp) | 1 | Drain application events, dispatch to listeners, update display state and render |
| [WiFiService](../src/services/WiFiService.cpp) | 0 | Manage connectivity and publish Wi-Fi state |
| [DateTimeService](../src/services/DateTimeService.cpp) | 0 | Synchronize UTC with NTP and publish clock state |
| [WeatherService](../src/services/WeatherService.cpp) | 0 | Own the weather snapshot, run geocoding and HTTPS, schedule retry and expiry |
| [ButtonService](../src/services/ButtonService.cpp) | 0 | Poll and debounce buttons, classify gestures and publish input events |
| Arduino setup and loop | 1 | Own ConfigurationManager and commit validated resolution results |

[AppEvents](../src/app/AppEvents.h) defines application messages. [EventQueue](../src/events/EventQueue.cpp) is the cross-task handoff. [EventDispatcher](../src/events/EventDispatcher.cpp) handles subscriptions and delivery in the display context after startup. Keep cross-task producers on the queue and preserve existing event policies.

## Buttons

ButtonService runs at priority 1 with a 4,096-byte initial stack. It samples active-low GPIO
inputs every 10 ms and debounces each input for 30 ms using monotonic time. It publishes
typed `ButtonInput` events through the FIFO queue with no retention. The event carries
the button ID and action. A full queue drops new button events without retry.

[InputController](../src/app/InputController.cpp) receives these events through the existing
dispatcher on the display task. SELECT short press advances to the next enabled entry and
restarts the configured one-shot manual timeout. Enabled zero-duration entries are available
during manual navigation. Automatic cycling considers enabled positive-duration entries and
leaves a lone automatic entry active without repeated lifecycle calls. Timeout expiry and
modal dismissal restart automatic cycling at its first eligible entry. SELECT long press
ends manual navigation and opens the temporary settings modal, which displays centered `SET`.
While a modal is active, sequence advancement is suspended.
The settings view is supplied directly as a modal and remains outside the configuration view
registry. PLUS and MINUS adjust brightness on short press and repeat outside modals. SELECT
keeps its navigation action and dismisses feedback as part of that action. SET dismisses
feedback. AUX long press temporarily restarts the ESP32 for persistence validation.
AUX short press remains unassigned.

## Display

[ViewRegistry](../src/display/ViewRegistry.cpp) resolves configured names. [DisplaySequence](../src/display/DisplaySequence.cpp) controls rotation while the display engine coordinates modal views. Time, date, indoor and outdoor temperature, and scrolling text have view implementations.

Views draw through [Graphics](../src/graphics/Graphics.cpp) into a [FrameBuffer](../src/graphics/FrameBuffer.cpp) using the 5 × 7 font. The display controller coordinates brightness and output. The brightness controller interpolates changes, and the power limiter estimates current before [LedMatrixDriver](../src/display/LedMatrixDriver.cpp) sends pixels through NeoPixelBus. POST uses the graphics path before handing ownership to the display task. The display task continues to report frame rate, stack headroom, brightness and power limiting from its own state. The Basic startup report reads system, storage and service status without reading driver state.

The display task resolves the active view after dispatch and sequence updates, then clears the
entire framebuffer to that view's effective background. Configurable views compose shared
appearance settings. Local brightness scales the foreground and background independently,
and drawing replaces foreground pixels directly. A hidden clock colon uses the background
color. Settings keeps its white text and black background. The driver combines global
brightness with the existing power limit using the complete frame. Global brightness zero
sends black pixels while rendering, event dispatch and services continue.

Graphics measures and renders the same sequence of glyphs for text and independently
colored symbols, with spacing only between glyphs. [HorizontalScroller](../src/graphics/HorizontalScroller.h) calculates a
horizontal position from monotonic elapsed time and presentation settings. Each consumer
owns its state, and the renderer clips to the consumer's viewport. Views reset their state
on entry. Changes to the glyph sequence, viewport width or presentation restart timing. A
blinking glyph keeps its place in the measured sequence. ScrollingTextView uses the
same presentation path as other text views. Overlays can use the same graphics and
scroller APIs independently of the view registry.

The display task renders a modal first, then an active temporary overlay, then the
sequence view. The overlay owns copied content and its own scrolling state. Behind it,
automatic cycling and the manual timeout pause, while event dispatch continues. Dismissal
releases the pause without re-entering the underlying view. Brightness feedback uses its
own colors, relative brightness, alignment and scrolling, with the same global brightness
and power limiter as the rest of the display. Short content aligns statically. Oversized
content scrolls, and the timeout extends through the forward traversal and endpoint
delay. A new adjustment refreshes the timeout.

Brightness input publishes changed percentages through a small synchronized handoff.
The Arduino loop waits for five seconds of inactivity and asks ConfigurationManager to
patch the latest configuration. A generation check protects newer adjustments during
a save, and failures retry after five seconds. LittleFS remains on the configuration owner.

[OutdoorTemperatureView](../src/views/OutdoorTemperatureView.cpp) listens for retained
`WeatherChanged` events, including while inactive. [IndoorTemperatureView](../src/views/IndoorTemperatureView.cpp)
uses the existing simulated reading of 23 °C until the indoor sensor service in Step 31.
The existing `indoor` and `outdoor` registry IDs still select the two views. Their shared
[TemperatureView](../src/views/TemperatureView.cpp) handles formatting, units, unavailable data
and drawing. It reserves one pixel at each edge and leaves at least one blank column between
the icon and right-aligned text. Wider values that need that space use centered text, as does
the icon-disabled layout.

## Weather and location

WeatherService starts only when enabled and waits for Wi-Fi and successful NTP synchronization.
The task shares idle priority on core 0 so certificate verification can run without starving the idle watchdog in Wokwi. It calls LocationResolver once a suitable unresolved lookup is due, then uses an
`IWeatherProvider` with a resolved location snapshot. OpenMeteoProvider translates the remote
response into a bounded, provider-independent WeatherData payload. WeatherChanged uses
ReplacePending and RetainLatest. The display task renders updates and performs no network work.

A one-item FreeRTOS queue hands successful lookups to the Arduino loop with the original
location key and configuration revision. ConfigurationManager checks both before committing
the name and coordinates together. Failed persistence leaves the authoritative snapshot and
revision intact. WeatherService keeps the resolved fix in its own session snapshot so it can
fetch weather without repeating geocoding. A subsequent boot can retry resolution if no fix
was persisted. Wall time validates certificate dates and observation timestamps. Monotonic
time drives scheduling and expiry. A repeated observation cannot extend its previous expiry.
