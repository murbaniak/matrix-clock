#include "../diagnostics/StartupHeapTrace.h"
#include "WiFiService.h"
#include "RestDevelopmentServer.h"
#include "../config/ConfigurationManager.h"
#include "../core/FlashWriteCoordinator.h"

#include <cstring>
#include <esp_system.h>
#include <esp_timer.h>
#include <esp_wifi.h>

namespace
{
    bool provisioningInProgress(WiFiService::Provisioning state)
    {
        using Phase = WiFiService::Provisioning;
        return state != Phase::Inactive && state != Phase::Succeeded;
    }

    void logRegulatoryDomain(const char* stage)
    {
        wifi_country_t country{};
        const auto countryResult = esp_wifi_get_country(&country);
        uint8_t primary = 0;
        wifi_second_chan_t secondary = WIFI_SECOND_CHAN_NONE;
        const auto channelResult = esp_wifi_get_channel(&primary, &secondary);

        Serial.printf("[WIFI DEBUG] Regulatory %s idf=%s country_rc=%d channel_rc=%d\r\n",
                      stage, esp_get_idf_version(), int(countryResult), int(channelResult));
        if (countryResult == ESP_OK)
        {
            const char* policy = "UNKNOWN";
            if (country.policy == WIFI_COUNTRY_POLICY_AUTO)
                policy = "AUTO";
            else if (country.policy == WIFI_COUNTRY_POLICY_MANUAL)
                policy = "MANUAL";
            Serial.printf("[WIFI DEBUG] Regulatory country=%.3s first_channel=%u channel_count=%u policy=%s\r\n",
                          country.cc, unsigned(country.schan), unsigned(country.nchan), policy);
        }
        if (channelResult == ESP_OK)
        {
            const char* position = "UNKNOWN";
            if (secondary == WIFI_SECOND_CHAN_NONE)
                position = "NONE";
            else if (secondary == WIFI_SECOND_CHAN_ABOVE)
                position = "ABOVE";
            else if (secondary == WIFI_SECOND_CHAN_BELOW)
                position = "BELOW";
            Serial.printf("[WIFI DEBUG] Regulatory primary_channel=%u secondary=%s\r\n",
                          unsigned(primary), position);
        }
    }

    void logStationEvent(WiFiEvent_t event, WiFiEventInfo_t info)
    {
        // Runs on the Arduino event task and only reads the event payload.
        switch (event)
        {
            case ARDUINO_EVENT_WIFI_SCAN_DONE:
                Serial.printf("[WIFI DEBUG] t_us=%lld Driver scan done status=%u count=%u\r\n",
                              static_cast<long long>(esp_timer_get_time()),
                              unsigned(info.wifi_scan_done.status), unsigned(info.wifi_scan_done.number));
                break;
            case ARDUINO_EVENT_WIFI_STA_START:
                Serial.println("[WIFI DEBUG] STA_START");
                break;
            case ARDUINO_EVENT_WIFI_STA_CONNECTED:
                Serial.printf("[WIFI DEBUG] STA_CONNECTED channel=%u auth=%u\r\n",
                              unsigned(info.wifi_sta_connected.channel),
                              unsigned(info.wifi_sta_connected.authmode));
                break;
            case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
                Serial.printf("[WIFI DEBUG] STA_DISCONNECTED reason=%u\r\n",
                              unsigned(info.wifi_sta_disconnected.reason));
                break;
            case ARDUINO_EVENT_WIFI_STA_GOT_IP:
                Serial.println("[WIFI DEBUG] STA_GOT_IP");
                break;
            case ARDUINO_EVENT_WIFI_STA_LOST_IP:
                Serial.println("[WIFI DEBUG] STA_LOST_IP");
                break;
            case ARDUINO_EVENT_WIFI_AP_STACONNECTED:
                Serial.printf("[WIFI DEBUG] t_us=%lld SoftAP client connected\r\n",
                              static_cast<long long>(esp_timer_get_time()));
                break;
            case ARDUINO_EVENT_WIFI_AP_STADISCONNECTED:
                Serial.printf("[WIFI DEBUG] t_us=%lld SoftAP client disconnected\r\n",
                              static_cast<long long>(esp_timer_get_time()));
                break;
            default:
                break;
        }
    }
}

bool WiFiService::begin(
    const WiFiConfig& config,
    const WiFiCredentials& credentials,
    bool simulateGuest)
{
    if (_taskHandle != nullptr)
    {
        Serial.println(
            "[WIFI] Service already started"
        );

        return false;
    }

    if (config.connectionTimeoutMs == 0 ||
        config.reconnectDelayMs == 0 ||
        config.pollIntervalMs == 0)
    {
        Serial.println(
            "[WIFI] Invalid configuration"
        );

        return false;
    }

    _config = config;
    _credentials = credentials;
#ifdef WOKWI_SIMULATION
    _simulateGuest = simulateGuest;
#else
    (void)simulateGuest;
#endif
    if (_credentials.ssid[0] == '\0')
        _provisioning = Provisioning::Requested;

    const BaseType_t result =
        xTaskCreatePinnedToCore(
            taskEntry,
            "WiFiService",
            TaskStackBytes,
            this,
            TaskPriority,
            &_taskHandle,
            TaskCore
        );

    if (result != pdPASS)
    {
        _taskHandle = nullptr;

        Serial.println(
            "[WIFI] Task creation failed"
        );

        return false;
    }

    return true;
}

void WiFiService::taskEntry(void* parameter)
{
    auto* service =
        static_cast<WiFiService*>(parameter);

    service->run();
}

uint64_t WiFiService::monotonicMs()
{
    return static_cast<uint64_t>(
        esp_timer_get_time()
    ) / 1000ULL;
}

void WiFiService::recordAssociationEvent(WiFiEvent_t event, const WiFiEventInfo_t& info)
{
    if (event != ARDUINO_EVENT_WIFI_STA_CONNECTED &&
        event != ARDUINO_EVENT_WIFI_STA_DISCONNECTED &&
        event != ARDUINO_EVENT_WIFI_STA_STOP)
        return;

    const bool connected = event == ARDUINO_EVENT_WIFI_STA_CONNECTED;
    portENTER_CRITICAL(&_associationLock);
    if (connected != _associationActive)
    {
        _associationActive = connected;
        if (connected)
        {
            _associationStartMs = monotonicMs();
            ++_successfulAssociations;
        }
        else
        {
            ++_associationDisconnections;
            if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED)
                _lastAssociationDisconnectionReason = info.wifi_sta_disconnected.reason;
            else
                _lastAssociationDisconnectionReason.reset();
        }
    }
    portEXIT_CRITICAL(&_associationLock);
}

WiFiService::AssociationStatistics WiFiService::associationStatistics() const
{
    AssociationStatistics snapshot;
    portENTER_CRITICAL(&_associationLock);
    snapshot.active = _associationActive;
    snapshot.successfulAssociations = _successfulAssociations;
    snapshot.disconnections = _associationDisconnections;
    snapshot.lastDisconnectionReason = _lastAssociationDisconnectionReason;
    if (snapshot.active)
        snapshot.durationMs = monotonicMs() - _associationStartMs;
    portEXIT_CRITICAL(&_associationLock);

    if (snapshot.successfulAssociations)
        snapshot.reconnects = snapshot.successfulAssociations - 1;

    if (snapshot.active)
    {
        wifi_ap_record_t ap{};
        if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK && ap.primary != 0)
        {
            // Discard a channel read that overlaps an observed association change.
            portENTER_CRITICAL(&_associationLock);
            const bool sameAssociation = _associationActive &&
                _successfulAssociations == snapshot.successfulAssociations;
            portEXIT_CRITICAL(&_associationLock);
            if (sameAssociation)
                snapshot.channel = ap.primary;
        }
    }
    return snapshot;
}

void WiFiService::changeState(State state)
{
    _state = state;
    _stateStartMs = monotonicMs();
}

void WiFiService::startConnection()
{
    Serial.println("[WIFI] Connecting");
    STARTUP_HEAP_ONCE("wifi.station.begin.before");
    WiFi.begin(_credentials.ssid, _credentials.password);
    STARTUP_HEAP_ONCE("wifi.station.begin.after");
    changeState(State::Connecting);
}

bool WiFiService::requestProvisioning()
{
    const std::lock_guard<std::mutex> lock(_provisioningMutex);
    if (provisioningInProgress(provisioning()) || _portalOpen.load() || stationBusy())
        return false;
    _stationMode = false;
    _provisioning = Provisioning::Requested;
    return true;
}

bool WiFiService::submitCandidate(const WiFiCredentials& candidate)
{
    const auto ssidLength = strnlen(candidate.ssid, sizeof(candidate.ssid));
    const auto passwordLength = strnlen(candidate.password, sizeof(candidate.password));
    if (!ssidLength || ssidLength == sizeof(candidate.ssid) || passwordLength == sizeof(candidate.password))
        return false;

    const std::lock_guard<std::mutex> lock(_provisioningMutex);
    const auto phase = provisioning();
    if (_cancelRequested || _candidatePending || (phase != Provisioning::Active && phase != Provisioning::Failed))
        return false;

    std::strcpy(_candidate.ssid, candidate.ssid);
    std::strcpy(_candidate.password, candidate.password);
    _candidatePending = true;
    _lastProvisioningActivityMs = monotonicMs();
    Serial.printf("[WIFI DEBUG] t_us=%lld Candidate queued ssid_bytes=%u password_bytes=%u\r\n",
                  static_cast<long long>(esp_timer_get_time()), unsigned(ssidLength), unsigned(passwordLength));
    return true;
}

bool WiFiService::candidateQueued() const
{
    const std::lock_guard<std::mutex> lock(_provisioningMutex);
    return _candidatePending;
}

bool WiFiService::cancelProvisioning()
{
    const std::lock_guard<std::mutex> lock(_provisioningMutex);
    if (_stationMode.load() || !provisioningInProgress(provisioning()))
        return false;
    _cancelRequested = true;
    return true;
}

bool WiFiService::reserveStation(const WiFiCredentials& candidate, uint32_t id)
{
    const std::lock_guard<std::mutex> lock(_provisioningMutex);
    if (!id || stationBusy() || !localAddress() || _portalOpen.load() ||
        provisioningInProgress(provisioning()))
        return false;
    _candidate = candidate;
    _stationId = id;
    _stationResult = StationResult::Pending;
    _stationBusy = true;
    _stationMode = true;
    _stationReserved = true;
    return true;
}

void WiFiService::acknowledgeStation(bool sent)
{
    const std::lock_guard<std::mutex> lock(_provisioningMutex);
    if (!_stationReserved)
        return;
    _stationReserved = false;
    if (!sent)
    {
        discardCandidate();
        _stationResult = StationResult::None;
        _stationBusy = false;
        _stationMode = false;
        _stationFeedback = false;
        return;
    }
    _stationStartMs = monotonicMs() + 500;
    _stationFeedbackUntil = 0;
    _stationFeedback = true;
    _provisioning = Provisioning::Requested;
}

bool WiFiService::requestStationScan()
{
    const std::lock_guard<std::mutex> lock(_provisioningMutex);
    if (stationBusy() || !localAddress() || _portalOpen.load() || provisioningInProgress(provisioning()))
        return false;
    _portal.requestScan();
    _stationScan = true;
    return true;
}

void WiFiService::stationStatus(JsonObject root) const
{
    const std::lock_guard<std::mutex> lock(_provisioningMutex);
    const char* states[] = {"idle", "pending", "connected", "failed", "save_failed"};
    root["id"] = _stationId;
    root["state"] = states[static_cast<unsigned>(_stationResult)];
    _portal.appendScan(root);
}

bool WiFiService::touchProvisioning()
{
    const std::lock_guard<std::mutex> lock(_provisioningMutex);
    const auto phase = provisioning();
    if (_cancelRequested || _candidatePending || (phase != Provisioning::Active && phase != Provisioning::Failed))
        return false;
    _lastProvisioningActivityMs = monotonicMs();
    return true;
}

void WiFiService::discardCandidate()
{
    _candidate = {};
    _candidatePending = false;
}

void WiFiService::commitVerifiedCandidate(
    ConfigurationManager& manager, FlashWriteCoordinator& flashWriteCoordinator)
{
    if (provisioning() != Provisioning::Verified)
        return;

    // The display task may need the provisioning mutex before it can acknowledge.
    auto protection = flashWriteCoordinator.acquire();
    const std::lock_guard<std::mutex> lock(_provisioningMutex);
    if (provisioning() != Provisioning::Verified || _cancelRequested ||
        monotonicMs() - _lastProvisioningActivityMs >= ProvisioningTimeoutMs)
        return;

    // The application owner serializes NVS changes with the factory-reset journal.
    const auto result = protection
        ? manager.replaceWiFiCredentials(_candidate, manager.getRevision(), &protection)
        : ConfigurationUpdateResult::PersistenceFailed;
    if (result == ConfigurationUpdateResult::Success)
    {
        _credentials = _candidate;
        discardCandidate();
        ++_provisioningSuccessId;
        _provisioning = Provisioning::Succeeded;
        Serial.println("[WIFI] Provisioning succeeded");
    }
    else
    {
        // Leave radio teardown to the Wi-Fi task.
        discardCandidate();
        _disconnectCandidate = true;
        _verifiedAddress = 0;
        _candidateFailure = CandidateFailure::Persistence;
        _provisioning = Provisioning::Failed;
        Serial.println("[WIFI] Candidate credential save failed");
    }
}

bool WiFiService::updateProvisioning(uint64_t nowMs, wl_status_t status, bool scanReady)
{
    const std::lock_guard<std::mutex> lock(_provisioningMutex);
    const auto phase = provisioning();
    if (!provisioningInProgress(phase))
        return false;
    if (_stationMode.load() && phase == Provisioning::Requested && nowMs < _stationStartMs)
        return true;

    _localAddress.store(0, std::memory_order_relaxed);
    if (_disconnectCandidate)
    {
        WiFi.disconnect(false, true);
        _disconnectCandidate = false;
        return true;
    }
    if (_stationMode.load() && phase == Provisioning::Failed)
    {
        _stationResult = candidateFailure() == CandidateFailure::Persistence
            ? StationResult::SaveFailed : StationResult::Failed;
        _stationBusy = false;
        _stationFeedbackUntil = nowMs + CompletionGraceMs;
        _provisioning = Provisioning::Inactive;
        changeState(State::Disconnected);
        return true;
    }
    if (_cancelRequested || (phase != Provisioning::Requested &&
        nowMs >= _lastProvisioningActivityMs && nowMs - _lastProvisioningActivityMs >= ProvisioningTimeoutMs))
    {
        if (phase == Provisioning::Verifying)
            Serial.printf("[WIFI DEBUG] t_us=%lld Verification %s elapsed_ms=%llu\r\n",
                          static_cast<long long>(esp_timer_get_time()),
                          _cancelRequested ? "cancelled" : "session expired",
                          static_cast<unsigned long long>(nowMs - _stateStartMs));
        WiFi.disconnect(false, true);
        discardCandidate();
        _cancelRequested = false;
        _verifiedAddress = 0;
        _provisioning = Provisioning::Inactive;
        changeState(State::Disconnected);
        Serial.println("[WIFI] Provisioning ended");
        return true;
    }

    switch (phase)
    {
        case Provisioning::Requested:
            if (_stationScan)
            {
                _portal.clearScan();
                _stationScan = false;
            }
            WiFi.disconnect(false, true);
            _lastProvisioningActivityMs = nowMs;
            _verifiedAddress = 0;
            _candidateFailure = CandidateFailure::None;
            _headlessSession = false;
            _provisioning = Provisioning::Active;
            if (_stationMode.load())
            {
                _candidatePending = true;
                break;
            }
            Serial.println("[WIFI] Provisioning active");
#ifdef WOKWI_SIMULATION
            // Simulate submitting the open guest network to the same verification path.
            if (_simulateGuest && _credentials.ssid[0] == '\0')
            {
                _simulateGuest = false;
                _headlessSession = true;
                std::strcpy(_candidate.ssid, "Wokwi-GUEST");
                _candidatePending = true;
            }
#endif
            break;

        case Provisioning::Failed:
        case Provisioning::Active:
            if (_candidatePending && scanReady && status != WL_CONNECTED)
            {
                const auto modeBefore = WiFi.getMode();
                STARTUP_HEAP_ONCE("wifi.candidate.begin.before");
                logRegulatoryDomain("before candidate begin");
                const auto beginStarted = esp_timer_get_time();
                const auto beginResult = WiFi.begin(_candidate.ssid, _candidate.password);
                STARTUP_HEAP_ONCE("wifi.candidate.begin.after");
                const auto modeAfter = WiFi.getMode();
                _candidatePending = false;
                const auto dequeued = esp_timer_get_time();
                _candidateLastStatus = status;
                changeState(State::Connecting);
                _provisioning = Provisioning::Verifying;
                Serial.printf("[WIFI DEBUG] t_us=%lld Candidate begin scan_ready=%d rc=%d "
                              "mode_before=%d mode_after=%d status_before=%d t_us=%lld dequeued\r\n",
                              static_cast<long long>(beginStarted), scanReady, int(beginResult),
                              int(modeBefore), int(modeAfter), int(status), static_cast<long long>(dequeued));
                Serial.printf("[WIFI DEBUG] Verification start_ms=%llu deadline_ms=%llu\r\n",
                              static_cast<unsigned long long>(_stateStartMs),
                              static_cast<unsigned long long>(_stateStartMs + _config.connectionTimeoutMs));
            }
            break;

        case Provisioning::Verifying:
            if (status != _candidateLastStatus)
            {
                Serial.printf("[WIFI DEBUG] Candidate status %d -> %d\r\n",
                              int(_candidateLastStatus), int(status));
                _candidateLastStatus = status;
            }
            if (status == WL_CONNECTED && WiFi.localIP() != IPAddress() && WiFi.SSID() == _candidate.ssid)
            {
                const auto ip = WiFi.localIP();
                uint32_t address = 0;
                for (size_t i = 0; i < 4; ++i)
                    address = (address << 8) | ip[i];
                STARTUP_HEAP_ONCE("wifi.candidate.ip.ready");
                _verifiedAddress = address;
                const auto elapsed = nowMs - _stateStartMs;
                changeState(State::Connected);
                _provisioning = Provisioning::Verified;
                Serial.printf("[WIFI DEBUG] t_us=%lld Verification succeeded elapsed_ms=%llu\r\n",
                              static_cast<long long>(esp_timer_get_time()),
                              static_cast<unsigned long long>(elapsed));
                logRegulatoryDomain("candidate verified");
            }
            else if (nowMs - _stateStartMs >= _config.connectionTimeoutMs)
            {
                const auto finalStatus = WiFi.status();
                const bool hasIp = WiFi.localIP() != IPAddress();
                Serial.printf("[WIFI DEBUG] t_us=%lld Verification timed out elapsed_ms=%llu status=%d ip_available=%d\r\n",
                              static_cast<long long>(esp_timer_get_time()),
                              static_cast<unsigned long long>(nowMs - _stateStartMs),
                              int(finalStatus), hasIp);
                logRegulatoryDomain("candidate timeout");
                WiFi.disconnect(false, true);
                discardCandidate();
                _candidateFailure = CandidateFailure::Connection;
                _provisioning = Provisioning::Failed;
                Serial.println("[WIFI] Candidate verification timed out");
            }
            break;

        default:
            break;
    }
    return true;
}

void WiFiService::update(uint64_t nowMs)
{
    const wl_status_t status = WiFi.status();
    const auto phase = provisioning();
    const bool accepting = phase == Provisioning::Active || phase == Provisioning::Failed;
    bool scanReady = true;
    if (accepting && !_stationMode.load() && !_headlessSession && !_portal.running())
    {
        _portalOpen = true;
        logRegulatoryDomain("before provisioning SoftAP startup");
        if (!_portal.start(*this))
        {
            Serial.println("[WIFI] Provisioning interface unavailable");
            _portalOpen = _portal.running();
            cancelProvisioning();
        }
        else if (!_config.enabled)
            logRegulatoryDomain("after portal initialized driver");
    }
    if (_portal.running() && provisioningInProgress(phase))
        scanReady = _portal.poll(accepting, candidateQueued());
    if (!provisioningInProgress(phase) && !_portal.running() && localAddress())
        _portal.poll(true, false);
    if (updateProvisioning(nowMs, status, scanReady))
        return;
    if (_stationMode.load())
    {
        const std::lock_guard<std::mutex> lock(_provisioningMutex);
        if (provisioning() == Provisioning::Succeeded && stationBusy() && !_stationReserved)
        {
            _stationResult = StationResult::Connected;
            _stationBusy = false;
            _stationFeedbackUntil = nowMs + CompletionGraceMs;
        }
        if (_stationFeedbackUntil && nowMs >= _stationFeedbackUntil)
        {
            _stationFeedback = false;
            _stationFeedbackUntil = 0;
        }
    }
    if (_portal.running())
    {
        if (provisioning() == Provisioning::Succeeded)
        {
            if (!_completionStartMs)
                _completionStartMs = nowMs;
            if (nowMs - _completionStartMs < CompletionGraceMs)
            {
                _portal.poll(false, false);
                return;
            }
        }
        _portal.stop();
        _portalOpen = _portal.running();
        if (_portalOpen.load())
            return;
        _completionStartMs = 0;
    }
    if (!_config.enabled)
    {
        if (status == WL_CONNECTED)
            WiFi.disconnect(false, true);
        return;
    }
    uint32_t address = 0;
    if (status == WL_CONNECTED)
    {
        const auto ip = WiFi.localIP();
        for (size_t i = 0; i < 4; ++i)
            address = (address << 8) | ip[i];
    }
    if (address)
        STARTUP_HEAP_ONCE("wifi.station.ip.ready");
    _localAddress.store(address, std::memory_order_relaxed);

    switch (_state)
    {
        case State::Disconnected:
        {
            if (_credentials.ssid[0] != '\0')
                startConnection();
            break;
        }

        case State::Connecting:
        {
            if (status == WL_CONNECTED)
            {
                changeState(State::Connected);

                Serial.println("[WIFI] Connected");
                logRegulatoryDomain("STA connected");

                Serial.printf(
                    "[WIFI] IP address: %s\r\n",
                    WiFi.localIP().toString().c_str()
                );

                Serial.printf(
                    "[WIFI] Gateway: %s\r\n",
                    WiFi.gatewayIP().toString().c_str()
                );

                Serial.printf(
                    "[WIFI] DNS server: %s\r\n",
                    WiFi.dnsIP().toString().c_str()
                );

                Serial.printf(
                    "[WIFI] Signal strength: %d dBm\r\n",
                    WiFi.RSSI()
                );
            }
            else if (
                nowMs - _stateStartMs >=
                _config.connectionTimeoutMs)
            {
                Serial.println(
                    "[WIFI] Connection timeout"
                );

                WiFi.disconnect();

                changeState(State::WaitingToRetry);
            }

            break;
        }

         
        case State::Connected:
        {
            if (status != WL_CONNECTED)
            {
                Serial.println(
                    "[WIFI] Connection lost"
                );

                _verifiedAddress = 0;
                WiFi.disconnect();
                const std::lock_guard<std::mutex> lock(_provisioningMutex);
                if (_stationScan)
                {
                    _portal.clearScan();
                    _stationScan = false;
                }

                changeState(State::WaitingToRetry);
            }

            break;
        }
        

        case State::WaitingToRetry:
        {
            if (
                nowMs - _stateStartMs >=
                _config.reconnectDelayMs)
            {
                startConnection();
            }

            break;
        }
    }
}

void WiFiService::run()
{
    Serial.printf(
        "[WIFI] Service started on core %d\r\n",
        xPortGetCoreID()
    );

    // Do not persist credentials in the ESP32
    // Wi-Fi driver's configuration storage.

    STARTUP_HEAP_POINT("wifi.driver.before");
    WiFi.persistent(false);
    WiFi.onEvent([this](WiFiEvent_t event, WiFiEventInfo_t info) {
        recordAssociationEvent(event, info);
        logStationEvent(event, info);
    });

    if (_config.enabled)
        WiFi.mode(WIFI_STA);

    // Reconnection is managed by this service.

    WiFi.setAutoReconnect(false);
    STARTUP_HEAP_POINT("wifi.driver.after");
    logRegulatoryDomain("driver startup");

    changeState(State::Disconnected);

    TickType_t pollTicks =
        pdMS_TO_TICKS(_config.pollIntervalMs);

    if (pollTicks == 0)
    {
        pollTicks = 1;
    }

    TickType_t lastWakeTime =
        xTaskGetTickCount();

    uint8_t lastPrimaryChannel = 0;
    wifi_second_chan_t lastSecondaryChannel = WIFI_SECOND_CHAN_NONE;
    for (;;)
    {
        const auto now = monotonicMs();
        update(now);
        if (provisioningInProgress(provisioning()) || _portalOpen.load())
        {
            uint8_t primary = 0;
            wifi_second_chan_t secondary = WIFI_SECOND_CHAN_NONE;
            if (esp_wifi_get_channel(&primary, &secondary) == ESP_OK &&
                (primary != lastPrimaryChannel || secondary != lastSecondaryChannel))
            {
                lastPrimaryChannel = primary;
                lastSecondaryChannel = secondary;
                Serial.printf("[WIFI DEBUG] t_us=%lld Radio channel primary=%u secondary=%d\r\n",
                              static_cast<long long>(esp_timer_get_time()), unsigned(primary), int(secondary));
            }
        }
        else
            lastPrimaryChannel = 0;
#if MATRIX_CLOCK_HTTP
        restDevelopmentServer.updateNetwork(localAddress(), now);
#endif

        vTaskDelayUntil(
            &lastWakeTime,
            pollTicks
        );
    }
}
