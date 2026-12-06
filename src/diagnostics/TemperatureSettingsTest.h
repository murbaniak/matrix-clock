#pragma once

#include <algorithm>
#include <memory>
#include "../app/AppEvents.h"
#include "../app/SettingsMailbox.h"
#include "../events/EventDispatcher.h"
#include "../graphics/Font5x7.h"
#include "../graphics/FontSymbols.h"
#include "../views/IndoorTemperatureView.h"
#include "../views/OutdoorTemperatureView.h"
#include "../views/SettingsView.h"

namespace TemperatureSettingsTest
{
    inline bool menu()
    {
        SettingsView view;
        SettingsMailbox mailbox;
        ApplicationConfig config;
        SettingsMenuConfig appearance;
        appearance.appearance.presentation.scrollStartDelayMs = 0;
        appearance.appearance.presentation.scrollSpeed = 10;
        auto values = EditableSettings::from(config);
        view.configure(appearance, values, &mailbox);
        view.onEnter(0);
        const auto navigate = [&](std::initializer_list<MenuCommand> commands)
        {
            for (auto command : commands)
                if (view.interact(command, 0) != MenuResult::Changed)
                    return false;
            return true;
        };
        const auto edit = [&](SettingProperty property, const SettingValue& proposed)
        {
            if (!navigate({MenuCommand::Enter}))
                return false;
            view.interact(MenuCommand::Next, 0);
            view.interact(MenuCommand::Enter, 0);
            SettingsRequest request;
            if (!mailbox.take(request) || request.change.property != property ||
                request.change.original != values.get(property) || request.change.proposed != proposed ||
                !values.set(property, proposed))
                return false;
            view.receive({request.id, ConfigurationUpdateResult::Success, values}, 0);
            values.apply(config);
            return true;
        };
        using Command = MenuCommand;
        if (!navigate({Command::Next, Command::Next, Command::Enter}) ||
            !edit(SettingProperty::TimeFormat, ChoiceValue{0}) ||
            !navigate({Command::Next, Command::Enter}))
            return false;
        view.interact(Command::Next, 0);
        view.interact(Command::Back, 0);
        SettingsRequest canceled;
        if (mailbox.take(canceled) || !edit(SettingProperty::TemperatureUnit, ChoiceValue{1}) ||
            !navigate({Command::Back, Command::Next, Command::Enter, Command::Next, Command::Next, Command::Enter}) ||
            !edit(SettingProperty::TemperatureEnabled, false) ||
            !navigate({Command::Next, Command::Enter}))
            return false;

        FrameBuffer actualBuffer, expectedBuffer;
        Graphics actual(actualBuffer), expected(expectedBuffer);
        Font5x7 font;
        actual.setFont(font);
        expected.setFont(font);
        const auto matches = [&](const char* text, uint64_t now, int16_t x = 0)
        {
            actual.clear(view.backgroundColor());
            view.renderFrame(actual, now);
            expected.clear(view.backgroundColor());
            expected.drawText(x, 1, text, appearance.appearance.effectiveForeground());
            return std::equal(actualBuffer.data(), actualBuffer.data() + FrameBuffer::PixelCount,
                              expectedBuffer.data());
        };
        if (!matches("Temperature: OFF", 0) || !navigate({Command::Back, Command::Next}) ||
            !edit(SettingProperty::TemperatureEnabled, true) ||
            !navigate({Command::Next, Command::Enter}) || !matches("Temperature: UNAVAILABLE", 0))
            return false;

        auto queue = std::unique_ptr<EventQueue>(new (std::nothrow) EventQueue);
        if (!queue || !queue->begin())
            return false;
        auto dispatcher = std::unique_ptr<EventDispatcher>(new (std::nothrow) EventDispatcher(*queue));
        const auto deliver = [&](const IndoorTemperatureMeasurement& measurement)
        {
            return queue->publish(AppEvents::createIndoorTemperatureChanged(measurement)) == PublishResult::Enqueued &&
                   dispatcher->dispatchPending() == 1;
        };
        if (!dispatcher || !deliver({100, 0, true, true}) ||
            !dispatcher->subscribe(AppEvents::IndoorTemperatureChanged, view) ||
            !matches("Temperature: 32\xC2\xB0""F", 100) ||
            !deliver({200, 0, true, true}) || !matches("Temperature: 32\xC2\xB0""F", 300, -2) ||
            !deliver({200, 0, false, true}) || !matches("Temperature: INVALID", 400) ||
            !matches("Temperature: STALE", 10200) || !deliver({10201, 0, false, false}) ||
            !matches("Temperature: UNAVAILABLE", 10201))
            return false;
        if (!deliver({10202, 0, true, true}) || !matches("Temperature: 32\xC2\xB0""F", 10202))
            return false;
        values.temperatureUnit = TemperatureUnit::Celsius;
        view.receive({0, ConfigurationUpdateResult::Success, values}, 10202);
        return matches("Temperature: 0\xC2\xB0""C", 10202) &&
               deliver({10203, 20.25f, true, true}) && matches("Temperature: 20.25\xC2\xB0""C", 10203) &&
               !config.display.views.time.use24HourFormat && config.sensors.temperature.sampleIntervalMs == 2000;
    }

    inline bool views()
    {
        IndoorTemperatureView indoor;
        OutdoorTemperatureView outdoor;
        TemperatureViewConfig config;
        config.showIcon = false;
        config.appearance.foregroundColor = MatrixColors::Green;
        indoor.configure(config);
        outdoor.configure(config);
        indoor.onEvent(AppEvents::createIndoorTemperatureChanged({1, 20, true, true}));
        WeatherData weather;
        weather.status = WeatherStatus::Valid;
        weather.temperatureCelsius = 20;
        outdoor.onEvent(AppEvents::createWeatherChanged(weather));

        FrameBuffer actualBuffer, expectedBuffer;
        Graphics actual(actualBuffer), expected(expectedBuffer);
        Font5x7 font;
        actual.setFont(font);
        expected.setFont(font);
        const auto matches = [&](TemperatureView& view, const char* text)
        {
            actual.clear();
            expected.clear();
            view.renderFrame(actual, 0);
            expected.drawText((FrameBuffer::Width - expected.measureText(text)) / 2,
                              1, text, MatrixColors::Green);
            return std::equal(actualBuffer.data(), actualBuffer.data() + FrameBuffer::PixelCount,
                              expectedBuffer.data());
        };
        if (!matches(indoor, "20\xC2\xB0") || !matches(outdoor, "20\xC2\xB0"))
            return false;

        SettingsResult result;
        result.values.temperatureUnit = TemperatureUnit::Fahrenheit;
        const auto update = AppEvents::createSettingsUpdated(result);
        indoor.onEvent(update);
        outdoor.onEvent(update);
        return matches(indoor, "68\xC2\xB0") && matches(outdoor, "68\xC2\xB0");
    }
}
