#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <ArduinoJson.h>

class WiFiService;
struct httpd_req;

struct ProvisioningAccess
{
    char ssid[17]{};
    char password[17]{};
    uint32_t address = 0;
};

class ProvisioningPortal
{
public:
    bool start(WiFiService& service);
    void stop();
    bool running() const { return _http != nullptr; } // Wi-Fi task only.
    bool copyAccess(ProvisioningAccess& access) const;
    bool poll(bool canScan, bool candidatePending);
    void requestScan();
    void clearScan();
    void appendScan(JsonObject status) const;

private:
    struct Network
    {
        char ssid[33]{};
        int32_t rssi = 0;
        bool secured = false;
    };

    static constexpr size_t MaxNetworks = 12;
    enum class Scan : uint8_t { Idle, Requested, Running, Ready, Failed };
    WiFiService* _service = nullptr;
    void* _http = nullptr;
    int _dns = -1;
    mutable std::mutex _lock;
    ProvisioningAccess _access{};
    std::array<Network, MaxNetworks> _networks{};
    size_t _count = 0;
    Scan _scan = Scan::Idle;

    static int handle(httpd_req* request);
    int dispatch(httpd_req* request);
    void pollDns();
};
