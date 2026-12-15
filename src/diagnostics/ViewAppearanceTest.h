#pragma once

#include "BackgroundEffectsTest.h"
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
    inline bool animations()
    {
        FrameBuffer first, second;
        BackgroundAnimationConfig config;
        config.primaryColor = {220, 10, 30, 90};
        config.secondaryColor = {8, 210, 60, 200};
        config.brightness = 192;
        const auto equal = [&] {
            for (size_t i = 0; i < FrameBuffer::PixelCount; ++i)
                if (first.data()[i] != second.data()[i]) return false;
            return true;
        };
        for (const auto& effect : EffectRegistry::Effects)
        {
            if (EffectRegistry::find(effect.id) != &effect) return false;
            for (const uint16_t speed : {1, 100})
            {
                config.speed = speed;
                effect.render(first, config, 0);
                effect.render(second, config, 0);
                if (!equal()) return false;
                effect.render(second, config, 877);
                if (equal()) return false;
            }
            const auto original = config.secondaryColor;
            config.secondaryColor = config.primaryColor;
            effect.render(first, config, UINT64_C(4294967400));
            if (effect.render != EffectRegistry::breathing)
            {
                second.clear(config.primaryColor.scaled(config.brightness));
                if (!equal()) return false;
            }
            config.secondaryColor = original;
            config.brightness = 0;
            effect.render(first, config, 913);
            second.clear();
            if (!equal()) return false;
            config.brightness = 192;
        }
        config.speed = 100;
        EffectRegistry::colorCycle(first, config, 0);
        EffectRegistry::colorCycle(second, config, 2400);
        if (!equal()) return false;
        EffectRegistry::colorCycle(second, config, 2399);
        const auto a = first.data()[0], b = second.data()[0];
        if (a.r - b.r > 1 || b.g - a.g > 1 || b.w - a.w > 1) return false;

        GlobalAppearanceConfig global;
        global.backgroundType = BackgroundType::Animated;
        global.animation = config;
        BackgroundTimeline shared;
        shared.configure(config.effect, 100);
        TextViewConfig local;
        local.text[0] = '\0';
        local.appearance.backgroundType = BackgroundType::Animated;
        TextView view, next;
        view.configure(local);
        view.useGlobalAppearance(global, local.appearance, &shared, 200);
        view.activateBackground(300);
        if (view.backgroundFrame(800).elapsedMs != 500) return false;
        global.backgroundEnabled = true;
        next.useGlobalAppearance(global, local.appearance, &shared, 810);
        next.activateBackground(900);
        if (next.backgroundFrame(1000).elapsedMs != 900 || view.backgroundFrame(1000).elapsedMs != 900)
            return false;
        global.backgroundEnabled = false;
        shared.configure(config.effect, 1100);
        view.useGlobalAppearance(global, local.appearance, &shared, 1100);
        if (view.backgroundFrame(1200).elapsedMs != 900) return false;
        view.activateBackground(1200);
        if (view.backgroundFrame(1199).elapsedMs != 0 || view.backgroundFrame(1210).elapsedMs != 10)
            return false;

        Font5x7 font;
        Graphics graphics(first);
        graphics.setFont(font);
        auto frame = view.backgroundFrame(1300);
        BackgroundRenderer::render(first, frame);
        BackgroundRenderer::render(second, frame);
        view.renderFrame(graphics, 1300);
        if (!equal() || !view.presentationComplete()) return false;
        std::strcpy(local.text, "A");
        view.configure(local, 1300);
        view.renderFrame(graphics, 1300);
        return !equal() && first.getPixel(0, 0) == second.getPixel(0, 0);
    }

    inline bool run()
    {
        if (!BackgroundEffectsTest::run() || !animations()) return false;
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
