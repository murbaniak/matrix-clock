#include "diagnostics/StartupHeapTrace.h"

#include <Arduino.h>
#include <esp_timer.h>
#include <esp_heap_caps.h>
#include "config/BrightnessChanges.h"
#include "config/ConfigurationMailbox.h"
#include <bootloader_random.h>
#include <esp_random.h>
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
#include "diagnostics/Diagnostics.h"

#include "events/EventQueue.h"
#include "events/EventDispatcher.h"
#include "events/EventListener.h"

#include "config/ConfigurationManager.h"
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

#include "app/AppEvents.h"
#include "app/InputController.h"
#include "app/SettingsMailbox.h"

#include "views/TimeView.h"
#include "views/DateView.h"
#include "views/IndoorTemperatureView.h"
#include "views/OutdoorTemperatureView.h"
#include "views/TextView.h"
#include "views/SettingsView.h"
#include "views/ProvisioningView.h"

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

DateTimeService dateTimeService(eventQueue, configurationManager);

WiFiService wifiService;
OpenMeteoProvider weatherProvider;
WeatherService weatherService(eventQueue, dateTimeService, weatherProvider, configurationManager);
ButtonService buttonService(eventQueue);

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

IndoorTemperatureView indoorTemperatureView;
OutdoorTemperatureView outdoorTemperatureView;

TextView textView;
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
    textView.useGlobalAppearance(globalAppearance, config.views.text.appearance, &globalBackgroundTimeline, now);
}
SettingsView settingsView;
ProvisioningView provisioningView(wifiService);
AmbientLightService ambientLightService(eventQueue);
PresenceSensorService presenceSensorService(eventQueue);
IndoorTemperatureService indoorTemperatureService(eventQueue);
SettingsMailbox settingsMailbox;
ConfigurationMailbox configurationMailbox;
BrightnessChanges brightnessChanges;
void applyDisplaySettings();
InputController inputController(displayEngine, settingsView, brightnessChanges, applyDisplaySettings);

void applyDisplaySettings()
{
    // Display-task storage stays off the render stack. Copy only when the
    // owner has published a newer revision, then apply outside its lock.
    static DisplayConfig displayConfig;
    static uint32_t revision = 0;
    if (!configurationManager.copyDisplayConfig(displayConfig, revision))
        return;

    const auto nowMs = displayEngine.normalPresentationTime();
    const auto& views = displayConfig.views;
    timeView.configure(views.time, displayConfig.use24HourFormat, nowMs);
    dateView.configure(views.date, displayConfig.dateFormat, nowMs);
    indoorTemperatureView.configure(views.indoor, displayConfig.temperatureUnit, nowMs);
    outdoorTemperatureView.configure(views.outdoor, displayConfig.temperatureUnit, nowMs);
    textView.configure(views.text, nowMs);
    applyAppearance(displayConfig);
    displayEngine.configureManualViewTimeout(displayConfig.manualViewTimeoutMs);
    displayEngine.replaceSequence(displayConfig.sequence, views.modes());
    inputController.configureBrightnessOverlay(displayConfig.overlays.brightness);
    settingsView.applyConfig(displayConfig.overlays.settings);
    settingsView.applyAppearanceSettings(displayConfig);
}

// --------------------------------------------------
// Hardware initialization
// --------------------------------------------------

void initializeHardware()
{
    using namespace BoardConfig;

#if defined(WOKWI_SIMULATION) && MATRIX_RUN_APPLICATION
    // Temporary checkpoints for the intermittent pre-POST software restart stall.
    Serial.println("[STARTUP] Radar GPIO setup begin");
    Serial.flush();
#endif
    pinMode(RADAR_OUT, INPUT);

#if defined(WOKWI_SIMULATION) && MATRIX_RUN_APPLICATION
    Serial.println("[STARTUP] Radar GPIO setup complete; LED initialization begin");
    Serial.flush();
#endif
    STARTUP_HEAP_POINT("led.begin");
    display.begin();
    STARTUP_HEAP_POINT("led.end");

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

    if (!eventDispatcher.subscribe(AppEvents::SettingsUpdated, inputController) ||
        !eventDispatcher.subscribe(AppEvents::ButtonInput, inputController))
    {
        Serial.println("[APP] InputController subscription failed");
        return false;
    }

    if (!eventDispatcher.subscribe(AppEvents::WeatherChanged, outdoorTemperatureView) ||
        !eventDispatcher.subscribe(AppEvents::IndoorTemperatureChanged, indoorTemperatureView) ||
        !eventDispatcher.subscribe(AppEvents::IndoorTemperatureChanged, settingsView) ||
        !eventDispatcher.subscribe(AppEvents::AmbientLightChanged, displayEngine) ||
        !eventDispatcher.subscribe(AppEvents::AmbientLightChanged, settingsView) ||
        !eventDispatcher.subscribe(AppEvents::PresenceChanged, displayEngine))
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
        viewRegistry.registerView("text", textView);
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
    outdoorTemperatureView.configure(views.outdoor, config->display.temperatureUnit);
    textView.configure(views.text);
    applyAppearance(config->display);
    settingsView.applyAppearanceSettings(config->display);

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
    settingsView.setAddressProvider([] { return wifiService.localAddress(); });
    settingsView.setWiFiSetupRequester([] { return wifiService.requestProvisioning(); });
    displayEngine.configureProvisioning(provisioningView);
    inputController.configureBrightness(config->display.brightness, config->display.overlays.brightness);
    if (!displayEngine.configureBrightness(config->display.brightness, config->sensors.ambientLight.staleTimeoutMs))
    {
        Serial.println("[APP] Brightness configuration failed");
        return false;
    }

#if MATRIX_CLOCK_HTTP
    restDevelopmentServer.initialize(*config, credentialStorage, configurationManager, dateTimeService,
                                     wifiService, settingsMailbox);
#endif
    if (!initializeServices(config->services))
    {
        Serial.println("[APP] Service initialization failed");
        return false;
    }

    displayEngine.configureMeasurementFreshness({
        {config->sensors.temperature.enabled, config->sensors.temperature.staleTimeoutMs},
        {config->sensors.ambientLight.enabled, config->sensors.ambientLight.staleTimeoutMs},
        {config->sensors.presence.enabled, config->sensors.presence.staleTimeoutMs},
        configurationManager.weatherEnabled(), configurationManager.weatherEpoch()
    });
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
#if MATRIX_RUN_APPLICATION
    ConfigurationBootId bootId{};
    bootloader_random_enable();
    esp_fill_random(bootId.data(), bootId.size());
    bootloader_random_disable();
    configurationManager.setBootId(bootId);
#endif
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

    // Initialize hardware.
    initializeHardware();

    // POST runs synchronously before the display
    // task takes ownership of the graphics subsystem.

#if defined(WOKWI_SIMULATION) && MATRIX_RUN_APPLICATION
    Serial.println("[STARTUP] POST begin");
    Serial.flush();
#endif
    STARTUP_HEAP_POINT("post.before");
    post.run();
    STARTUP_HEAP_POINT("post.after");
#if defined(WOKWI_SIMULATION) && MATRIX_RUN_APPLICATION
    Serial.println("[STARTUP] POST complete");
    Serial.flush();
#endif

    // Initialize graphics.

    graphics.setFont(font5x7);

#if MATRIX_RUN_APPLICATION
    // Initialize the event queue and register
    // event subscriptions before starting tasks.

    if (!initializeEventInfrastructure())
    {
        Serial.println(
            "[APP] ERROR: Event infrastructure initialization failed"
        );

        return;
    }

#endif

    // Register application views.

    if (!registerViews())
    {
        Serial.println(
            "[APP] ERROR: View registration failed"
        );

        return;
    }

#if !MATRIX_RUN_APPLICATION
    Diagnostics::runRegression(viewRegistry);
    return;
#else
    initializeConfigurationStorage();
    initializeCredentialStorage();

    STARTUP_HEAP_POINT("configuration.before");
    if (!initializeApplicationConfiguration())
    {
        Serial.println("[APP] Configuration initialization failed");
        return;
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

        return;
    }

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
#endif
}

// --------------------------------------------------
// Arduino application loop
// --------------------------------------------------

void loop()
{
#if MATRIX_RUN_APPLICATION
    const auto runFactoryReset = [](bool prepareOnly = false)
    {
        auto validation = std::unique_ptr<ValidationResult>(new (std::nothrow) ValidationResult{});
        return validation ? configurationManager.factoryReset(viewRegistry, *validation, prepareOnly)
                          : ConfigurationUpdateResult::PersistenceFailed;
    };
    const auto reboot = []()
    {
        Serial.println("[SYSTEM] Operation complete; restarting");
        Serial.flush();
        ESP.restart();
    };
#if MATRIX_CLOCK_HTTP
    static auto restSystemOperation = SystemOperation::None;
    const auto releaseRestSystem = []()
    {
        if (!configurationManager.resetLocked())
        {
            brightnessChanges.resume();
            configurationMailbox.resume();
            restDevelopmentServer.permit(true);
        }
        settingsMailbox.releaseSystemOperation();
    };
    if (restSystemOperation != SystemOperation::None)
    {
        const auto response = configurationMailbox.takeResponse();
        if (response == ConfigurationMailbox::Response::Pending)
        {
            vTaskDelay(pdMS_TO_TICKS(10));
            return;
        }
        const auto operation = restSystemOperation;
        restSystemOperation = SystemOperation::None;
        if (response == ConfigurationMailbox::Response::Sent)
        {
            restDevelopmentServer.permit(false);
            const auto status = operation == SystemOperation::Restart ? ConfigurationUpdateResult::Success :
                runFactoryReset();
            if (status == ConfigurationUpdateResult::Success)
            {
                reboot();
                return;
            }
            Serial.printf("[SYSTEM] Accepted reset failed (%u)\r\n", static_cast<unsigned>(status));
        }
        else if (configurationManager.resetLocked())
            restDevelopmentServer.permit(false);
        releaseRestSystem();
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
            {presencePolicy.enabled, presencePolicy.staleTimeoutMs},
            configurationManager.weatherEnabled(), configurationManager.weatherEpoch()
        });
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
    static WeatherService::Resolution pendingLocation{};
    static uint64_t nextLocationSaveMs = 0;
    {
        if (weatherService.takeResolution(pendingLocation))
            nextLocationSaveMs = 0;
        const uint64_t locationNow = static_cast<uint64_t>(esp_timer_get_time()) / 1000;
        if (pendingLocation.generation && locationNow >= nextLocationSaveMs &&
            weatherService.tryBeginLocationPersistence())
        {
            const auto result = configurationManager.commitResolvedLocation(
                pendingLocation.location, pendingLocation.generation, viewRegistry);
            STARTUP_HEAP_POINT("location.persistence.completed");
            weatherService.finishLocationPersistence(pendingLocation.generation);
            if (result == ConfigurationUpdateResult::PersistenceFailed)
            {
                nextLocationSaveMs = locationNow + ConfigurationSaveDelayMs;
                Serial.println("[LOCATION] Save failed, retry scheduled");
            }
            else
            {
                pendingLocation = {};
                if (result == ConfigurationUpdateResult::Success)
                {
                    Serial.println("[LOCATION] Resolved location persisted");
#if MATRIX_CLOCK_HTTP
                    constexpr auto caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
                    Serial.printf("[LOCATION] Persistence heap: free=%u min=%u largest=%u\r\n",
                                  static_cast<unsigned>(heap_caps_get_free_size(caps)),
                                  static_cast<unsigned>(heap_caps_get_minimum_free_size(caps)),
                                  static_cast<unsigned>(heap_caps_get_largest_free_block(caps)));
                    restDevelopmentServer.publishStorage(configurationStorage.getTotalBytes(), configurationStorage.getUsedBytes());
#endif
                }
            }
        }
    }

    static SettingsResult pendingResult;
    static bool systemResult = false;
    static bool settingsResultPending = false;
    SettingsRequest request;
    if (!settingsResultPending && settingsMailbox.take(request))
    {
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
            if (request.operation == SystemOperation::Restart)
            {
                status = configurationManager.flushForRestart(requestTime, viewRegistry, pendingBrightness);
            }
            else
            {
                status = runFactoryReset();
                if (configurationManager.resetLocked() || status == ConfigurationUpdateResult::Success)
                    brightnessChanges.discard();
            }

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
        }

        pendingResult = {request.id, status, configurationManager.editableSettings(), appendedView};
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
            else if (const auto* operation = std::get_if<SystemOperation>(&exchange->data))
            {
                if (!settingsMailbox.reserveSystemOperation())
                {
                    exchange->result = ConfigurationUpdateResult::OperationConflict;
                    configurationMailbox.complete();
                    return;
                }
                configurationMailbox.suspend();
                const auto pendingBrightness = brightnessChanges.freeze();
                status = *operation == SystemOperation::Restart
                    ? configurationManager.flushForRestart(now, viewRegistry, pendingBrightness)
                    : runFactoryReset(true);
                if (configurationManager.resetLocked())
                    brightnessChanges.discard();
                const auto prepared = *operation;
                exchange->result = status;
                const bool waiting = configurationMailbox.complete();
                if (waiting && status == ConfigurationUpdateResult::Success)
                    restSystemOperation = prepared;
                else
                {
                    if (configurationManager.resetLocked())
                        restDevelopmentServer.permit(false);
                    releaseRestSystem();
                }
                return;
            }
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
                const auto manual = configurationManager.brightnessConfig().manualPercent;
                if (manual != beforeManual)
                    brightnessChanges.discardManual();
                if (configurationManager.getRevision() != beforeRevision)
                {
                    reconcileSensors();
                    reconcileBrightnessPolicy();
                    pendingResult = {0, status, configurationManager.editableSettings(), NormalViewCount, appendedViews,
                                     manual == beforeManual ? uint8_t{0} : manual};
                    settingsResultPending = true;
                    systemResult = false;
                }
                if (!configurationManager.copySnapshot(exchange->data.emplace<ConfigurationSnapshot>()))
                    status = ConfigurationUpdateResult::NotInitialized;
            }
            exchange->result = status;
            configurationMailbox.complete();
        }
    }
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
        wifiService.commitVerifiedCandidate(configurationManager);

    const auto nowMs = static_cast<uint64_t>(esp_timer_get_time()) / 1000;
    const auto pending = brightnessChanges.ready(nowMs);
    const bool saveSettings = configurationManager.settingsSaveReady(nowMs);
    if (!configurationManager.resetLocked() &&
        (saveSettings || pending.manualPercent || pending.automaticCorrectionPercent))
    {
        const auto previousRevision = configurationManager.getRevision();
        const auto result = saveSettings
            ? configurationManager.persistSettings(nowMs, viewRegistry, pending)
            : configurationManager.commitBrightness(pending, viewRegistry);
        const bool saved = result == ConfigurationUpdateResult::Success;
#if MATRIX_CLOCK_HTTP
        if (saved)
            restDevelopmentServer.publishStorage(configurationStorage.getTotalBytes(), configurationStorage.getUsedBytes());
#endif
        if (pending.manualPercent || pending.automaticCorrectionPercent)
            brightnessChanges.finish(pending.generation, saved,
                                     static_cast<uint64_t>(esp_timer_get_time()) / 1000);
        if (saveSettings)
        {
            if (saved)
                Serial.println("[SETTINGS] Configuration saved");
            else
                Serial.println("[SETTINGS] Save failed, retry scheduled");
        }
        else if (!saved)
            Serial.printf("[BRIGHTNESS] Save failed, retry scheduled (%u)\r\n", static_cast<unsigned>(result));
        else if (configurationManager.getRevision() != previousRevision)
            Serial.println("[BRIGHTNESS] Configuration saved");
    }
#if MATRIX_CLOCK_HTTP
    restDevelopmentServer.publishStack(0, weatherService.stackHeadroom());
#endif
#endif
    vTaskDelay(pdMS_TO_TICKS(1000));
}
