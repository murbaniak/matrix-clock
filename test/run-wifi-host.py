"""Compile only the Wi-Fi task fixture using the existing ESP32 host shims."""
from pathlib import Path
from runpy import run_path
import subprocess
from tempfile import TemporaryDirectory


root = Path(__file__).resolve().parents[1]
shared = run_path(str(root / "test/run-date-time-host.py"))
shims = {**shared["SHIMS"], "WiFi.h": """#pragma once
#include <cstdint>
#include <string>
enum wl_status_t { WL_DISCONNECTED, WL_CONNECTED };
constexpr int WIFI_STA = 1;
struct IPAddress {
    unsigned first = 0;
    unsigned operator[](unsigned i) const { return i ? 0 : first; }
    bool operator!=(const IPAddress& other) const { return first != other.first; }
    std::string toString() const { return {}; }
};
inline struct {
    std::string network;
    unsigned starts = 0;
    wl_status_t link = WL_DISCONNECTED;
    wl_status_t status() const { return link; }
    IPAddress localIP() const { return {link == WL_CONNECTED ? 192u : 0u}; }
    IPAddress gatewayIP() const { return {}; }
    IPAddress dnsIP() const { return {}; }
    int RSSI() const { return -60; }
    std::string SSID() const { return network; }
    void connect() { link = WL_CONNECTED; }
    void disconnect(bool = false, bool = false) { link = WL_DISCONNECTED; }
    void begin(const char* ssid, const char*) { ++starts; network = ssid; }
    void persistent(bool enabled) { if (enabled) std::abort(); }
    void mode(int) {}
    void setAutoReconnect(bool enabled) { if (enabled) std::abort(); }
} WiFi;
""", "mbedtls/platform_util.h": """#pragma once
#include <cstring>
inline void mbedtls_platform_zeroize(void* data, std::size_t size) { std::memset(data, 0, size); }
"""}

with TemporaryDirectory(prefix="matrix-clock-wifi-") as directory:
    work = Path(directory)
    for name, source in shims.items():
        shim = work / name
        shim.parent.mkdir(parents=True, exist_ok=True)
        shim.write_text(source, encoding="ascii")
    executable = work / "wifi-service-host.exe"
    subprocess.run([
        "cl", "/nologo", "/std:c++17", "/EHsc", "/DDIAGNOSTICS_LEVEL=1",
        f"/I{root}", f"/I{root / 'include'}", f"/I{work}", f"/I{shared['ARDUINO_JSON']}",
        f"/Fe:{executable}", str(root / "test/wifi-service-host.cpp"),
        *(str(root / "src" / source) for source in (
            "views/ProvisioningView.cpp", "views/SettingsView.cpp", "menu/ValueEditor.cpp",
            "menu/MenuNavigation.cpp", "config/SettingsTransaction.cpp", "graphics/FrameBuffer.cpp",
            "graphics/Graphics.cpp", "graphics/Font5x7.cpp", "graphics/HorizontalScroller.cpp",
        )),
    ], cwd=work, check=True)
    subprocess.run([str(executable)], cwd=work, check=True)
