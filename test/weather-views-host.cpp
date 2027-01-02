// Host-only deterministic Open-Meteo and matrix rendering checks.
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <esp_timer.h>
#include "src/app/AppTopics.h"
#include "src/core/FixedPoolBackend.h"
#include "src/events/EventScheduler.h"
#include "src/services/TelemetryService.h"
#include "src/graphics/Font5x7.h"
#include "src/services/HttpsJson.h"
#include "src/services/OpenMeteoProvider.h"
#include "src/services/RestReadModel.h"
#include "src/views/OutdoorHumidityView.h"
#include "src/views/PressureView.h"

int64_t esp_timer_get_time() { return 0; }
void captureSerial(const char*) {}

FetchResult fetchOpenMeteoJson(const char *, uint32_t, std::size_t, JsonDocument &)
{
    std::abort();
}

int main()
{
    JsonDocument payload;
    assert(!deserializeJson(payload, R"({
        "utc_offset_seconds":0,
        "current_units":{"time":"unixtime","temperature_2m":"\u00b0C","relative_humidity_2m":"%","pressure_msl":"hPa"},
        "current":{"time":1800000000,"temperature_2m":0,"relative_humidity_2m":0,"pressure_msl":1018.2},
        "hourly_units":{"time":"unixtime","pressure_msl":"hPa"},
        "hourly":{"time":[1800014400,1800010800,1800000000],"pressure_msl":[1020.2,1019.2,990]}})"));
    WeatherData sample;
    auto parse = [&] {
        assert(OpenMeteoProvider::parseCurrent(payload.as<JsonVariantConst>(), 1800000000, sample));
        sample.status = WeatherStatus::Valid;
        sample.freshnessMs = 100;
        return sample.trend;
    };
    auto forecast = payload["hourly"]["pressure_msl"];
    auto current = payload["current"];
    assert(parse() == PressureTrend::Stable && sample.humidityPercent == 0);
    current["time"] = 1800000900;
    assert(parse() == PressureTrend::Rising);
    current["time"] = 1800000000;
    forecast[1] = 1017.2;
    assert(parse() == PressureTrend::Stable);
    forecast[1] = 1017.1;
    assert(parse() == PressureTrend::Falling);
    forecast[1] = 1019.3;
    assert(parse() == PressureTrend::Rising);
    forecast[1] = nullptr;
    assert(parse() == PressureTrend::Unknown && sample.pressureHpa > 1018);
    payload.remove("hourly");
    current["temperature_2m"] = nullptr;
    current["relative_humidity_2m"] = 100;
    assert(parse() == PressureTrend::Unknown && sample.humidityPercent == 100 &&
           std::isnan(sample.temperatureCelsius));
    FixedPoolBackend backend;
    PayloadManager payloads(backend);
    TelemetryService telemetry;
    tskTaskControlBlock task;
    EventScheduler scheduler(payloads);
    HostFreeRTOS::currentTask = &task;
    const auto consumer = scheduler.registerConsumer(telemetry, &task);
    assert(consumer != EventSchedulerTypes::InvalidConsumer);
    assert(scheduler.registerNotificationPolicy(AppTopics::WeatherChanged, AppTopics::WeatherChangedPolicy));
    assert(scheduler.subscribeNotification(consumer, AppTopics::WeatherChanged));
    assert(scheduler.freezeRegistration());
    const auto publish = [&] {
        assert(scheduler.publish<WeatherData>(AppTopics::WeatherChanged, sample) ==
               EventScheduler::AdmissionResult::Accepted);
        assert(scheduler.dispatchPending(consumer) == 1);
    };
    RestReadModel::Runtime runtime;
    runtime.telemetry = &telemetry;
    publish();
    JsonDocument sensors;
    RestReadModel::sensors(sensors.to<JsonObject>(), runtime, 0, true);
    assert(sensors["weather"]["celsius"].isNull() && sensors["weather"]["humidityPercent"] == 100);
    RestReadModel::sensors(sensors.to<JsonObject>(), runtime, 100, true);
    assert(sensors["weather"]["status"] == "stale" && sensors["weather"]["pressureHpa"].isNull());
    current["temperature_2m"] = 20;
    current["relative_humidity_2m"] = 101;
    current["pressure_msl"] = -1;
    parse();
    assert(std::isnan(sample.humidityPercent) && std::isnan(sample.pressureHpa) &&
           sample.temperatureCelsius == 20);
    current["pressure_msl"] = 1018.2;
    current["relative_humidity_2m"] = 0;
    parse();
    publish();
    RestReadModel::sensors(sensors.to<JsonObject>(), runtime, 1, true);
    assert(sensors["weather"]["humidityPercent"] == 0 && sensors["weather"]["pressureHpa"].is<float>());
    puts("PASS parser, thresholds, interpolation, REST status, stale and recovery");

    FrameBuffer buf, expected;
    Graphics g(buf), ref(expected);
    Font5x7 font;
    g.setFont(font);
    ref.setFont(font);
    OutdoorHumidityView humidity(telemetry);
    PressureView pressure(telemetry);
    DisplayConfig cfg;
    humidity.configure(cfg.views.humidity);
    pressure.configure(cfg.views.pressure, cfg.pressureUnit);
    constexpr uint8_t masks[][7] = {{14, 17, 1, 2, 4, 0, 4},
                                    {4, 14, 21, 4, 4, 4, 4},
                                    {4, 4, 4, 4, 21, 14, 4},
                                    {0, 4, 2, 31, 2, 4, 0},
                                    {4, 14, 14, 27, 23, 31, 14}};
    auto frame = [&](View &view, int icon, const char *text, int width, int x, int ms,
                     MatrixColor color, int valueX = -1) {
        assert(g.measureText(text) + (icon >= 0 ? 6 : 0) == width);
        g.clear();
        ref.clear();
        view.renderFrame(g, ms);
        if (icon >= 0)
            for (int y = 0; y < 7; y++)
                for (int i = 0; i < 5; i++)
                    if (masks[icon][y] & (16 >> i))
                        expected.setPixel(x + i, y + 1, color);
        ref.drawText(valueX < 0 ? x + 6 : valueX, 1, text, color);
        for (int i = 0; i < FrameBuffer::PixelCount; i++)
            assert(buf.data()[i] == expected.data()[i]);
    };
    const auto yellow = MatrixColors::Yellow, cyan = MatrixColors::Cyan;
    for (int i = 0; i < 4; i++)
    {
        sample.trend = static_cast<PressureTrend>(i);
        publish();
        frame(pressure, i, "1018", 29, 0, 0, yellow);
    }
    sample.trend = PressureTrend::Rising;
    publish();
    frame(pressure, 1, "1018", 29, -2, 1200, yellow);
    frame(pressure, 1, "1018", 29, 0, 2400, yellow);
    cfg.pressureUnit = PressureUnit::InHg;
    pressure.configure(cfg.views.pressure, cfg.pressureUnit, 2400);
    frame(pressure, 1, "30.1", 25, 1, 2400, yellow, 7);
    cfg.pressureUnit = PressureUnit::HPa;
    pressure.configure(cfg.views.pressure, cfg.pressureUnit, 2450);
    sample.pressureHpa = 999.5f;
    publish();
    frame(pressure, 1, "1000", 29, 0, 2450, yellow);
    cfg.pressureUnit = PressureUnit::InHg;
    pressure.configure(cfg.views.pressure, cfg.pressureUnit, 2500);
    sample.status = WeatherStatus::Stale;
    publish();
    frame(pressure, 0, "--.-", 19, 1, 2500, yellow, 13);
    cfg.pressureUnit = PressureUnit::HPa;
    pressure.configure(cfg.views.pressure, cfg.pressureUnit);
    frame(pressure, 0, "----", 21, 1, 2600, yellow, 11);
    auto& presentation = cfg.views.humidity.appearance.presentation;
    const auto scrolling = presentation;
    presentation.alignment = ContentAlignment::Center;
    presentation.overflow = ContentOverflow::Clip;
    humidity.configure(cfg.views.humidity);
    publish();
    frame(humidity, 4, "--%", 19, 1, 0, cyan, 13);
    sample.status = WeatherStatus::Valid;
    publish();
    frame(humidity, 4, "0%", 17, 1, 10, cyan, 15);
    sample.humidityPercent = 82;
    publish();
    frame(humidity, 4, "82%", 23, 1, 15, cyan, 9);
    sample.humidityPercent = 100;
    publish();
    frame(humidity, -1, "100%", 23, 0, 20, cyan, 2);
    presentation = scrolling;
    humidity.configure(cfg.views.humidity, 20);
    frame(humidity, 4, "100%", 29, 0, 20, cyan);
    cfg.appearance.foregroundEnabled = true;
    cfg.appearance.foreground.color = MatrixColors::Red;
    humidity.useGlobalAppearance(cfg.appearance, cfg.views.humidity.appearance);
    frame(humidity, 4, "100%", 29, -2, 1220, MatrixColors::Red);
    cfg.appearance.foregroundEnabled = false;
    cfg.views.humidity.appearance.globalForeground = true;
    cfg.views.humidity.appearance.presentation.scrollMode = ScrollMode::Loop;
    humidity.configure(cfg.views.humidity, 1300);
    humidity.useGlobalAppearance(cfg.appearance, cfg.views.humidity.appearance);
    frame(humidity, 4, "100%", 29, 0, 1300, MatrixColors::Red);
    frame(humidity, 4, "100%", 29, -2, 2500, MatrixColors::Red);
    puts("PASS pixels, widths, live units, stale, Bounce and inheritance");
}
