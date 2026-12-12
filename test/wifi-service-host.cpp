#include <cassert>
#include <cstring>
#include <functional>
#include <initializer_list>

#include "src/services/WiFiService.cpp"

namespace
{
    using Phase = WiFiService::Provisioning;
    std::function<void()> afterPoll;
    void (*taskEntry)(void*) = nullptr;
    void* taskContext = nullptr;
    uint64_t now = 1000;
    unsigned commits = 0;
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
    saved = candidate;
    ++commits;
    return ConfigurationUpdateResult::Success;
}

int main()
{
    ConfigurationManager manager;
    WiFiConfig config;
    config.enabled = true;
    const auto original = credentials("existing");
    const auto candidate = credentials("candidate");
    const auto expect = [](WiFiService& service, Phase phase, unsigned count) {
        assert(service.provisioning() == phase && commits == count);
    };

    WiFiService empty;
    assert(empty.begin(config, {}));
    expect(empty, Phase::Requested, 0);
    poll({
        [&] { expect(empty, Phase::Active, 0); now += 600000; },
        [&] { expect(empty, Phase::Inactive, 0); },
        [&] { expect(empty, Phase::Inactive, 0); assert(WiFi.starts == 0); assert(empty.requestProvisioning()); },
        [&] { expect(empty, Phase::Active, 0); assert(empty.cancelProvisioning()); },
        [&] { expect(empty, Phase::Inactive, 0); },
    });

    WiFiService existing;
    assert(existing.begin(config, original));
    poll({
        [&] { expect(existing, Phase::Inactive, 0); assert(WiFi.network == "existing"); WiFi.connect(); },
        [&] { assert(existing.localAddress()); WiFi.disconnect(); },
        [&] { expect(existing, Phase::Inactive, 0); now += config.reconnectDelayMs; },
        [&] { expect(existing, Phase::Inactive, 0); assert(WiFi.starts == 2); assert(existing.requestProvisioning()); },
        [&] { expect(existing, Phase::Active, 0); assert(existing.submitCandidate(candidate)); },
        [&] { expect(existing, Phase::Verifying, 0); now += config.connectionTimeoutMs; },
        [&] { expect(existing, Phase::Failed, 0); assert(existing.submitCandidate(candidate)); },
        [&] { expect(existing, Phase::Verifying, 0); WiFi.connect(); },
        [&] { expect(existing, Phase::Verified, 0); assert(!existing.localAddress());
              assert(existing.cancelProvisioning()); existing.commitVerifiedCandidate(manager); },
        [&] { expect(existing, Phase::Inactive, 0); },
        [&] { assert(WiFi.network == "existing"); assert(existing.requestProvisioning()); },
        [&] { expect(existing, Phase::Active, 0); now += 600000; },
        [&] { expect(existing, Phase::Inactive, 0); },
        [&] { assert(WiFi.network == "existing"); assert(existing.requestProvisioning()); },
        [&] { assert(existing.submitCandidate(candidate)); },
        [&] { expect(existing, Phase::Verifying, 0); WiFi.connect(); },
        [&] { expect(existing, Phase::Verified, 0); existing.commitVerifiedCandidate(manager); },
        [&] { expect(existing, Phase::Succeeded, 1); assert(existing.localAddress());
              assert(std::strcmp(saved.ssid, candidate.ssid) == 0 &&
                     std::strcmp(saved.password, candidate.password) == 0); },
    });
    std::puts("PASS provisioning, verification, cancellation, inactivity, commit and reconnection");
}
