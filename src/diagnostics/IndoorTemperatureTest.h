#pragma once

#include <algorithm>
#include <memory>
#include "../graphics/Font5x7.h"
#include "../graphics/FontSymbols.h"
#include "../views/IndoorTemperatureView.h"
#include "../app/AppEvents.h"
#include "../events/EventDispatcher.h"
#include "../services/IndoorTemperatureMonitor.h"
#include "../services/Max6675Protocol.h"

namespace IndoorTemperatureTest
{
    static_assert(Max6675Protocol::decode(0) == 0);
    static_assert(Max6675Protocol::decode(9) == 0.25f);
    static_assert(Max6675Protocol::decode(0x7FF8) == 1023.75f);
    static_assert(Max6675Protocol::decode(4) < 0);
    static_assert(Max6675Protocol::decode(2) < 0);
    static_assert(Max6675Protocol::decode(0x8000) < 0);
    static_assert(Max6675Protocol::simulatedTemperature(0, false) == 0);
    static_assert(Max6675Protocol::simulatedTemperature(2048, false) == 25);
    static_assert(Max6675Protocol::simulatedTemperature(4095, false) == 50);
    static_assert(Max6675Protocol::simulatedTemperature(4095, true) < 0);

    inline bool monitor()
    {
        using Change = IndoorTemperatureMonitor::Change;
        struct Provider
        {
            unsigned starts = 0;
            float reading = 0;
            void begin() { ++starts; }
            float read() { return reading; }
        } provider;
        IndoorTemperatureMonitor monitor;
        TemperatureSensorConfig config;
        constexpr uint64_t start = UINT64_MAX - 100;
        const auto tick = [&](uint64_t elapsed) { return monitor.update(config, start + elapsed, provider); };
        if (tick(0) != Change::Started || tick(249) != Change::None ||
            tick(250) != Change::Sample || monitor.measurement().celsius != 0 ||
            !monitor.measurement().valid || tick(2250) != Change::Sample ||
            monitor.measurement().monotonicMs != start + 2250)
            return false;
        provider.reading = -1;
        if (tick(4250) != Change::Invalid || monitor.measurement().valid || !monitor.measurement().available ||
            tick(6250) != Change::None || tick(8250) != Change::Unavailable ||
            monitor.measurement().available || tick(13249) != Change::None ||
            tick(13250) != Change::Started || provider.starts != 2)
            return false;
        provider.reading = 22.25f;
        if (tick(13500) != Change::Sample || monitor.measurement().celsius != 22.25f ||
            tick(23500) != Change::Stale || monitor.measurement().valid)
            return false;
        config.enabled = false;
        if (tick(23501) != Change::Disabled || tick(30000) != Change::None ||
            monitor.measurement().available || provider.starts != 2)
            return false;
        config.enabled = true;
        return tick(30001) == Change::Started && tick(30250) == Change::None &&
               tick(30251) == Change::Sample && monitor.measurement().valid;
    }

    inline bool events()
    {
        auto queue = std::unique_ptr<EventQueue>(new (std::nothrow) EventQueue);
        if (!queue || !queue->begin())
            return false;
        auto dispatcher = std::unique_ptr<EventDispatcher>(new (std::nothrow) EventDispatcher(*queue));
        if (!dispatcher ||
            queue->publish(AppEvents::createIndoorTemperatureChanged({1, 0, true, true})) != PublishResult::Enqueued ||
            queue->publish(AppEvents::createIndoorTemperatureChanged({2, 22.25f, true, true})) != PublishResult::Replaced ||
            dispatcher->dispatchPending() != 1)
            return false;
        Event retained;
        IndoorTemperatureMeasurement sample;
        return dispatcher->getRetainedEvent(AppEvents::IndoorTemperatureChanged, retained) &&
               retained.getPayload(sample) && sample.valid && sample.monotonicMs == 2 && sample.celsius == 22.25f;
    }

    inline bool deliveryAndRendering()
    {
        auto queue = std::unique_ptr<EventQueue>(new (std::nothrow) EventQueue);
        if (!queue || !queue->begin())
            return false;
        auto dispatcher = std::unique_ptr<EventDispatcher>(new (std::nothrow) EventDispatcher(*queue));
        if (!dispatcher)
            return false;

        IndoorTemperatureView view;
        TemperatureViewConfig config;
        config.showIcon = true;
        config.unit = TemperatureUnit::Celsius;
        config.appearance.foregroundColor = MatrixColors::Red;
        config.appearance.foregroundBrightness = 128;
        config.appearance.backgroundColor = MatrixColors::Blue;
        config.appearance.backgroundBrightness = 64;
        view.configure(config);

        FrameBuffer actualBuffer, expectedBuffer;
        Graphics actual(actualBuffer), expected(expectedBuffer);
        Font5x7 font;
        actual.setFont(font);
        expected.setFont(font);

        const auto publish = [&](const IndoorTemperatureMeasurement& sample)
        {
            return queue->publish(AppEvents::createIndoorTemperatureChanged(sample)) == PublishResult::Enqueued &&
                   dispatcher->dispatchPending() == 1;
        };
        const auto matches = [&](const char* text, uint64_t now)
        {
            actual.clear(view.backgroundColor());
            view.renderFrame(actual, now);
            const MatrixColor foreground{128, 0, 0};
            expected.clear(MatrixColor{0, 0, 64});
            expected.drawChar(1, 1, FontSymbols::House, foreground);
            expected.drawText(FrameBuffer::Width - 1 - expected.measureText(text), 1, text, foreground);
            return std::equal(actualBuffer.data(), actualBuffer.data() + FrameBuffer::PixelCount,
                              expectedBuffer.data());
        };

        return publish({100, 21, true, true}) &&
               dispatcher->subscribe(AppEvents::IndoorTemperatureChanged, view) &&
               matches("21\xC2\xB0", 100) &&
               publish({200, 0, true, true}) && matches("0\xC2\xB0", 200) &&
               publish({300, 24.25f, true, true}) && matches("24\xC2\xB0", 300) &&
               publish({300, 24.25f, false, true}) && matches("--\xC2\xB0", 400) &&
               publish({300, 24.25f, false, false}) && matches("--\xC2\xB0", 500) &&
               publish({600, 19.75f, true, true}) && matches("20\xC2\xB0", 600);
    }

    inline bool scrollContinuity()
    {
        IndoorTemperatureView view;
        TemperatureViewConfig config;
        config.showIcon = true;
        config.unit = TemperatureUnit::Fahrenheit;
        config.appearance.foregroundColor = MatrixColors::Green;
        auto& presentation = config.appearance.presentation;
        presentation.alignment = ContentAlignment::Left;
        presentation.overflow = ContentOverflow::Scroll;
        presentation.scrollMode = ScrollMode::Once;
        presentation.scrollSpeed = 10;
        presentation.scrollStartDelayMs = 0;
        view.configure(config);

        FrameBuffer actualBuffer, expectedBuffer;
        Graphics actual(actualBuffer), expected(expectedBuffer);
        Font5x7 font;
        actual.setFont(font);
        expected.setFont(font);
        const char* original = "1832\xC2\xB0";
        const char* changed = "1833\xC2\xB0";
        const ContentRun runs[] = {
            {nullptr, MatrixColors::Green, FontSymbols::House},
            {original, MatrixColors::Green}
        };
        if (actual.measureContent(runs, 2) <= FrameBuffer::Width - 2)
            return false;

        const auto deliver = [&](uint64_t now, float celsius)
        {
            view.onEvent(AppEvents::createIndoorTemperatureChanged({now, celsius, true, true}));
        };
        const auto matches = [&](uint64_t now, int16_t offset, const char* text)
        {
            actual.clear();
            view.renderFrame(actual, now);
            expected.clear();
            expected.drawChar(1 - offset, 1, FontSymbols::House, MatrixColors::Green);
            const int16_t textX = 1 - offset + font.getGlyph(FontSymbols::House).width + font.spacing();
            expected.drawText(textX, 1, text, MatrixColors::Green);
            for (int16_t y = 0; y < FrameBuffer::Height; ++y)
            {
                expectedBuffer.setPixel(0, y, MatrixColors::Black);
                expectedBuffer.setPixel(FrameBuffer::Width - 1, y, MatrixColors::Black);
            }
            return std::equal(actualBuffer.data(), actualBuffer.data() + FrameBuffer::PixelCount,
                              expectedBuffer.data());
        };

        view.onEnter(1000);
        deliver(1000, 1000);
        if (!matches(1000, 0, original) || !matches(1100, 1, original))
            return false;
        deliver(1200, 1000);
        if (!matches(1200, 2, original))
            return false;
        deliver(1300, 999.75f);
        if (!matches(1300, 3, original))
            return false;
        deliver(1400, 1000.5f);
        return matches(1400, 0, changed) && matches(1500, 1, changed);
    }
}
