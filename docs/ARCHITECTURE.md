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

[InputController](../src/app/InputController.cpp) receives button events on the display
task. Outside settings, SELECT short press advances through enabled sequence entries,
including manual-only entries, and restarts the manual timeout. SELECT long press or SET
short press opens settings. A SET press that dismisses a brightness overlay consumes that
gesture. PLUS and MINUS adjust brightness outside modals. AUX long press temporarily
restarts the ESP32, and AUX short press remains unassigned.

## Physical settings menu

[MenuNavigation](../src/menu/MenuNavigation.h) traverses static definitions using a four-level
stack and preserves each parent's selection. [SettingsView](../src/views/SettingsView.cpp)
uses the existing modal path outside the view registry. It renders one selected label with
independent appearance and scroll state. PLUS and MINUS select the previous and next item
on taps or repeats. SET enters a submenu or activates the selected item. SELECT backs out
one level or exits at the root, and SELECT long press exits from any level. The display
task associates each gesture with its original modal context so a held button cannot act
in the next context. The menu dismisses after 60 seconds by default, counting from entry
or the last navigation action.

The root contains Display, Views, Time and System. Navigation and the System Exit action
are active. Other leaf entries show `NOT AVAILABLE` on selection.

The menu has priority over the temporary overlay and sequence. Opening it dismisses
brightness feedback and pauses the active entry's duration, manual timeout and scrolling
state. Dismissal resumes the same entry without an exit and re-entry. Events still reach
normal views, services continue, and the Arduino loop continues pending saves. Labels that
fit are centered by default and longer labels use the shared scroller. The power limiter
still sees the complete frame.

The physical menu will contain essential operational settings. Reusable value editors and
configuration transactions are planned for Step 27.2. Advanced configuration belongs to
the planned embedded web interface, which will use a versioned REST API. Physical menu
and API clients will share ConfigurationManager and application services. The API is also
intended for potential mobile and home automation clients.

## Display

[ViewRegistry](../src/display/ViewRegistry.cpp) resolves configured names. [DisplaySequence](../src/display/DisplaySequence.cpp) controls rotation while the display engine coordinates modal views. Time, date, indoor and outdoor temperature, and scrolling text have view implementations.

Views draw through [Graphics](../src/graphics/Graphics.cpp) into a [FrameBuffer](../src/graphics/FrameBuffer.cpp) using the 5 × 7 font. The display controller coordinates brightness and output. The brightness controller interpolates changes, and the power limiter estimates current before [LedMatrixDriver](../src/display/LedMatrixDriver.cpp) sends pixels through NeoPixelBus. POST uses the graphics path before handing ownership to the display task. The display task continues to report frame rate, stack headroom, brightness and power limiting from its own state. The Basic startup report reads system, storage and service status without reading driver state.

The display task resolves the active view after dispatch and sequence updates, then clears the
entire framebuffer to that view's effective background. Configurable views compose shared
appearance settings. Local brightness scales the foreground and background independently,
and drawing replaces foreground pixels directly. A hidden clock colon uses the background
color. Settings has its own configurable appearance. The driver combines global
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
uses the existing simulated reading of 23 °C until the indoor sensor service is implemented.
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
