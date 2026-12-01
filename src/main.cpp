
#include <Arduino.h>

#include "BoardConfig.h"

#include "graphics/MatrixColor.h"
#include "graphics/FrameBuffer.h"
#include "graphics/Graphics.h"
#include "graphics/Font5x7.h"

#include "display/LedMatrixDriver.h"
#include "display/DisplayEngine.h"
#include "display/ViewRegistry.h"
#include "display/DisplaySequence.h"
#include "display/DisplayController.h"

#include "diagnostics/PowerOnSelfTest.h"
#include "diagnostics/PowerLimiterTest.h"
#include "diagnostics/EventQueueTest.h"
#include "diagnostics/EventDispatcherTest.h"
#include "diagnostics/ViewRegistryTest.h"
#include "diagnostics/DisplaySequenceTest.h"

#include "events/EventQueue.h"
#include "events/EventDispatcher.h"
#include "events/EventListener.h"

#include "services/DateTimeService.h"
#include "services/WiFiService.h"

#include "app/AppEvents.h"

#include "views/TimeView.h"
#include "views/DateView.h"
#include "views/TemperatureView.h"
#include "views/ScrollingTextView.h"

// --------------------------------------------------
// Event infrastructure
// --------------------------------------------------

EventQueue eventQueue;

EventDispatcher eventDispatcher(eventQueue);

// --------------------------------------------------
// Application services
// --------------------------------------------------

DateTimeService dateTimeService(eventQueue);

#ifdef WOKWI_SIMULATION

WiFiConfig wifiConfig
{
    "Wokwi-GUEST",
    "",
    6,
    15000,
    5000,
    250
};

#else

WiFiConfig wifiConfig{};

#endif

WiFiService wifiService(wifiConfig);

// --------------------------------------------------
// Graphics subsystem
// --------------------------------------------------

FrameBuffer frameBuffer;

Graphics graphics(frameBuffer);

Font5x7 font5x7;

LedMatrixDriver display;

// --------------------------------------------------
// Power-on self-test
// --------------------------------------------------

PostConfig postConfig;

PowerOnSelfTest post(
    frameBuffer,
    graphics,
    display,
    postConfig
);

// --------------------------------------------------
// Display engine
// --------------------------------------------------

ViewRegistry viewRegistry;

DisplaySequence displaySequence(
    viewRegistry
);

DisplayEngine displayEngine(
    frameBuffer,
    graphics,
    display,
    eventDispatcher,
    viewRegistry,
    displaySequence
);

DisplayController displayController(displayEngine);

// --------------------------------------------------
// Application views
// --------------------------------------------------

TimeView timeView(
    MatrixColors::White
);

DateView dateView(
    MatrixColors::White
);

TemperatureView indoorTemperatureView(
    TemperatureSource::Indoor,
    23
);

TemperatureView outdoorTemperatureView(
    TemperatureSource::Outdoor,
    -5
);

ScrollingTextView scrollingTextView(
    "MATRIX CLOCK",
    MatrixColors::Green,
    15
);

// --------------------------------------------------
// Hardware initialization
// --------------------------------------------------

void initializeHardware()
{
    using namespace BoardConfig;

    pinMode(BUTTON_SELECT, INPUT_PULLUP);
    pinMode(BUTTON_PLUS,   INPUT_PULLUP);
    pinMode(BUTTON_MINUS,  INPUT_PULLUP);
    pinMode(BUTTON_SET,    INPUT_PULLUP);
    pinMode(BUTTON_AUX,    INPUT_PULLUP);

    pinMode(RADAR_OUT, INPUT);

    display.begin();

    display.setBrightness(
        BoardConfig::LED_DEFAULT_BRIGHTNESS
    );
}

// --------------------------------------------------
// Event infrastructure initialization
// --------------------------------------------------

bool initializeEventInfrastructure()
{
    if (!eventQueue.begin())
    {
        Serial.println(
            "[APP] EventQueue initialization failed"
        );

        return false;
    }

    if (!eventDispatcher.subscribe(
            AppEvents::DateTimeChanged,
            timeView))
    {
        Serial.println(
            "[APP] TimeView subscription failed"
        );

        return false;
    }

    if (!eventDispatcher.subscribe(
            AppEvents::DateTimeChanged,
            dateView))
    {
        Serial.println(
            "[APP] DateView subscription failed"
        );

        return false;
    }

    if (!eventDispatcher.subscribe(
            AppEvents::ModalActivationRequested,
            displayController) ||
        !eventDispatcher.subscribe(
            AppEvents::ModalDismissalRequested,
            displayController))
    {
        Serial.println(
            "[APP] DisplayController subscription failed"
        );

        return false;
    }

    return true;
}

// --------------------------------------------------
// Application service initialization
// --------------------------------------------------

bool initializeServices()
{
#ifdef WOKWI_SIMULATION


    if (!wifiService.begin())
    {
        Serial.println(
            "[APP] WiFiService initialization failed"
        );

        return false;
    }

#endif

    DateTimeConfig dateTimeConfig{};

#ifdef WOKWI_SIMULATION

    dateTimeConfig.mode = DateTimeMode::Ntp;

#else

    dateTimeConfig.mode = DateTimeMode::Simulated;

#endif

    dateTimeConfig.initialUtcTimestamp =
        1798761595LL;

    dateTimeConfig.timezone =
        "CET-1CEST,M3.5.0,M10.5.0/3";
   
    if (!dateTimeService.begin(dateTimeConfig))
    {
        Serial.println(
            "[APP] DateTimeService initialization failed"
        );

        return false;
    }

    return true;
}

// --------------------------------------------------
// View registration
// --------------------------------------------------

bool registerViews()
{
    return
        viewRegistry.registerView("time", timeView) &&
        viewRegistry.registerView("date", dateView) &&
        viewRegistry.registerView("indoor", indoorTemperatureView) &&
        viewRegistry.registerView("outdoor", outdoorTemperatureView) &&
        viewRegistry.registerView("scrolling", scrollingTextView);
}
 
bool initializeDisplaySequence()
{
    return
        displaySequence.addEntry(
            "time",
            10000
        ) &&
        displaySequence.addEntry(
            "date",
            4000
        ) &&
        displaySequence.addEntry(
            "indoor",
            4000
        ) &&
        displaySequence.addEntry(
            "outdoor",
            4000
        ) &&
        displaySequence.addEntry(
            "scrolling",
            7000
        ) &&
        displaySequence.isValid();
}


// --------------------------------------------------
// Application setup
// --------------------------------------------------

void setup()
{
    Serial.begin(BoardConfig::SERIAL_BAUD);

    delay(200);

    Serial.println();
    Serial.println("========================");
    Serial.println("Matrix Clock starting...");
    Serial.println("========================");

    // Initialize hardware.

    initializeHardware();

    // POST runs synchronously before the display
    // task takes ownership of the graphics subsystem.

    post.run();

    // Run functional diagnostics in Wokwi.

#ifdef WOKWI_SIMULATION

    if (!PowerLimiterTest::run())
    {
        Serial.println(
            "[APP] ERROR: Power limiter test failed"
        );

        return;
    }

    if (!EventQueueTest::run())
    {
        Serial.println(
            "[APP] ERROR: Event queue test failed"
        );

        return;
    }

    if (!EventDispatcherTest::run())
    {
        Serial.println(
            "[APP] ERROR: Event dispatcher test failed"
        );

        return;
    }

    if (!ViewRegistryTest::run())
    {
        Serial.println(
            "[APP] ViewRegistry tests failed"
        );

        return;
    }    

    if (!DisplaySequenceTest::run())
    {
        Serial.println(
            "[APP] DisplaySequence tests failed"
        );

        return;
    }

#endif

    // Initialize graphics.

    graphics.setFont(font5x7);

    // Application diagnostics.

    Serial.printf(
        "[APP] Framebuffer size: %u bytes\r\n",
        static_cast<unsigned>(
            sizeof(FrameBuffer)
        )
    );

    Serial.printf(
        "[APP] EventQueue size: %u bytes\r\n",
        static_cast<unsigned>(
            sizeof(EventQueue)
        )
    );

    Serial.printf(
        "[APP] EventDispatcher size: %u bytes\r\n",
        static_cast<unsigned>(
            sizeof(EventDispatcher)
        )
    );

    Serial.printf(
        "[APP] Free heap: %lu bytes\r\n",
        static_cast<unsigned long>(
            ESP.getFreeHeap()
        )
    );

    // Initialize the event queue and register
    // event subscriptions before starting tasks.

    if (!initializeEventInfrastructure())
    {
        Serial.println(
            "[APP] ERROR: Event infrastructure initialization failed"
        );

        return;
    }

    // Register application views.

    if (!registerViews())
    {
        Serial.println(
            "[APP] ERROR: View registration failed"
        );

        return;
    }

    if (!initializeDisplaySequence())
    {
        Serial.println(
            "[APP] Display sequence initialization failed"
        );

        return;
    }

    // Start application services.

    if (!initializeServices())
    {
        Serial.println(
            "[APP] ERROR: Service initialization failed"
        );

        return;
    }

    // Start the display task.
    // From this point onward, DisplayEngine owns
    // event dispatching and graphics rendering.

    if (!displayEngine.begin())
    {
        Serial.println(
            "[APP] ERROR: Display engine failed"
        );

        return;
    }

    Serial.println(
        "[APP] Initialization complete"
    );
}

// --------------------------------------------------
// Arduino application loop
// --------------------------------------------------

void loop()
{
    vTaskDelay(pdMS_TO_TICKS(1000));
}


