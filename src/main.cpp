
#include <Arduino.h>
#include <memory>
#include <new>
#include <cstring>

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

#if defined(ENABLE_DIAGNOSTICS) && ENABLE_DIAGNOSTICS
#include "diagnostics/ConfigurationTest.h"
#include "diagnostics/PowerLimiterTest.h"
#include "diagnostics/EventQueueTest.h"
#include "diagnostics/EventDispatcherTest.h"
#include "diagnostics/ViewRegistryTest.h"
#include "diagnostics/DisplaySequenceTest.h"
#include "diagnostics/ConfigurationSerializerTest.h"
#include "diagnostics/ConfigurationStorageTest.h"
#include "diagnostics/ConfigurationManagerTest.h"
#include "diagnostics/CredentialStorageTest.h"
#endif

#include "events/EventQueue.h"
#include "events/EventDispatcher.h"
#include "events/EventListener.h"

#include "config/ConfigurationManager.h"
#include "config/ConfigurationStorage.h"
#include "config/CredentialStorage.h"
#include "config/WiFiCredentials.h"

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

ConfigurationStorage configurationStorage;
CredentialStorage credentialStorage;

ConfigurationManager configurationManager(
    configurationStorage,
    credentialStorage
);

EventQueue eventQueue;

EventDispatcher eventDispatcher(eventQueue);

// --------------------------------------------------
// Application services
// --------------------------------------------------

DateTimeService dateTimeService(eventQueue);

WiFiService wifiService;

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

TimeView timeView;
DateView dateView;

TemperatureView indoorTemperatureView(
    TemperatureSource::Indoor,
    23
);

TemperatureView outdoorTemperatureView(
    TemperatureSource::Outdoor,
    -5
);

ScrollingTextView scrollingTextView;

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

bool initializeServices(const ServicesConfig& config)
{
    WiFiCredentials credentials{};

    if (!configurationManager.getWiFiCredentials(credentials))
    {
        Serial.println(
            "[APP] Wi-Fi credential retrieval failed"
        );

        return false;
    }

    WiFiConfig wifiConfig = config.wifi;

    bool connectionAllowed =
        configurationManager.hasWiFiCredentials();

#ifdef WOKWI_SIMULATION

    // Wokwi provides an open network without credentials.

    if (std::strcmp(wifiConfig.ssid, "Wokwi-GUEST") == 0)
    {
        connectionAllowed = true;
    }

#endif

    if (wifiConfig.enabled && !connectionAllowed)
    {
        Serial.println(
            "[APP] Wi-Fi disabled at runtime: "
            "matching credentials unavailable"
        );

        wifiConfig.enabled = false;
    }

    if (!wifiService.begin(wifiConfig, credentials))
    {
        Serial.println(
            "[APP] WiFiService initialization failed"
        );

        return false;
    }

    DateTimeRuntimeConfig runtimeConfig{};

#ifdef WOKWI_SIMULATION

    runtimeConfig.mode = DateTimeMode::Ntp;

#else

    runtimeConfig.mode = DateTimeMode::Simulated;

#endif

    runtimeConfig.initialUtcTimestamp = 1798761595LL;

    if (!dateTimeService.begin(
            config.dateTime,
            runtimeConfig))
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
 
bool initializeDisplaySequence(
    const DisplaySequenceConfig& config)
{
    displaySequence.clear();

    if (config.entryCount == 0 ||
        config.entryCount >
            DisplaySequence::MaxEntries)
    {
        Serial.println(
            "[APP] Invalid display sequence entry count"
        );

        return false;
    }

    for (size_t i = 0; i < config.entryCount; ++i)
    {
        const auto& entry = config.entries[i];

        if (!displaySequence.addEntry(
                entry.id,
                entry.durationMs,
                entry.enabled))
        {
            Serial.printf(
                "[APP] Failed to add sequence entry %u\r\n",
                static_cast<unsigned>(i)
            );

            displaySequence.clear();

            return false;
        }
    }

    if (!displaySequence.isValid())
    {
        Serial.println(
            "[APP] Invalid display sequence"
        );

        displaySequence.clear();

        return false;
    }

    return true;
}


// --------------------------------------------------
// Application configuration initialization
// --------------------------------------------------

bool initializeApplicationConfiguration()
{
#ifdef WOKWI_SIMULATION
    constexpr auto profile = ConfigurationProfile::Wokwi;
#else
    constexpr auto profile = ConfigurationProfile::Production;
#endif

    std::unique_ptr<ApplicationConfig> config(
        new (std::nothrow) ApplicationConfig{});

    if (!config)
    {
        Serial.println("[CONFIG] Snapshot allocation failed");
        return false;
    }

    {
        std::unique_ptr<ValidationResult> result(
            new (std::nothrow) ValidationResult{});

        if (!result)
        {
            Serial.println("[CONFIG] Validation result allocation failed");
            return false;
        }

        if (!configurationManager.begin(profile, viewRegistry, *result))
        {
            for (size_t i = 0; i < result->errorCount(); ++i)
            {
                const auto* error = result->getError(i);
                Serial.printf("[CONFIG] %s: %s\r\n",
                              error->path, error->message);
            }
            if (result->isTruncated())
            {
                Serial.println("[CONFIG] Additional validation errors omitted");
            }
            return false;
        }
    }

    uint32_t revision = 0;
    if (!configurationManager.getSnapshot(*config, revision))
    {
        Serial.println("[CONFIG] Snapshot retrieval failed");
        return false;
    }

    Serial.printf("[CONFIG] Profile: %s, schema: %u, revision: %lu\r\n",
                  profile == ConfigurationProfile::Wokwi ? "Wokwi" : "Production",
                  static_cast<unsigned>(config->schemaVersion),
                  static_cast<unsigned long>(revision));


    const auto& views = config->display.views;
    timeView.configure(views.time);
    dateView.configure(views.date);
    indoorTemperatureView.configure(views.indoor);
    outdoorTemperatureView.configure(views.outdoor);
    scrollingTextView.configure(views.scrolling);

    if (!initializeDisplaySequence(config->display.sequence))
    {
        Serial.println("[APP] Display sequence initialization failed");
        return false;
    }

    if (!displayEngine.configureBrightness(config->display.brightness))
    {
        Serial.println("[APP] Brightness configuration failed");
        return false;
    }

    if (!initializeServices(config->services))
    {
        Serial.println("[APP] Service initialization failed");
        return false;
    }

    return true;
}

// --------------------------------------------------
// Storage initialization
// --------------------------------------------------

void initializeConfigurationStorage()
{
    const uint32_t heapBefore =
        ESP.getFreeHeap();

    if (!configurationStorage.begin())
    {
        Serial.println(
            "[APP] Continuing without persistent storage"
        );

        return;
    }

    const uint32_t heapAfter =
        ESP.getFreeHeap();

    Serial.printf(
        "[STORAGE] Heap before mount: %u bytes\r\n",
        static_cast<unsigned>(heapBefore)
    );

    Serial.printf(
        "[STORAGE] Heap after mount:  %u bytes\r\n",
        static_cast<unsigned>(heapAfter)
    );

    Serial.printf(
        "[STORAGE] Mount heap change: %+ld bytes\r\n",
        static_cast<long>(heapAfter) -
        static_cast<long>(heapBefore)
    );
}

void initializeCredentialStorage()
{
    const uint32_t heapBefore = ESP.getFreeHeap();

    const bool initialized =
        credentialStorage.begin();

    const uint32_t heapAfter = ESP.getFreeHeap();

    Serial.printf(
        "[CREDENTIALS] Heap before initialization: %lu bytes\r\n",
        static_cast<unsigned long>(heapBefore)
    );

    Serial.printf(
        "[CREDENTIALS] Heap after initialization:  %lu bytes\r\n",
        static_cast<unsigned long>(heapAfter)
    );

    Serial.printf(
        "[CREDENTIALS] Initialization heap change: %ld bytes\r\n",
        static_cast<long>(heapAfter) -
        static_cast<long>(heapBefore)
    );

    if (!initialized)
    {
        Serial.println(
            "[CREDENTIALS] Storage unavailable; "
            "continuing without persistent credentials"
        );
    }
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

    // Run functional diagnostics when enabled.

#if defined(ENABLE_DIAGNOSTICS) && ENABLE_DIAGNOSTICS

/*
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

    */

#endif

    // Initialize graphics.

    graphics.setFont(font5x7);

#if defined(ENABLE_DIAGNOSTICS) && ENABLE_DIAGNOSTICS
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

#endif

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

#if defined(ENABLE_DIAGNOSTICS) && ENABLE_DIAGNOSTICS

    /* 
    if (!ConfigurationTest::run(viewRegistry))
    {
        Serial.println("[APP] Configuration tests failed");
        return;
    }

    if (!ConfigurationSerializerTest::run(viewRegistry))
    {
        Serial.println(
            "[ERROR] Configuration serializer tests failed"
        );

        return;
    }  
    */  

#endif    

    initializeConfigurationStorage();
    initializeCredentialStorage();

    #if defined(ENABLE_DIAGNOSTICS) && ENABLE_DIAGNOSTICS

    /* 
    if (!ConfigurationStorageTest::run(
            configurationStorage,
            viewRegistry))
    {
        Serial.println(
            "[WARNING] Configuration storage tests "
            "failed or were skipped"
        );
    
    }
    */

    // CredentialStorageTest::run();

    if (!ConfigurationManagerTest::run(
            configurationStorage,
            viewRegistry))
    {
        Serial.println(
            "[APP] ConfigurationManager integration tests "
            "failed or were skipped"
        );

        return;
    }
  
    #endif

 
    if (!initializeApplicationConfiguration())
    {
        Serial.println("[APP] Configuration initialization failed");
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



