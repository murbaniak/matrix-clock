#include <cassert>
#include <cstring>
#include <functional>
#include <initializer_list>

#include "src/services/WiFiService.cpp"
#include "src/services/ProvisioningInput.h"
#include "src/views/ProvisioningView.h"
#include "src/diagnostics/SettingsMenuTest.h"

namespace
{
    using Phase = WiFiService::Provisioning;
    std::function<void()> afterPoll;
    void (*taskEntry)(void*) = nullptr;
    void* taskContext = nullptr;
    uint64_t now = 1000;
    unsigned commits = 0;
    bool rejectCommit = false;
    unsigned portalsStarted = 0, portalsStopped = 0;
    WiFiCredentials saved{};
    struct Finished {};

    WiFiCredentials credentials(const char* ssid)
    {
        WiFiCredentials result{};
        std::strcpy(result.ssid, ssid);
        std::strcpy(result.password, "fixture-password");
        return result;
    }

    void poll(std::initializer_list<std::function<void()>> steps)
    {
        auto step = steps.begin();
        afterPoll = [&] {
            if (step == steps.end())
                throw Finished{};
            const auto& action = *step++;
            action();
        };
        try
        {
            taskEntry(taskContext);
            assert(false);
        }
        catch (const Finished&) {}
        afterPoll = {};
    }
}

bool ProvisioningPortal::start(WiFiService&)
{
    ++portalsStarted;
    _http = this;
    return true;
}
void ProvisioningPortal::stop() { ++portalsStopped; _http = nullptr; }
bool ProvisioningPortal::poll(bool, bool) { return true; }
void ProvisioningPortal::requestScan() {}
void ProvisioningPortal::clearScan() {}
void ProvisioningPortal::appendScan(JsonObject) const {}
bool ProvisioningPortal::copyAccess(ProvisioningAccess& access) const
{
    access = {};
    if (!_http)
        return false;
    std::strcpy(access.ssid, "MatrixClock-A123");
    std::strcpy(access.password, "FIXTURE23456");
    access.address = ProvisioningInput::Address;
    return true;
}

void captureSerial(const char*) {}
int64_t esp_timer_get_time() { return now * 1000; }
void vTaskDelayUntil(TickType_t*, TickType_t delay) { now += delay; afterPoll(); }

int xTaskCreatePinnedToCore(void (*entry)(void*), const char*, unsigned, void* context,
                           unsigned, void** handle, int)
{
    taskEntry = entry;
    *handle = taskContext = context;
    return pdPASS;
}

uint32_t ConfigurationManager::getRevision() const { return commits + 1; }
ConfigurationUpdateResult ConfigurationManager::replaceWiFiCredentials(
    const WiFiCredentials& candidate, uint32_t expected)
{
    assert(expected == getRevision());
    if (rejectCommit)
        return ConfigurationUpdateResult::PersistenceFailed;
    saved = candidate;
    ++commits;
    return ConfigurationUpdateResult::Success;
}

int main()
{
    assert(SettingsMenuTest::provisioningAction());
    const ButtonStateData pressed{ButtonId::Set, ButtonAction::Pressed};
    const ButtonStateData shortSet{ButtonId::Set, ButtonAction::ShortPress};
    InputGestures gestures;
    assert(gestures.accepts(pressed, 1, false));
    assert(gestures.accepts(shortSet, 1, false));
    assert(!gestures.accepts(shortSet, 2, false));
    assert(gestures.accepts(pressed, 2, false) && gestures.accepts(shortSet, 2, false));
    assert(inputAction(shortSet, true, false, true) == InputAction::CancelProvisioning);
    assert(inputAction(pressed, true, false, true) == InputAction::None);
    assert(inputAction({ButtonId::Aux, ButtonAction::LongPress}, true, false, true) == InputAction::None);
    assert(inputAction(shortSet, false) == InputAction::OpenSettings);

    using namespace ProvisioningInput;
    static_assert(acceptsPeer(Address, Address + 1, true));
    static_assert(!acceptsPeer(Address, Address + 1, false));
    static_assert(!acceptsPeer(0xc0a80101, Address + 1, true));
    static_assert(!acceptsPeer(Address, 0xc0a80102, true));
    static_assert(!acceptsPeer(Address, 0xc0a804ff, true));
    WiFiCredentials parsed{};
    const std::string longSsid(33, 's'), longPassword(65, 'p');
    assert(copy("network", 7, "", 0, parsed) && parsed.password[0] == 0);
    assert(!copy("", 0, "", 0, parsed));
    assert(!copy(longSsid.data(), longSsid.size(), "", 0, parsed));
    assert(!copy("network", 7, longPassword.data(), longPassword.size(), parsed));
    assert(!copy("a\0b", 3, "", 0, parsed));

    ConfigurationManager manager;
    WiFiConfig config;
    config.enabled = true;
    const auto original = credentials("existing");
    const auto candidate = credentials("candidate");
    const auto expect = [](WiFiService& service, Phase phase, unsigned count) {
        assert(service.provisioning() == phase && commits == count);
    };

    WiFiService empty;
    ProvisioningView emptyView(empty);
    assert(empty.begin(config, {}));
    expect(empty, Phase::Requested, 0);
    assert(emptyView.visible());
    poll({
        [&] { expect(empty, Phase::Active, 0); now += 600000; },
        [&] { expect(empty, Phase::Inactive, 0); assert(!emptyView.visible()); },
        [&] { expect(empty, Phase::Inactive, 0); assert(WiFi.starts == 0); assert(empty.requestProvisioning()); },
        [&] { expect(empty, Phase::Active, 0); emptyView.cancel(); },
        [&] { expect(empty, Phase::Inactive, 0); assert(!emptyView.visible()); },
    });
    assert(portalsStarted == 2 && portalsStopped == 2);

    WiFiService existing;
    ProvisioningView view(existing);
    FrameBuffer frame;
    Graphics graphics(frame);
    Font5x7 font, setupFont(true);
    graphics.setFont(font);
    assert(font.getGlyph('a').rows == font.getGlyph('A').rows);
    assert(setupFont.getGlyph('a').rows != setupFont.getGlyph('A').rows);
    assert(existing.begin(config, original));
    poll({
        [&] { expect(existing, Phase::Inactive, 0); assert(WiFi.network == "existing"); WiFi.connect(); },
        [&] { assert(existing.localAddress()); WiFi.disconnect(); },
        [&] { expect(existing, Phase::Inactive, 0); now += config.reconnectDelayMs; },
        [&] { expect(existing, Phase::Inactive, 0); assert(WiFi.starts == 2); assert(existing.requestProvisioning()); },
        [&] { expect(existing, Phase::Active, 0); assert(existing.submitCandidate(candidate));
              assert(!existing.submitCandidate(candidate)); },
        [&] { expect(existing, Phase::Verifying, 0); assert(view.visible());
              view.onEnter(now); view.renderFrame(graphics, now);
              assert(graphics.getFont() == &font); now += config.connectionTimeoutMs; },
        [&] { expect(existing, Phase::Failed, 0); assert(existing.submitCandidate(candidate)); },
        [&] { expect(existing, Phase::Verifying, 0); WiFi.connect(); },
        [&] { expect(existing, Phase::Verified, 0); assert(!existing.localAddress());
              assert(existing.cancelProvisioning()); existing.commitVerifiedCandidate(manager); },
        [&] { expect(existing, Phase::Inactive, 0); assert(!view.visible()); },
        [&] { assert(WiFi.network == "existing"); assert(existing.requestProvisioning()); },
        [&] { expect(existing, Phase::Active, 0); now += 600000; },
        [&] { expect(existing, Phase::Inactive, 0); },
        [&] { assert(WiFi.network == "existing"); assert(existing.requestProvisioning()); },
        [&] { assert(existing.submitCandidate(candidate)); },
        [&] { expect(existing, Phase::Verifying, 0); WiFi.connect(); },
        [&] { expect(existing, Phase::Verified, 0); existing.commitVerifiedCandidate(manager); },
        [&] { expect(existing, Phase::Succeeded, 1); assert(!existing.localAddress());
              assert(view.visible());
              assert(!existing.requestProvisioning()); now += 8000; },
        [&] { expect(existing, Phase::Succeeded, 1); assert(existing.localAddress());
              assert(!view.visible());
              assert(std::strcmp(saved.ssid, candidate.ssid) == 0 &&
                     std::strcmp(saved.password, candidate.password) == 0); },
    });
    assert(portalsStarted == portalsStopped);
    const auto portalCount = portalsStarted;
    WiFi.disconnect();
    WiFiService station;
    assert(station.begin(config, original));
    poll({
        [&] { WiFi.connect(); },
        [&] { assert(station.localAddress() && station.reserveStation(candidate, 1));
              assert(!station.requestProvisioning() && !station.reserveStation(candidate, 2)); },
        [&] { assert(WiFi.status() == WL_CONNECTED); station.acknowledgeStation(false); },
        [&] { assert(WiFi.status() == WL_CONNECTED && station.reserveStation(candidate, 2));
              station.acknowledgeStation(true); now += 500; },
        [&] { assert(WiFi.status() != WL_CONNECTED && station.stationMode()); },
        [&] { assert(station.provisioning() == Phase::Verifying); WiFi.connect(); rejectCommit = true; },
        [&] { assert(station.provisioning() == Phase::Verified); station.commitVerifiedCandidate(manager); },
        [&] { assert(station.stationBusy()); rejectCommit = false; },
        [&] { assert(!station.stationBusy() && commits == 1); },
        [&] { assert(WiFi.network == "existing"); WiFi.connect(); },
        [&] { assert(station.localAddress()); JsonDocument status;
              station.stationStatus(status.to<JsonObject>());
              assert(status["id"] == 2 && status["state"] == "save_failed"); },
    });
    assert(portalsStarted == portalCount);
    std::puts("PASS interface policy, bounded inputs, concurrent submission, grace and terminal cleanup");
}
