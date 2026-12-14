#pragma once

#include "../display/PowerLimiter.h"
#include "../display/BackgroundRenderer.h"
#include "../display/TemporaryOverlay.h"
#include "../graphics/Font5x7.h"
#include "../views/OutdoorTemperatureView.h"
#include "../views/TextView.h"
#include "../views/SettingsView.h"
#include "../views/TimeView.h"

namespace ViewAppearanceTest
{
    inline bool run()
    {
        FrameBuffer buffer;
        Graphics graphics(buffer);
        Font5x7 font;
        graphics.setFont(font);

        TimeView time;
        TimeViewConfig clock;
        clock.appearance = {MatrixColors::Green, MatrixColors::Red, 128, 64};
        time.configure(clock);
        AppEvents::DateTimePayload dateTime{};
        dateTime.valid = true;
        dateTime.hour = 12;
        dateTime.minute = 34;
        time.onEvent(AppEvents::createDateTimeChanged(dateTime));
        const MatrixColor background(64, 0, 0, 0);
        const MatrixColor foreground(0, 128, 0, 0);
        const auto render = [&](View& view, uint64_t now)
        {
            BackgroundRenderer::render(buffer, view.backgroundColor());
            view.render(graphics, now);
        };

        render(time, 0);
        if (buffer.getPixel(0, 0) != background || buffer.getPixel(13, 3) != foreground)
            return false;
        render(time, 500);
        if (buffer.getPixel(13, 3) != background)
            return false;

        GlobalAppearanceConfig global;
        global.foreground = {MatrixColors::Yellow, 45};
        global.solid = {MatrixColors::Blue, 70};
        for (unsigned flags = 0; flags < 16; ++flags)
        {
            global.foregroundEnabled = flags & 1;
            global.backgroundEnabled = flags & 2;
            clock.appearance.globalForeground = flags & 4;
            clock.appearance.globalBackground = flags & 8;
            time.useGlobalAppearance(global, clock.appearance);
            const auto effectiveForeground = flags & 5 ? global.foreground.effectiveColor() : foreground;
            const auto effectiveBackground = flags & 10 ? global.solid.effectiveColor() : background;
            render(time, 0);
            if (buffer.getPixel(0, 0) != effectiveBackground || buffer.getPixel(13, 3) != effectiveForeground)
                return false;
            render(time, 500);
            if (buffer.getPixel(13, 3) != effectiveBackground)
                return false;
        }
        global.foregroundEnabled = global.backgroundEnabled = false;
        clock.appearance.globalForeground = clock.appearance.globalBackground = false;
        time.useGlobalAppearance(global, clock.appearance);

        // Compare the actual 12-hour frame with the corresponding stationary numeric frame.
        TimeView numeric;
        numeric.configure(clock);
        time.setMode(ViewMode::Off);
        SettingsResult format{};
        format.values.use24HourFormat = false;
        time.onEvent(AppEvents::createSettingsUpdated(format));
        FrameBuffer clockExpected;
        Graphics clockReference(clockExpected);
        clockReference.setFont(font);
        const uint8_t hours[][2] = {{0, 12}, {9, 9}, {12, 12}, {13, 1}, {21, 9}, {23, 11}};
        for (const auto& hour : hours)
        {
            dateTime.hour = hour[0];
            time.onEvent(AppEvents::createDateTimeChanged(dateTime));
            dateTime.hour = hour[1];
            numeric.onEvent(AppEvents::createDateTimeChanged(dateTime));
            for (const uint64_t now : {0ULL, 500ULL, 1800ULL})
            {
                render(time, now);
                clockReference.clear(background);
                numeric.render(clockReference, now);
                for (size_t pixel = 0; pixel < FrameBuffer::PixelCount; ++pixel)
                    if (buffer.data()[pixel] != clockExpected.data()[pixel])
                        return false;
            }
        }

        TextView textView;
        TextViewConfig text;
        text.appearance = {MatrixColors::Blue, MatrixColors::White, 128, 32};
        text.appearance.presentation.overflow = ContentOverflow::Scroll;
        textView.configure(text);
        textView.onEnter(0);
        render(textView, 0);
        if (buffer.getPixel(0, 0) != MatrixColor(0, 0, 0, 32))
            return false;
        render(textView, 1800);
        bool hasForeground = false;
        for (size_t i = 0; i < FrameBuffer::PixelCount; ++i)
            hasForeground |= buffer.data()[i] == MatrixColor(0, 0, 128, 0);
        if (!hasForeground || PowerLimiter{}.evaluate(buffer, 0).effectiveBrightness != 0)
            return false;

        OutdoorTemperatureView outdoor;
        TemperatureViewConfig temperature;
        temperature.appearance = clock.appearance;
        temperature.showIcon = false;
        outdoor.configure(temperature);
        render(outdoor, 0);
        FrameBuffer expected;
        Graphics reference(expected);
        reference.setFont(font);
        reference.clear(background);
        reference.drawTextCentered(1, "--\xC2\xB0", foreground);
        for (size_t i = 0; i < FrameBuffer::PixelCount; ++i)
        {
            if (buffer.data()[i] != expected.data()[i])
                return false;
        }

        SettingsView settings;
        settings.onEnter(0);
        render(settings, 0);
        if (buffer.getPixel(0, 0) != MatrixColors::Black)
            return false;
        SettingsMenuConfig settingsConfig;
        settingsConfig.inactivityTimeoutMs = 1000;
        settingsConfig.appearance.backgroundColor = MatrixColors::Red;
        settingsConfig.appearance.backgroundBrightness = 64;
        settings.applyConfig(settingsConfig);
        render(settings, 500);
        if (buffer.getPixel(0, 0) != background || settings.modalExpired(999) ||
            !settings.modalExpired(1000))
            return false;

        TemporaryOverlay overlay;
        BrightnessOverlayConfig overlayConfig;
        const ContentRun runs[] = {{"42%", overlayConfig.appearance.foregroundColor}};
        if (!overlay.show(graphics, runs, 1, overlayConfig.appearance, 5000, 0))
            return false;
        overlay.render(graphics, 0);
        overlayConfig.durationMs = 1000;
        overlayConfig.appearance.backgroundColor = MatrixColors::Red;
        overlayConfig.appearance.backgroundBrightness = 64;
        overlayConfig.appearance.foregroundColor = MatrixColor(0, 0, 0, 80);
        overlay.updateBrightness(graphics, overlayConfig, 500);
        overlay.render(graphics, 500);
        bool hasWhite = false;
        for (size_t i = 0; i < FrameBuffer::PixelCount; ++i)
            hasWhite |= buffer.data()[i] == MatrixColor(0, 0, 0, 80);
        return hasWhite && buffer.getPixel(0, 0) == background &&
               !overlay.expired(999) && overlay.expired(1000);
    }
}
