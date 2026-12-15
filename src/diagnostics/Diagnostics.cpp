#include "Diagnostics.h"

#include <Arduino.h>
#include <WiFi.h>
#include <esp_timer.h>

#include "../config/ConfigurationStorage.h"
#include "../config/CredentialStorage.h"
#include "../services/DateTimeService.h"
#include "../services/WeatherService.h"

void Diagnostics::reportBasic(
    const ConfigurationStorage& storage,
    const CredentialStorage& credentials,
    const DateTimeService& dateTime,
    const WeatherService& weather)
{
    Serial.printf(
        "[HEALTH] Uptime: %llu s, heap: %u bytes free (%u minimum), "
        "calling task stack: %u bytes minimum free\r\n",
        static_cast<unsigned long long>(esp_timer_get_time() / 1000000),
        static_cast<unsigned>(ESP.getFreeHeap()),
        static_cast<unsigned>(ESP.getMinFreeHeap()),
        static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr))
    );

    Serial.printf(
        "[HEALTH] LittleFS: %s, %u/%u bytes free, credential storage: %s\r\n",
        storage.isAvailable() ? "available" : "unavailable",
        static_cast<unsigned>(storage.getFreeBytes()),
        static_cast<unsigned>(storage.getTotalBytes()),
        credentials.isAvailable() ? "available" : "unavailable"
    );

    Serial.printf(
        "[HEALTH] Wi-Fi: %s, time: %s\r\n",
        WiFi.status() == WL_CONNECTED ? "connected" : "disconnected",
        dateTime.getMode() == DateTimeMode::Simulated ? "simulated" :
        dateTime.hasSynchronized() ? "NTP synchronized" : "NTP awaiting sync"
    );
    weather.reportHealth();
}

#if DIAGNOSTICS_LEVEL >= 1

#ifndef WOKWI_SIMULATION
#error "Regression diagnostics require the Wokwi profile"
#endif

#include "ConfigurationManagerTest.h"
#include "ConfigurationSerializerTest.h"
#include "ConfigurationStorageTest.h"
#include "ConfigurationTest.h"
#include "CredentialStorageTest.h"
#include "DisplaySequenceTest.h"
#include "EventDispatcherTest.h"
#include "EventQueueTest.h"
#include "PowerLimiterTest.h"
#include "ViewRegistryTest.h"
#include "ViewAppearanceTest.h"
#include "ContentPresentationTest.h"
#include "ProvisioningPresentationTest.h"
#include "ConfigurationOwnershipTest.h"
#include "RuntimeCommandTest.h"
#include "WebAssetsTest.h"
#include "RestReadModelTest.h"
#include "RestBasicAuthTest.h"
#include "WeatherTest.h"
#include "ButtonTest.h"
#include "AmbientLightTest.h"
#include "IndoorTemperatureTest.h"
#include "MeasurementFreshnessTest.h"
#include "TemperatureSettingsTest.h"
#include "TemperatureForegroundTest.h"
#include "PresenceSensorTest.h"
#include "PresenceControllerTest.h"
#include "AutomaticBrightnessTest.h"
#include "BrightnessFeedbackTest.h"
#include "SettingsMenuTest.h"
#include "ValueEditorTest.h"

namespace
{
    using Diagnostics::Result;

    Result assertionResult(bool passed)
    {
        return passed ? Result::Passed : Result::Failed;
    }

    void reportResult(unsigned* totals, const char* name, Result result)
    {
        constexpr const char* labels[] =
        {
            "PASS", "FAIL", "SKIPPED", "INCOMPLETE"
        };
        const auto index = static_cast<unsigned>(result);
        ++totals[index];
        Serial.printf("[DIAGNOSTICS] %s: %s\r\n", name, labels[index]);
    }
}

void Diagnostics::runRegression(const ViewRegistry& registry)
{
    Serial.printf("[DIAGNOSTICS] Running level %d\r\n", DIAGNOSTICS_LEVEL);
    unsigned totals[static_cast<unsigned>(Result::Count)]{};

    reportResult(totals, "Power limiter", assertionResult(PowerLimiterTest::run()));
    reportResult(totals, "Event queue", EventQueueTest::run());
    reportResult(totals, "Event dispatcher", EventDispatcherTest::run());
    reportResult(totals, "View registry", assertionResult(ViewRegistryTest::run()));
    reportResult(totals, "View appearance", assertionResult(ViewAppearanceTest::run()));
    reportResult(totals, "Content presentation", assertionResult(ContentPresentationTest::run()));
    reportResult(totals, "Provisioning presentation", assertionResult(ProvisioningPresentationTest::run()));
    reportResult(totals, "Display sequence", assertionResult(DisplaySequenceTest::run()));
    reportResult(totals, "Configuration validation and transactions", ConfigurationTest::run(registry));
    reportResult(totals, "REST Basic header validation", assertionResult(RestBasicAuthTest::run()));
    reportResult(totals, "REST read-only response model", assertionResult(RestReadModelTest::run(registry)));
    reportResult(totals, "Configuration owner handoff", assertionResult(ConfigurationOwnershipTest::mailbox()));
    reportResult(totals, "REST runtime validation and handoff", assertionResult(RuntimeCommandTest::run()));
    reportResult(totals, "Web asset routes and bounded streaming", assertionResult(WebAssetsTest::run()));
    reportResult(totals, "Configuration owner transactions", assertionResult(ConfigurationOwnershipTest::transactions(registry)));
    reportResult(totals, "Configuration merge patch", assertionResult(ConfigurationOwnershipTest::mergePatch(registry)));
    reportResult(totals, "Nested Wokwi merge patches", assertionResult(ConfigurationOwnershipTest::nestedWokwiPatches(registry)));
    reportResult(totals, "Web editor merge patches", assertionResult(ConfigurationOwnershipTest::editorPatches(registry)));
    reportResult(totals, "Live display snapshot", assertionResult(ConfigurationOwnershipTest::displayHandoff(registry)));
    reportResult(totals, "Temperature foreground transactions", assertionResult(ConfigurationOwnershipTest::temperatureForeground(registry)));
    reportResult(totals, "Live DateTime snapshot", assertionResult(ConfigurationOwnershipTest::dateTimeHandoff(registry)));
    reportResult(totals, "Live Weather snapshot", assertionResult(ConfigurationOwnershipTest::weatherHandoff(registry)));
    reportResult(totals, "Configuration serializer", ConfigurationSerializerTest::run(registry));

    reportResult(totals, "Weather and location", runWeatherTests());
    reportResult(totals, "Indoor temperature", assertionResult(IndoorTemperatureTest::monitor() &&
                 IndoorTemperatureTest::events()));
    reportResult(totals, "Indoor temperature delivery and rendering",
                 assertionResult(IndoorTemperatureTest::deliveryAndRendering()));
    reportResult(totals, "Indoor temperature scroll continuity",
                 assertionResult(IndoorTemperatureTest::scrollContinuity()));
    reportResult(totals, "Temperature settings menu and live readings", assertionResult(TemperatureSettingsTest::menu()));
    reportResult(totals, "Live temperature unit changes", assertionResult(TemperatureSettingsTest::views()));
    reportResult(totals, "Temperature foreground gradients", assertionResult(TemperatureForegroundTest::run()));
    reportResult(totals, "Ambient light", assertionResult(AmbientLightTest::monitor() && AmbientLightTest::events()));
    reportResult(totals, "Presence sensor", assertionResult(PresenceSensorTest::parser() &&
                 PresenceSensorTest::monitor() && PresenceSensorTest::events()));
    reportResult(totals, "Shared measurement freshness", assertionResult(MeasurementFreshnessTest::run()));
    reportResult(totals, "Presence coalesced transitions", assertionResult(
        PresenceSensorTest::coalescedTransitions(PresenceInactiveMode::Dimmed) &&
        PresenceSensorTest::coalescedTransitions(PresenceInactiveMode::Off) &&
        PresenceSensorTest::observationEpochs()));
    reportResult(totals, "Display presence", assertionResult(PresenceControllerTest::policy() &&
                 PresenceControllerTest::presentation() && PresenceControllerTest::defaults() &&
                 PresenceControllerTest::gestures() && PresenceControllerTest::interactionTiming()));
    reportResult(totals, "Automatic brightness", assertionResult(AutomaticBrightnessTest::run()));
    reportResult(totals, "Button timing", assertionResult(ButtonTest::run()));
    reportResult(totals, "Brightness feedback", assertionResult(BrightnessFeedbackTest::run()));
    reportResult(totals, "Settings menu", assertionResult(SettingsMenuTest::run()));
    reportResult(totals, "Value editors", assertionResult(ValueEditorTest::run()));

    ConfigurationStorage storage(ConfigurationStorage::DiagnosticPaths::Test);
    const bool storageAvailable = storage.begin();
    reportResult(
        totals,
        "Configuration storage",
        storageAvailable ? ConfigurationStorageTest::run(storage, registry) : Result::Incomplete
    );
    reportResult(totals, "Credential storage", CredentialStorageTest::run());
    reportResult(
        totals,
        "Configuration manager",
        storageAvailable ? ConfigurationManagerTest::run(registry) : Result::Skipped
    );

    Serial.printf(
        "[DIAGNOSTICS] Level %d complete: %u passed, %u failed, %u skipped, %u incomplete\r\n",
        DIAGNOSTICS_LEVEL,
        totals[static_cast<unsigned>(Result::Passed)],
        totals[static_cast<unsigned>(Result::Failed)],
        totals[static_cast<unsigned>(Result::Skipped)],
        totals[static_cast<unsigned>(Result::Incomplete)]
    );
    Serial.println("[DIAGNOSTICS] Waiting for reset");
}

#endif
