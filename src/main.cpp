#if defined(MATRIX_PAYLOAD_STORAGE_BENCHMARK) && MATRIX_PAYLOAD_STORAGE_BENCHMARK == 1
#include <Arduino.h>
#include "BoardConfig.h"
#include "core/PayloadStorageBenchmark.h"

void setup()
{
    Serial.begin(BoardConfig::SERIAL_BAUD);
    delay(200);
    runPayloadStorageBenchmark();
}

void loop()
{
    delay(1000);
}
#else
#include "diagnostics/StartupHeapTrace.h"
#include "diagnostics/OperationHeapTrace.h"

#include <Arduino.h>
#include <esp_timer.h>
#include <esp_heap_caps.h>
#include "config/BrightnessChanges.h"
#include "config/ConfigurationMailbox.h"
#include "core/FlashWriteCoordinator.h"
#include "core/ManagedHeapBackend.h"
#include "core/OperationScheduler.h"
#include "core/PayloadManager.h"
#include <bootloader_random.h>
#include <esp_random.h>
#include <memory>
#include <new>
#include <cstdio>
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
#include "diagnostics/Diagnostics.h"

#include "events/EventQueue.h"
#include "events/EventDispatcher.h"
#include "events/EventListener.h"
#include "events/EventScheduler.h"

#include "config/ConfigurationManager.h"
#include "config/ConfigurationPatchParser.h"
#include "services/AmbientLightService.h"
#include "services/PresenceSensorService.h"
#include "services/IndoorTemperatureService.h"
#include "config/ConfigurationStorage.h"
#include "config/CredentialStorage.h"
#include "config/WiFiCredentials.h"

#include "services/DateTimeService.h"
#include "services/WiFiService.h"
#include "services/RestDevelopmentServer.h"
#include "services/OpenMeteoProvider.h"
#include "services/WeatherService.h"
#include "services/ButtonService.h"
#include "services/TelemetryService.h"

#include "app/AppEvents.h"
#include "app/AppTopics.h"
#include "app/InputController.h"
#include "app/SettingsMailbox.h"

#include "views/TimeView.h"
#include "views/DateView.h"
#include "views/IndoorTemperatureView.h"
#include "views/OutdoorTemperatureView.h"
#include "views/TextView.h"
#include "views/CopyrightView.h"
#include "views/OutdoorHumidityView.h"
#include "views/PressureView.h"
#include "views/SettingsView.h"
#include "views/ProvisioningView.h"

// --------------------------------------------------
// Event infrastructure
// --------------------------------------------------

static FlashWriteCoordinator flashWriteCoordinator;
ConfigurationStorage configurationStorage(flashWriteCoordinator);
CredentialStorage credentialStorage(flashWriteCoordinator);

ConfigurationManager configurationManager(
    configurationStorage,
    credentialStorage
);

EventQueue eventQueue;

EventDispatcher eventDispatcher(eventQueue);

static ManagedHeapBackend payloadBackend;
static PayloadManager payloadManager(payloadBackend);
static EventScheduler eventScheduler(payloadManager);

// --------------------------------------------------
// Application services
// --------------------------------------------------

DateTimeService dateTimeService(eventScheduler, configurationManager);

WiFiService wifiService;
OpenMeteoProvider weatherProvider;
OperationScheduler operationScheduler;
WeatherService weatherService(eventScheduler, dateTimeService, weatherProvider, configurationManager,
                              operationScheduler);
ButtonService buttonService(eventScheduler, configurationManager);
static TelemetryService telemetryService;
static EventScheduler::ConsumerId telemetryConsumer = EventSchedulerTypes::InvalidConsumer;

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
    flashWriteCoordinator,
    eventDispatcher,
    eventScheduler,
    viewRegistry,
    displaySequence
);

DisplayController displayController(displayEngine);

// --------------------------------------------------
// Application views
// --------------------------------------------------

TimeView timeView;
DateView dateView;

IndoorTemperatureView indoorTemperatureView(telemetryService);
OutdoorTemperatureView outdoorTemperatureView(telemetryService);

OutdoorHumidityView humidityView(telemetryService);
PressureView pressureView(telemetryService);
TextView textView;
CopyrightView copyrightView;
GlobalAppearanceConfig globalAppearance;
BackgroundTimeline globalBackgroundTimeline;
void applyAppearance(const DisplayConfig& config)
{
    globalAppearance = config.appearance;
    const auto now = static_cast<uint64_t>(esp_timer_get_time()) / 1000;
    globalBackgroundTimeline.configure(globalAppearance.animation.effect, now);
    timeView.useGlobalAppearance(globalAppearance, config.views.time.appearance, &globalBackgroundTimeline, now);
    dateView.useGlobalAppearance(globalAppearance, config.views.date.appearance, &globalBackgroundTimeline, now);
    indoorTemperatureView.useGlobalAppearance(globalAppearance, config.views.indoor.appearance, &globalBackgroundTimeline, now);
    outdoorTemperatureView.useGlobalAppearance(globalAppearance, config.views.outdoor.appearance, &globalBackgroundTimeline, now);
    humidityView.useGlobalAppearance(globalAppearance, config.views.humidity.appearance, &globalBackgroundTimeline, now);
    pressureView.useGlobalAppearance(globalAppearance, config.views.pressure.appearance, &globalBackgroundTimeline, now);
    textView.useGlobalAppearance(globalAppearance, config.views.text.appearance, &globalBackgroundTimeline, now);
    copyrightView.useGlobalAppearance(globalAppearance, config.views.copyright.appearance, &globalBackgroundTimeline, now);
}
SettingsView settingsView;
ProvisioningView provisioningView(wifiService);
AmbientLightService ambientLightService(eventScheduler);
PresenceSensorService presenceSensorService(eventScheduler);
IndoorTemperatureService indoorTemperatureService(eventScheduler);
SettingsMailbox settingsMailbox;
ConfigurationMailbox configurationMailbox;
BrightnessChanges brightnessChanges;
void applyDisplaySettings();
InputController inputController(displayEngine, settingsView, settingsMailbox, brightnessChanges, weatherService,
                                applyDisplaySettings, configurationManager);

void applyDisplaySettings()
{
    // Display-task storage stays off the render stack. Copy only when the
    // owner has published a newer revision, then apply outside its lock.
    static DisplayConfig displayConfig;
    static uint32_t revision = 0;
    if (!configurationManager.copyDisplayConfig(displayConfig, revision))
        return;

    const auto normalTime = displayEngine.normalPresentationTime();
    const auto presentationTime = [normalTime](const View& view) {
        return displayEngine.configurationPresentationTime(view, normalTime);
    };
    const auto& views = displayConfig.views;
    timeView.configure(views.time, displayConfig.use24HourFormat, presentationTime(timeView));
    dateView.configure(views.date, displayConfig.dateFormat, presentationTime(dateView));
    indoorTemperatureView.configure(views.indoor, displayConfig.temperatureUnit, presentationTime(indoorTemperatureView));
    outdoorTemperatureView.configure(views.outdoor, displayConfig.temperatureUnit, presentationTime(outdoorTemperatureView));
    humidityView.configure(views.humidity, presentationTime(humidityView));
    pressureView.configure(views.pressure, displayConfig.pressureUnit, presentationTime(pressureView));
    textView.configure(views.text, presentationTime(textView));
    copyrightView.configure(views.copyright, presentationTime(copyrightView));
    applyAppearance(displayConfig);
    displayEngine.configureManualViewTimeout(displayConfig.manualViewTimeoutMs);
    displayEngine.replaceSequence(displayConfig.sequence, views.modes());
    inputController.configureBrightnessOverlay(displayConfig.overlays.brightness);
    settingsView.applyConfig(displayConfig.overlays.settings);
}

// --------------------------------------------------
// Hardware initialization
// --------------------------------------------------

bool initializeHardware()
{
    using namespace BoardConfig;

#if defined(WOKWI_SIMULATION)
    // Temporary checkpoints for the intermittent pre-POST software restart stall.
    Serial.println("[STARTUP] Radar GPIO setup begin");
    Serial.flush();
#endif
    pinMode(RADAR_OUT, INPUT);

#if defined(WOKWI_SIMULATION)
    Serial.println("[STARTUP] Radar GPIO setup complete; LED initialization begin");
    Serial.flush();
#endif
    STARTUP_HEAP_POINT("led.begin");
    const bool displayReady = display.begin();
    STARTUP_HEAP_POINT("led.end");
    if (!displayReady)
        return false;

    display.setBrightness(
        BoardConfig::LED_DEFAULT_BRIGHTNESS
    );
    return true;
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

    if (!eventDispatcher.subscribe(AppEvents::SettingsUpdated, inputController))
    {
        Serial.println("[APP] InputController subscription failed");
        return false;
    }

    if (!eventDispatcher.subscribe(AppEvents::SettingsUpdated, indoorTemperatureView))
    {
        Serial.println("[APP] Sensor event subscription failed");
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
    bool missing = false;

    if (!configurationManager.getWiFiCredentials(credentials, &missing))
    {
        Serial.println(
            "[APP] Wi-Fi credential retrieval failed"
        );

        return false;
    }

    STARTUP_HEAP_POINT("wifi.task.before");
    if (!wifiService.begin(config.wifi, credentials, missing))
    {
        Serial.println(
            "[APP] WiFiService initialization failed"
        );

        return false;
    }

    STARTUP_HEAP_POINT("wifi.task.after");
    DateTimeRuntimeConfig runtimeConfig{};

#if defined(MATRIX_CLOCK_SIMULATED_TIME)
    runtimeConfig.mode = DateTimeMode::Simulated;
#else
    runtimeConfig.mode = DateTimeMode::Ntp;
#endif

    runtimeConfig.initialUtcTimestamp = 1798761595LL;

    STARTUP_HEAP_POINT("ntp.task.before");
    if (!dateTimeService.begin(
            config.dateTime,
            runtimeConfig))
    {
        Serial.println(
            "[APP] DateTimeService initialization failed"
        );

        return false;
    }

    STARTUP_HEAP_POINT("ntp.task.after");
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
        viewRegistry.registerView("humidity", humidityView) &&
        viewRegistry.registerView("pressure", pressureView) &&
        viewRegistry.registerView("text", textView) &&
        viewRegistry.registerView(CopyrightView::Id, copyrightView);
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
                entry.durationMs))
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
    timeView.configure(views.time, config->display.use24HourFormat);
    dateView.configure(views.date, config->display.dateFormat);
    indoorTemperatureView.configure(views.indoor, config->display.temperatureUnit);
    indoorTemperatureView.configureSensor(config->sensors.temperature);
    outdoorTemperatureView.configure(views.outdoor, config->display.temperatureUnit);
    humidityView.configure(views.humidity);
    pressureView.configure(views.pressure, config->display.pressureUnit);
    textView.configure(views.text);
    copyrightView.configure(views.copyright);
    applyAppearance(config->display);

    if (!initializeDisplaySequence(config->display.sequence))
    {
        Serial.println("[APP] Display sequence initialization failed");
        return false;
    }

    if (!displayEngine.configureManualViewTimeout(config->display.manualViewTimeoutMs))
    {
        Serial.println("[APP] Manual view timeout configuration failed");
        return false;
    }

    displayEngine.setViewAvailability(views.modes());
    settingsView.configure(config->display.overlays.settings, EditableSettings::from(*config), &settingsMailbox);
    settingsView.setTelemetryService(telemetryService);
    displayEngine.setTelemetryService(telemetryService);
    settingsView.setAddressProvider([] { return wifiService.localAddress(); });
    settingsView.setWiFiSetupRequester([] { return wifiService.requestProvisioning(); });
    displayEngine.configureProvisioning(provisioningView);
    displayEngine.configureButtonInput(buttonService, inputController);
    inputController.synchronizeAuxConfig();
    inputController.configureBrightness(config->display.brightness, config->display.overlays.brightness);
    if (!displayEngine.configureBrightness(config->display.brightness, config->sensors.ambientLight.staleTimeoutMs))
    {
        Serial.println("[APP] Brightness configuration failed");
        return false;
    }

#if MATRIX_CLOCK_HTTP
    restDevelopmentServer.initialize(*config, credentialStorage, configurationManager, dateTimeService,
                                     weatherService, wifiService, settingsMailbox, operationScheduler,
                                     flashWriteCoordinator);
#endif
    if (!initializeServices(config->services))
    {
        Serial.println("[APP] Service initialization failed");
        return false;
    }

    displayEngine.configureMeasurementFreshness({
        {config->sensors.temperature.enabled, config->sensors.temperature.staleTimeoutMs},
        {config->sensors.ambientLight.enabled, config->sensors.ambientLight.staleTimeoutMs},
        {config->sensors.presence.enabled, config->sensors.presence.staleTimeoutMs}
    });
    telemetryService.configureWeather(configurationManager.weatherEnabled(), configurationManager.weatherEpoch());
    if (!ambientLightService.begin(config->sensors.ambientLight))
        Serial.println("[APP] AmbientLightService could not start");
    displayEngine.configurePresence(config->sensors.presence);
    if (!presenceSensorService.begin(config->sensors.presence))
        Serial.println("[APP] PresenceSensorService could not start");
    if (!indoorTemperatureService.begin(config->sensors.temperature))
        Serial.println("[APP] IndoorTemperatureService could not start");

    STARTUP_HEAP_POINT("sensors.after.weather.task.before");
    if (!weatherService.begin())
        Serial.println("[APP] WeatherService could not start");
    STARTUP_HEAP_POINT("weather.task.after");

    return true;
}

// --------------------------------------------------
// Storage initialization
// --------------------------------------------------

static bool drainStartupLedTransmission()
{
    constexpr int64_t SettleUs = 1000;
    const auto deadlineUs = esp_timer_get_time() + PowerOnSelfTest::TransmissionTimeoutUs;

    while (esp_timer_get_time() < deadlineUs)
    {
        if (display.isTransmissionComplete())
        {
            const auto settledAtUs = esp_timer_get_time() + SettleUs;
            if (settledAtUs >= deadlineUs)
                return false;
            while (esp_timer_get_time() < settledAtUs)
                vTaskDelay(1);
            return esp_timer_get_time() < deadlineUs &&
                   display.isTransmissionComplete() &&
                   esp_timer_get_time() < deadlineUs;
        }
        vTaskDelay(1);
    }
    return false;
}

[[noreturn]] static void abortLedStartup(const char* stage, const char* reason)
{
    Serial.printf("[STARTUP] ERROR: %s: %s; startup halted before storage initialization\r\n",
                  stage, reason);
    // Returning from setup would allow Arduino to enter the persistence loop.
    for (;;)
        vTaskDelay(pdMS_TO_TICKS(1000));
}

void initializeConfigurationStorage()
{
    STARTUP_HEAP_POINT("littlefs.before");
    if (!configurationStorage.begin())
    {
        Serial.println("[APP] Continuing without persistent storage");
    }
    STARTUP_HEAP_POINT("littlefs.after");
}

void initializeCredentialStorage()
{
    STARTUP_HEAP_POINT("nvs.before");
    if (!credentialStorage.begin())
    {
        Serial.println(
            "[CREDENTIALS] Storage unavailable; "
            "continuing without persistent credentials"
        );
    }
    STARTUP_HEAP_POINT("nvs.after");
}

// --------------------------------------------------
// Application setup
// --------------------------------------------------

void setup()
{
#ifdef MATRIX_STARTUP_HEAP_TRACE
    StartupHeap::setupStartedUs = esp_timer_get_time();
    const auto setupHeap = StartupHeap::read();
    const auto resetReason = esp_reset_reason();
#endif
    ConfigurationBootId bootId{};
    bootloader_random_enable();
    esp_fill_random(bootId.data(), bootId.size());
    bootloader_random_disable();
    configurationManager.setBootId(bootId);
    configurationMailbox.asyncMutation.setBootId(bootId);
    Serial.begin(BoardConfig::SERIAL_BAUD);

    delay(200);
#ifdef MATRIX_STARTUP_HEAP_TRACE
    char resetLine[48];
    std::snprintf(resetLine, sizeof(resetLine), "[HEAP-START] reset_reason=%u", unsigned(resetReason));
    Serial.println(resetLine);
    StartupHeap::print("setup.entry", setupHeap);
    StartupHeap::point("serial.ready");
#endif

    Serial.println();
    Serial.println("========================");
    Serial.println("Matrix Clock starting...");
    Serial.println("========================");

    const auto registerPolicy = [](AppTopics::TopicId topic, const AppTopics::NotificationPolicy& policy,
                                   const char* name) {
        if (!eventScheduler.registerNotificationPolicy(topic, policy))
            abortLedStartup("EventScheduler policy registration", name);
    };
    registerPolicy(AppTopics::DateTimeChanged, AppTopics::DateTimeChangedPolicy, "DateTimeChanged");
    registerPolicy(AppTopics::WeatherChanged, AppTopics::WeatherChangedPolicy, "WeatherChanged");
    registerPolicy(AppTopics::ButtonStateChanged, AppTopics::ButtonStateChangedPolicy, "ButtonStateChanged");
    registerPolicy(AppTopics::AmbientLightChanged, AppTopics::AmbientLightChangedPolicy, "AmbientLightChanged");
    registerPolicy(AppTopics::PresenceChanged, AppTopics::PresenceChangedPolicy, "PresenceChanged");
    registerPolicy(AppTopics::IndoorTemperatureChanged, AppTopics::IndoorTemperatureChangedPolicy,
                   "IndoorTemperatureChanged");

    // Initialize hardware.
    if (!initializeHardware())
        abortLedStartup("LED initialization", "backend setup or initial black-frame submission failed");

    // POST runs synchronously before the display
    // task takes ownership of the graphics subsystem.

#if defined(WOKWI_SIMULATION)
    Serial.println("[STARTUP] POST begin");
    Serial.flush();
#endif
    STARTUP_HEAP_POINT("post.before");
    const bool postSucceeded = post.run();
    STARTUP_HEAP_POINT("post.after");
    if (!postSucceeded)
        abortLedStartup("POST", "required LED transmission failed");
#if defined(WOKWI_SIMULATION)
    Serial.println("[STARTUP] POST complete");
    Serial.flush();
#endif

    // Both POST paths converge here before storage can touch flash.
    if (!drainStartupLedTransmission())
        abortLedStartup("LED drain", "quiescence not confirmed after settling within 250 ms");

    // Initialize graphics.

    graphics.setFont(font5x7);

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

    initializeConfigurationStorage();
    initializeCredentialStorage();

    STARTUP_HEAP_POINT("configuration.before");
    if (!initializeApplicationConfiguration())
    {
        Serial.println("[APP] Configuration initialization failed");
        // Startup storage must not be used by the runtime loop without a display task.
        for (;;)
            vTaskDelay(pdMS_TO_TICKS(1000));
    }

    STARTUP_HEAP_POINT("configuration.and.services.after");

    // Start the display task.
    // From this point onward, DisplayEngine owns
    // event dispatching and graphics rendering.

    STARTUP_HEAP_POINT("display.task.before");
    if (!displayEngine.begin())
    {
        Serial.println(
            "[APP] ERROR: Display engine failed"
        );

        for (;;)
            vTaskDelay(pdMS_TO_TICKS(1000));
    }

    const auto haltSchedulerStartup = [](const char* reason) {
        Serial.printf("[STARTUP] ERROR: EventScheduler: %s; startup halted\r\n", reason);
        for (;;)
            vTaskDelay(pdMS_TO_TICKS(1000));
    };
    const auto registerDisplayConsumer = [&](SchedulerEventListener& listener,
                                             AppTopics::TopicId topic, const char* name) {
        const auto consumer = eventScheduler.registerConsumer(listener, displayEngine.taskHandle());
        if (consumer == EventSchedulerTypes::InvalidConsumer)
            haltSchedulerStartup(name);
        if (!eventScheduler.subscribeNotification(consumer, topic))
            haltSchedulerStartup(name);
        return consumer;
    };
    registerDisplayConsumer(timeView, AppTopics::DateTimeChanged, "TimeView");
    registerDisplayConsumer(dateView, AppTopics::DateTimeChanged, "DateView");
    const auto inputConsumer = registerDisplayConsumer(inputController, AppTopics::ButtonStateChanged, "InputController");
    const auto displayConsumer = registerDisplayConsumer(displayEngine, AppTopics::AmbientLightChanged,
                                                         "DisplayEngine ambient light");
    if (!eventScheduler.subscribeNotification(displayConsumer, AppTopics::PresenceChanged))
        haltSchedulerStartup("DisplayEngine presence subscription failed");
    displayEngine.setSchedulerConsumer(inputConsumer);

    telemetryConsumer = eventScheduler.registerConsumer(telemetryService, xTaskGetCurrentTaskHandle());
    if (telemetryConsumer == EventSchedulerTypes::InvalidConsumer)
        haltSchedulerStartup("TelemetryService consumer registration failed");
    if (!eventScheduler.subscribeNotification(telemetryConsumer, AppTopics::WeatherChanged) ||
        !eventScheduler.subscribeNotification(telemetryConsumer, AppTopics::AmbientLightChanged) ||
        !eventScheduler.subscribeNotification(telemetryConsumer, AppTopics::PresenceChanged) ||
        !eventScheduler.subscribeNotification(telemetryConsumer, AppTopics::IndoorTemperatureChanged))
        haltSchedulerStartup("TelemetryService subscription failed");

    if (!eventScheduler.freezeRegistration())
        haltSchedulerStartup("registration freeze failed");

    configurationStorage.enableRuntimeWriteProtection();
    credentialStorage.enableRuntimeWriteProtection();
    STARTUP_HEAP_POINT("display.task.after");
    if (!buttonService.begin())
        Serial.println("[APP] ButtonService could not start");

    Serial.println(
        "[APP] Initialization complete"
    );
    Diagnostics::reportBasic(configurationStorage, credentialStorage, dateTimeService, weatherService);
#if MATRIX_CLOCK_HTTP
    restDevelopmentServer.publishStorage(configurationStorage.getTotalBytes(), configurationStorage.getUsedBytes());
    restDevelopmentServer.permit(true);
#endif
}

// --------------------------------------------------
// Arduino application loop
// --------------------------------------------------

void loop()
{
    using Scheduler = OperationScheduler;
    using Operation = Scheduler::Operation;
    static Scheduler::IntentToken ownerIntent;
    static Operation ownerOperation = Operation::ConfigurationSave;
    const auto cancelOwnerIntent = [&]
    {
        if (ownerIntent.generation)
        {
            operationScheduler.cancel(ownerIntent);
            ownerIntent = {};
        }
    };
    const auto tryOwner = [&](Operation operation, Scheduler::Priority priority)
    {
        if (ownerIntent.generation && ownerOperation != operation)
        {
            if (priority != Scheduler::Priority::High)
                return Scheduler::PermitToken{};
            cancelOwnerIntent();
        }
        if (!ownerIntent.generation)
        {
            ownerOperation = operation;
            ownerIntent = operationScheduler.request(Scheduler::Producer::ConfigurationOwner,
                                                     operation, priority, Scheduler::nowMs());
        }
        const auto permit = operationScheduler.tryAcquire(ownerIntent, Scheduler::nowMs());
        if (permit.generation)
            ownerIntent = {};
        return permit;
    };

    // The caller keeps protection through result handling and any successful reboot.
    const auto runSystemPersistence = [](bool factoryReset, uint64_t nowMs,
                                         const BrightnessChange& brightness, FlashWriteGuard& protection)
    {
        if (!factoryReset && configurationManager.resetLocked())
            return ConfigurationUpdateResult::ResetPending;

        protection = flashWriteCoordinator.acquire();
        if (!protection)
            return ConfigurationUpdateResult::PersistenceFailed;

        if (!factoryReset)
            return configurationManager.flushForRestart(nowMs, viewRegistry, brightness, protection);

        auto validation = std::unique_ptr<ValidationResult>(new (std::nothrow) ValidationResult{});
        if (!validation)
            return ConfigurationUpdateResult::PersistenceFailed;

        return configurationManager.factoryReset(viewRegistry, *validation, false, &protection);
    };
    const auto reboot = []()
    {
        Serial.println("[SYSTEM] Operation complete; restarting");
        Serial.flush();
        ESP.restart();
    };
#if MATRIX_CLOCK_HTTP
    auto& mutations = configurationMailbox.asyncMutation;
    MutationKind kind = MutationKind::Patch;
    const auto systemMutation = mutations.queuedSystem(kind);
    static bool restSystemReserved = false;
    if (systemMutation)
    {
        using Result = ConfigurationUpdateResult;
        const bool factoryReset = kind == MutationKind::FactoryReset;
        const auto operation = factoryReset ? Operation::FactoryResetPersistence : Operation::RestartPersistence;
        const auto rejectSystemMutation = [&](Result result)
        {
            if (ownerOperation == operation)
                cancelOwnerIntent();
            if (restSystemReserved)
            {
                settingsMailbox.releaseSystemOperation();
                restSystemReserved = false;
            }
            mutations.complete(systemMutation, result);
        };
        if (configurationManager.resetLocked())
            rejectSystemMutation(Result::ResetPending);
        else if (!restSystemReserved && !(restSystemReserved = settingsMailbox.reserveSystemOperation()))
            rejectSystemMutation(Result::OperationConflict);
        else
        {
            Scheduler::Lease permit(operationScheduler, tryOwner(operation, Scheduler::Priority::High));
            if (permit)
            {
                const auto execution = mutations.claim(systemMutation, kind);
                if (!execution.id)
                {
                    permit.reset();
                    rejectSystemMutation(Result::OperationConflict);
                }
                else
                {
                    configurationMailbox.suspend();
                    const auto pendingBrightness = brightnessChanges.freeze();
                    const auto now = static_cast<uint64_t>(esp_timer_get_time()) / 1000;
                    FlashWriteGuard rebootProtection;
                    const auto status = runSystemPersistence(factoryReset, now, pendingBrightness, rebootProtection);
                    const bool resetPending = factoryReset && configurationManager.resetLocked();
                    if (factoryReset && (resetPending || status == Result::Success))
                        brightnessChanges.discard();

                    if (status == Result::Success || resetPending)
                    {
                        // Keep settings, mailbox and slot admission closed until reboot or boot recovery.
                        mutations.complete(systemMutation, resetPending ? Result::ResetPending : status);
                        permit.reset();
                        if (!resetPending)
                            reboot();
                        return;
                    }
                    brightnessChanges.resume();
                    configurationMailbox.resume();
                    permit.reset();
                    rejectSystemMutation(status);
                }
            }
        }
    }
#endif
    const auto reconcileSensors = []
    {
        static uint32_t appliedRevision = 0;
        const auto revision = configurationManager.getRevision();
        if (revision == appliedRevision)
            return;
        appliedRevision = revision;
        const auto ambient = configurationManager.ambientLightConfig();
        const auto indoor = configurationManager.temperatureSensorConfig();
        const auto presencePolicy = configurationManager.presenceConfig();
        displayEngine.configureMeasurementFreshness({
            {indoor.enabled, indoor.staleTimeoutMs},
            {ambient.enabled, ambient.staleTimeoutMs},
            {presencePolicy.enabled, presencePolicy.staleTimeoutMs}
        });
        telemetryService.configureWeather(configurationManager.weatherEnabled(), configurationManager.weatherEpoch());
        ambientLightService.configure(ambient);
        indoorTemperatureService.configure(indoor);
        presenceSensorService.configure(presencePolicy);
        displayEngine.configurePresence(presencePolicy);
    };
    reconcileSensors();
    const auto reconcileBrightnessPolicy = []
    {
        const auto ambientPolicy = configurationManager.ambientLightConfig();
        const auto& brightnessPolicy = configurationManager.brightnessConfig();
        static auto submittedBrightness = brightnessPolicy;
        static auto submittedStaleTimeout = ambientPolicy.staleTimeoutMs;
        if (!submittedBrightness.sameAutomaticPolicy(brightnessPolicy) ||
            submittedStaleTimeout != ambientPolicy.staleTimeoutMs)
        {
            displayEngine.submitBrightnessPolicy(brightnessPolicy, ambientPolicy.staleTimeoutMs);
            submittedBrightness = brightnessPolicy;
            submittedStaleTimeout = ambientPolicy.staleTimeoutMs;
        }
    };
    reconcileBrightnessPolicy();
    static SettingsResult pendingResult;
    static bool systemResult = false;
    static bool settingsResultPending = false;
    const auto reconcileConfiguration = [&](uint32_t beforeRevision, uint8_t beforeManual, uint8_t appendedViews)
    {
        const auto manual = configurationManager.brightnessConfig().manualPercent;
        if (manual != beforeManual)
            brightnessChanges.discardManual();
        if (configurationManager.getRevision() != beforeRevision)
        {
            reconcileSensors();
            reconcileBrightnessPolicy();
            pendingResult = {0, configurationManager.editableSettings(),
                             ConfigurationUpdateResult::Success, NormalViewCount, appendedViews,
                             manual == beforeManual ? uint8_t{0} : manual};
            settingsResultPending = true;
            systemResult = false;
        }
    };
    static SettingsRequest request;
    static bool requestPending = false;
    static AsyncMutationSlot::SystemExclusion physicalSystemExclusion;
    if (!settingsResultPending && !requestPending)
        requestPending = settingsMailbox.take(request);
    const bool systemPending = requestPending && request.operation != SystemOperation::None;
    Scheduler::Lease systemPermit(operationScheduler,
        systemPending && physicalSystemExclusion.tryReserve(configurationMailbox.asyncMutation) ?
        tryOwner(request.operation == SystemOperation::Restart ? Operation::RestartPersistence :
                                                                 Operation::FactoryResetPersistence,
                 Scheduler::Priority::High) : Scheduler::PermitToken{});
    if (requestPending && (!systemPending || systemPermit))
    {
        requestPending = false;
        const auto requestTime = static_cast<uint64_t>(esp_timer_get_time()) / 1000;
        auto status = ConfigurationUpdateResult::Success;
        systemResult = request.operation != SystemOperation::None;
        uint8_t appendedView = NormalViewCount;
        if (!systemResult)
        {
            status = configurationManager.applySetting(request.change, requestTime, viewRegistry, &appendedView);
            if (status == ConfigurationUpdateResult::Success)
                reconcileSensors();
        }
        else
        {
            configurationMailbox.suspend();
#if MATRIX_CLOCK_HTTP
            restDevelopmentServer.permit(false);
#endif
            const auto pendingBrightness = brightnessChanges.freeze();
            FlashWriteGuard rebootProtection;
            const bool factoryReset = request.operation != SystemOperation::Restart;
            status = runSystemPersistence(factoryReset, requestTime, pendingBrightness, rebootProtection);
            if (factoryReset && (configurationManager.resetLocked() || status == ConfigurationUpdateResult::Success))
                brightnessChanges.discard();

            systemPermit.reset();
            if (status == ConfigurationUpdateResult::Success)
            {
                reboot();
                return;
            }
            if (!configurationManager.resetLocked())
            {
                brightnessChanges.resume();
                configurationMailbox.resume();
#if MATRIX_CLOCK_HTTP
                restDevelopmentServer.permit(true);
#endif
            }
            physicalSystemExclusion.reset();
        }

        pendingResult = {request.id, configurationManager.editableSettings(), status, appendedView,
                         0, 0, request.producer};
        settingsResultPending = true;
        Serial.printf("[SETTINGS] Request %lu result %u\r\n",
                      static_cast<unsigned long>(request.id), static_cast<unsigned>(status));
    }
    if (!settingsResultPending)
    {
        if (auto* exchange = configurationMailbox.claim())
        {
            auto status = ConfigurationUpdateResult::Success;
            const auto beforeRevision = configurationManager.getRevision();
            const auto beforeManual = configurationManager.brightnessConfig().manualPercent;
            uint8_t appendedViews = 0;
            const auto now = static_cast<uint64_t>(esp_timer_get_time()) / 1000;
            bool passwordOperation = false;
            if (const auto* edit = std::get_if<ConfigurationEdit>(&exchange->data))
                status = configurationManager.applyEdit(*edit, exchange->expected, now, viewRegistry, appendedViews);
#if MATRIX_CLOCK_HTTP
            else if (auto* patch = std::get_if<JsonDocument>(&exchange->data))
                status = configurationManager.applyMergePatch(*patch, exchange->expected, now, viewRegistry, appendedViews);
            else if (auto* password = std::get_if<AdministratorPasswordChange>(&exchange->data))
            {
                passwordOperation = true;
                Serial.printf("[REST-DEV] Password owner wait=%lld us\r\n",
                    static_cast<long long>(esp_timer_get_time() - password->submittedUs));
                status = credentialStorage.setAdministratorPassword(password->bytes, password->size)
                    ? ConfigurationUpdateResult::Success : ConfigurationUpdateResult::PersistenceFailed;
                exchange->data.emplace<std::monostate>();
            }
            if (passwordOperation || std::holds_alternative<JsonDocument>(exchange->data))
            {
                constexpr auto caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
                Serial.printf("[REST-DEV] Owner %s=%llu ms free=%u min=%u largest=%u stack=%u B\r\n",
                    passwordOperation ? "password" : "patch",
                    static_cast<unsigned long long>(esp_timer_get_time() / 1000 - now),
                    static_cast<unsigned>(heap_caps_get_free_size(caps)),
                    static_cast<unsigned>(heap_caps_get_minimum_free_size(caps)),
                    static_cast<unsigned>(heap_caps_get_largest_free_block(caps)),
                    static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
            }
#endif
            if (!passwordOperation && status == ConfigurationUpdateResult::Success)
            {
                reconcileConfiguration(beforeRevision, beforeManual, appendedViews);
                if (!configurationManager.copySnapshot(exchange->data.emplace<ConfigurationSnapshot>()))
                    status = ConfigurationUpdateResult::NotInitialized;
            }
            exchange->result = status;
            configurationMailbox.complete();
        }
    }
#if MATRIX_CLOCK_HTTP
    if (!physicalSystemExclusion && !settingsResultPending)
    {
        const auto id = configurationMailbox.asyncMutation.queued(MutationKind::Patch);
        if (id)
        {
            Scheduler::Lease permit(operationScheduler,
                tryOwner(Operation::ConfigurationPatch, Scheduler::Priority::High));
            if (permit)
            {
                const auto patch = configurationMailbox.asyncMutation.claim(id, MutationKind::Patch);
                if (patch.payload)
                {
                    OperationHeapTrace heapTrace("config.patch");
                    const auto beforeRevision = configurationManager.getRevision();
                    const auto beforeManual = configurationManager.brightnessConfig().manualPercent;
                    uint8_t appendedViews = 0;
                    ConfigurationUpdateResult status;
                    {
                        JsonDocument document;
                        const auto parsed = ConfigurationPatchParser::parse(patch.payload, patch.length, document);
                        using ParseError = ConfigurationPatchParser::Error;
                        if (parsed.error == ParseError::Success)
                        {
                            const auto now = static_cast<uint64_t>(esp_timer_get_time()) / 1000;
                            status = configurationManager.applyMergePatch(
                                document, patch.expected, now, viewRegistry, appendedViews);
                        }
                        else
                        {
                            status = parsed.error == ParseError::NoMemory
                                ? ConfigurationUpdateResult::ResourceUnavailable
                                : ConfigurationUpdateResult::ValidationFailed;
                        }
                    }
                    uint32_t appliedRevision = 0;
                    if (status == ConfigurationUpdateResult::Success)
                    {
                        reconcileConfiguration(beforeRevision, beforeManual, appendedViews);
                        appliedRevision = configurationManager.getRevision();
                    }
                    configurationMailbox.asyncMutation.complete(patch.id, status, appliedRevision);
                    using Result = ConfigurationUpdateResult;
                    heapTrace.setResult(status == Result::Success ? "success" :
                        status == Result::ResourceUnavailable ? "resource_unavailable" :
                        status == Result::ValidationFailed ? "validation_failed" :
                        status == Result::RevisionConflict ? "revision_conflict" :
                        status == Result::ResetPending ? "reset_pending" : "failed");
                }
            }
        }
    }
#endif
    if (settingsResultPending &&
        eventQueue.publish(AppEvents::createSettingsUpdated(pendingResult)) == PublishResult::Enqueued)
    {
        pendingResult = {};
        settingsResultPending = false;
        configurationManager.runtimeHandedOff();
        if (systemResult)
            settingsMailbox.releaseSystemOperation();
    }

    if (!configurationManager.resetLocked())
        wifiService.commitVerifiedCandidate(configurationManager, flashWriteCoordinator);

    static WeatherService::Resolution pendingLocation{};
    static uint64_t nextLocationSaveMs = 0;
    if (weatherService.takeResolution(pendingLocation))
        nextLocationSaveMs = 0;
    if (pendingLocation.generation != configurationManager.locationResolutionRequest().generation)
        pendingLocation = {};

    const auto nowMs = static_cast<uint64_t>(esp_timer_get_time()) / 1000;
    const auto pending = brightnessChanges.ready(nowMs);
    const bool saveSettings = configurationManager.settingsSaveReady(nowMs);
    // Join a pending settings write at its existing deadline.
    const bool locationReady = pendingLocation.generation && nowMs >= nextLocationSaveMs &&
        (!configurationManager.settingsSavePending() || saveSettings);
    const bool saveReady = !systemPending && !configurationManager.resetLocked() &&
        (locationReady || saveSettings || pending.manualPercent || pending.automaticCorrectionPercent);
    if (ownerIntent.generation &&
        ((ownerOperation == Operation::LocationSave && (!locationReady || !saveReady)) ||
         (ownerOperation == Operation::ConfigurationSave && (!saveReady || locationReady))))
        cancelOwnerIntent();

    Scheduler::Lease savePermit(operationScheduler, saveReady ?
        tryOwner(locationReady ? Operation::LocationSave : Operation::ConfigurationSave,
                 Scheduler::Priority::Normal) : Scheduler::PermitToken{});
    if (savePermit)
    {
        const auto previousRevision = configurationManager.getRevision();
        const auto result = saveSettings
            ? [&]
            {
                OperationHeapTrace heapTrace("config.save");
                const auto status = configurationManager.persistSettings(nowMs, viewRegistry, pending,
                    locationReady ? &pendingLocation.location : nullptr, pendingLocation.generation);
                using Result = ConfigurationUpdateResult;
                heapTrace.setResult(status == Result::Success ? "success" :
                    status == Result::PersistenceFailed ? "persistence_failed" :
                    status == Result::RevisionConflict ? "revision_conflict" :
                    status == Result::ResetPending ? "reset_pending" : "failed");
                return status;
            }()
            : locationReady
                ? configurationManager.commitResolvedLocation(
                    pendingLocation.location, pendingLocation.generation, viewRegistry)
                : configurationManager.commitBrightness(pending, viewRegistry);
        if (locationReady)
        {
            STARTUP_HEAP_POINT("location.persistence.completed");
        }
        savePermit.reset();
        const bool saved = result == ConfigurationUpdateResult::Success;

        if (locationReady)
        {
            if (result == ConfigurationUpdateResult::PersistenceFailed)
            {
                nextLocationSaveMs = nowMs + ConfigurationSaveDelayMs;
                Serial.println("[LOCATION] Save failed, retry scheduled");
            }
            else
            {
                pendingLocation = {};
                if (saved)
                {
                    Serial.println("[LOCATION] Resolved location persisted");
#if MATRIX_CLOCK_HTTP
                    constexpr auto caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
                    Serial.printf("[LOCATION] Persistence heap: free=%u min=%u largest=%u\r\n",
                                  static_cast<unsigned>(heap_caps_get_free_size(caps)),
                                  static_cast<unsigned>(heap_caps_get_minimum_free_size(caps)),
                                  static_cast<unsigned>(heap_caps_get_largest_free_block(caps)));
#endif
                }
            }
        }
#if MATRIX_CLOCK_HTTP
        if (saved)
            restDevelopmentServer.publishStorage(configurationStorage.getTotalBytes(), configurationStorage.getUsedBytes());
#endif
        if ((saveSettings || !locationReady) && (pending.manualPercent || pending.automaticCorrectionPercent))
            brightnessChanges.finish(pending.generation, saved,
                                     static_cast<uint64_t>(esp_timer_get_time()) / 1000);
        if (saveSettings)
        {
            if (saved)
                Serial.println("[SETTINGS] Configuration saved");
            else
                Serial.println("[SETTINGS] Save failed, retry scheduled");
        }
        else if (!locationReady && !saved)
            Serial.printf("[BRIGHTNESS] Save failed, retry scheduled (%u)\r\n", static_cast<unsigned>(result));
        else if (!locationReady && configurationManager.getRevision() != previousRevision)
            Serial.println("[BRIGHTNESS] Configuration saved");
    }
#if MATRIX_CLOCK_HTTP
    restDevelopmentServer.publishStack(0, weatherService.stackHeadroom());
#endif
    constexpr TickType_t PeriodicWaitTicks = pdMS_TO_TICKS(1000);
    const TickType_t waitStarted = xTaskGetTickCount();
    for (;;)
    {
        auto elapsed = static_cast<TickType_t>(xTaskGetTickCount() - waitStarted);
        if (elapsed >= PeriodicWaitTicks)
            break;

        if (telemetryConsumer != EventSchedulerTypes::InvalidConsumer &&
            eventScheduler.dispatchPending(telemetryConsumer) != 0)
            continue;

        elapsed = static_cast<TickType_t>(xTaskGetTickCount() - waitStarted);
        // Let the wait consume the wake. A notification posted during dispatch
        // or just before blocking makes the wait return immediately.
        if (elapsed < PeriodicWaitTicks)
            ulTaskNotifyTake(pdTRUE, PeriodicWaitTicks - elapsed);
    }
}
#endif
