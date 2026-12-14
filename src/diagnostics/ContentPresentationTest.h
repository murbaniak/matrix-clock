#pragma once

#include "../display/PresenceController.h"
#include "../display/TemporaryOverlay.h"
#include "../views/SettingsView.h"

#include <initializer_list>
#include "../graphics/Font5x7.h"
#include "../graphics/FontSymbols.h"
#include "../views/TextView.h"

namespace ContentPresentationTest
{
    inline bool positions()
    {
        HorizontalScroller scroller;
        ContentPresentationConfig config;
        const auto x = [&](int32_t width, uint64_t now, uint64_t key = 1)
        {
            return scroller.position(width, 27, key, config, now).x;
        };

        config.alignment = ContentAlignment::Left;
        if (x(15, 0) != 0 || x(27, 0) != 0 || x(35, 0) != 0)
            return false;
        config.alignment = ContentAlignment::Center;
        if (x(15, 0) != 6 || x(27, 0) != 0 || x(35, 0) != -4)
            return false;
        config.alignment = ContentAlignment::Right;
        if (x(15, 0) != 12 || x(27, 0) != 0 || x(35, 0) != -8)
            return false;

        config.overflow = ContentOverflow::Scroll;
        config.scrollMode = ScrollMode::Once;
        scroller.activate(0);
        if (x(28, 999) != 0 || x(28, 1000) != 0 || x(28, 1099) != 0 ||
            x(28, 1100) != -1 || x(28, 15000) != -1 ||
            x(15, 16000) != 12 || x(15, 50000) != 12)
            return false;

        config.scrollMode = ScrollMode::Bounce;
        scroller.activate(100);
        if (x(29, 1199) != 0 || x(29, 1200) != -1 || x(29, 1300) != -2 ||
            x(29, 2299) != -2 || x(29, 2300) != -2 || x(29, 2400) != -1 ||
            x(29, 2500) != 0 || x(29, 3500) != 0 || x(29, 3600) != -1)
            return false;
        if (x(29, 3600, 2) != 0 || x(29, 4700, 2) != -1)
            return false;
        config.scrollSpeed = 20;
        if (x(29, 4800, 2) != 0 || x(29, 5850, 2) != -1)
            return false;

        config.scrollMode = ScrollMode::Loop;
        config.scrollSpeed = 10;
        scroller.activate(0);
        const auto loop = scroller.position(30, 27, 1, config, 4100);
        if (loop.x != -31 || loop.repeatDistance != 35 || x(30, 4500) != 0 ||
            x(30, 4600) != -1)
            return false;

        config.scrollMode = ScrollMode::Once;
        scroller.activate(UINT64_MAX - 49);
        return x(28, 1049) == 0 && x(28, 1050) == -1;
    }

    inline bool rendering()
    {
        FrameBuffer buffer;
        FrameBuffer referenceBuffer;
        Graphics graphics(buffer);
        Graphics reference(referenceBuffer);
        Font5x7 font;
        graphics.setFont(font);
        reference.setFont(font);
        HorizontalScroller scroller;
        ContentPresentationConfig config;
        const ContentRun composite[] = {
            {nullptr, MatrixColors::Red, FontSymbols::House},
            {"1\xC2\xB0", MatrixColors::Green}
        };
        if (graphics.measureContent(composite, 2) != 15 ||
            graphics.measureText("1234.,") != 28)
            return false;

        config.alignment = ContentAlignment::Left;
        graphics.drawContent(1, 15, 1, composite, 2, scroller, config, 0);
        reference.drawChar(1, 1, FontSymbols::House, MatrixColors::Red);
        reference.drawText(7, 1, "1\xC2\xB0", MatrixColors::Green);
        for (size_t i = 0; i < FrameBuffer::PixelCount; ++i)
            if (buffer.data()[i] != referenceBuffer.data()[i])
                return false;

        graphics.clear();
        graphics.drawContent(8, 4, 1, composite, 2, scroller, config, 0);
        bool any = false;
        for (int16_t y = 0; y < FrameBuffer::Height; ++y)
            for (int16_t x = 0; x < FrameBuffer::Width; ++x)
                if (buffer.getPixel(x, y) != MatrixColors::Black)
                {
                    if (x < 8 || x >= 12)
                        return false;
                    any = true;
                }
        if (!any)
            return false;

        TextView view;
        TextViewConfig text;
        text.appearance.presentation.alignment = ContentAlignment::Right;
        text.appearance.presentation.overflow = ContentOverflow::Clip;
        text.appearance.presentation.scrollMode = ScrollMode::Bounce;
        view.configure(text);
        view.onEnter(100);

        const auto matchesAt = [&](uint64_t now, int16_t x)
        {
            graphics.clear();
            reference.clear();
            view.render(graphics, now);
            reference.drawText(x, 1, text.text, MatrixColors::Green);
            for (size_t i = 0; i < FrameBuffer::PixelCount; ++i)
                if (buffer.data()[i] != referenceBuffer.data()[i])
                    return false;
            return true;
        };
        const int32_t width = reference.measureText(text.text);
        const int16_t rightAligned = FrameBuffer::Width - width;
        if (rightAligned >= 0 || !matchesAt(100, rightAligned) ||
            !matchesAt(1200, rightAligned) || !matchesAt(9000, rightAligned))
            return false;

        text.appearance.presentation.overflow = ContentOverflow::Scroll;
        view.configure(text);
        view.onEnter(9000);
        if (!matchesAt(9000, 0) || !matchesAt(10000, 0) ||
            !matchesAt(10100, -1) || !matchesAt(10200, -2))
            return false;

        view.onEnter(10200);
        if (!matchesAt(10200, 0))
            return false;

        const auto backgroundOnly = [&](uint64_t now, MatrixColor expected)
        {
            graphics.clear(view.backgroundColor());
            view.renderFrame(graphics, now);
            for (size_t i = 0; i < FrameBuffer::PixelCount; ++i)
                if (buffer.data()[i] != expected)
                    return false;
            return view.presentationComplete() && !view.durationElapsed(6999, 7000) &&
                   view.durationElapsed(7000, 7000);
        };
        const TextViewConfig scrolling = text;
        text.text[0] = '\0';
        text.appearance.backgroundBrightness = 0;
        view.configure(text, 10201);
        if (!backgroundOnly(10201, MatrixColors::Black))
            return false;
        text.appearance.backgroundColor = MatrixColors::Red;
        text.appearance.backgroundBrightness = 128;
        view.configure(text, 10202);
        if (!backgroundOnly(10202, MatrixColor(128, 0, 0)))
            return false;

        text = scrolling;
        view.configure(text, 10203);
        if (!matchesAt(10203, 0) || !matchesAt(11303, -1))
            return false;

        text.text[0] = 'A';
        text.text[1] = '\0';
        view.configure(text);
        const int16_t shortRight = FrameBuffer::Width - reference.measureText(text.text);
        return matchesAt(11400, shortRight) && matchesAt(12000, shortRight);
    }

    inline bool completion()
    {
        HorizontalScroller scroller;
        ContentPresentationConfig config;
        config.overflow = ContentOverflow::Scroll;
        config.scrollSpeed = 10;
        config.scrollStartDelayMs = 100;
        config.scrollEndDelayMs = 150;
        const auto frame = [&](int32_t width, uint64_t now, uint64_t key = 1)
        {
            scroller.beginPresentationFrame();
            const auto pos = scroller.position(width, 27, key, config, now);
            scroller.framePresented(now);
            return pos.x;
        };

        scroller.activate(0, true);
        if (scroller.presentationComplete() || frame(27, 0) != 0 || !scroller.presentationComplete())
            return false;
        scroller.activate(0, true);
        config.overflow = ContentOverflow::Clip;
        frame(40, 0);
        if (!scroller.presentationComplete())
            return false;
        config.overflow = ContentOverflow::Scroll;

        config.scrollMode = ScrollMode::Once;
        scroller.activate(0, true);
        if (frame(30, 399) != -2 || scroller.presentationComplete() ||
            frame(30, 800) != -3 || scroller.presentationComplete())
            return false;
        scroller.delay(3000);
        if (frame(30, 3949) != -3 || scroller.presentationComplete() ||
            frame(30, 3950) != -3 || !scroller.presentationComplete())
            return false;

        scroller.activate(UINT64_MAX - 99, true);
        return frame(30, 300) == -3 && !scroller.presentationComplete() &&
               frame(30, 450) == -3 && scroller.presentationComplete();
    }

    inline bool cycles()
    {
        HorizontalScroller scroller;
        ContentPresentationConfig config;
        config.overflow = ContentOverflow::Scroll;
        config.alignment = ContentAlignment::Right;
        config.scrollStartDelayMs = 100;
        config.scrollEndDelayMs = 150;
        const auto frame = [&](int32_t width, uint64_t now, uint64_t key = 1)
        {
            scroller.beginPresentationFrame();
            const auto position = scroller.position(width, 27, key, config, now);
            scroller.framePresented(now);
            return position.x;
        };
        const ViewDurationConfig content{ViewDurationPolicy::Content, 200, 10000};
        const ViewDurationConfig extended{ViewDurationPolicy::Extended, 200, 10000};
        const ViewDurationConfig timed{ViewDurationPolicy::Timed, 200, 10000};
        struct Case { ScrollMode mode; int32_t width; uint16_t speed; uint64_t cycle; };
        constexpr Case cases[] = {
            {ScrollMode::Bounce, 30, 10, 950},
            {ScrollMode::Bounce, 40, 13, 2350},
            {ScrollMode::Loop, 30, 10, 3600},
            {ScrollMode::Loop, 40, 20, 2350}
        };
        config.scrollGapPixels = 5;
        for (const auto& test : cases)
        {
            config.scrollMode = test.mode;
            config.scrollSpeed = test.speed;
            scroller.activate(0, true);
            if (frame(test.width, 99) != 0 || scroller.presentationComplete() ||
                frame(test.width, test.cycle - 1) != (test.mode == ScrollMode::Bounce ? 0 : -(test.width + 4)) ||
                scroller.presentationComplete() ||
                content.elapsed(test.cycle - 1, 500, false) ||
                extended.elapsed(test.cycle - 1, 500, false) ||
                !timed.elapsed(500, 500, scroller.presentationComplete()))
                return false;
            if (frame(test.width, test.cycle) != 0 || !scroller.presentationComplete() ||
                !content.elapsed(test.cycle, 500, true) || !extended.elapsed(test.cycle, 500, true) ||
                extended.elapsed(test.cycle, 5000, true) || !extended.elapsed(5000, 5000, true))
                return false;
        }

        config.scrollMode = ScrollMode::Bounce;
        config.scrollSpeed = 10;
        scroller.activate(0, true);
        if (frame(30, 400) != -3 || frame(30, 549) != -3 ||
            frame(30, 650) != -2 || scroller.presentationComplete())
            return false;
        const ViewDurationConfig contentCap{ViewDurationPolicy::Content, 200, 900};
        const ViewDurationConfig extendedCap{ViewDurationPolicy::Extended, 200, 900};
        if (frame(30, 850) != 0 || scroller.presentationComplete() ||
            frame(30, 900) != 0 || scroller.presentationComplete() ||
            contentCap.elapsed(899, 500, false) || !contentCap.elapsed(900, 500, false) ||
            extendedCap.elapsed(899, 500, false) || !extendedCap.elapsed(900, 500, false) ||
            frame(30, 949) != 0 || scroller.presentationComplete() ||
            frame(30, 950) != 0 || !scroller.presentationComplete() ||
            frame(30, 1050) != -1)
            return false;

        config.scrollStartDelayMs = config.scrollEndDelayMs = 0;
        scroller.activate(0, true);
        if (frame(30, 300) != -3 || scroller.presentationComplete() ||
            frame(30, 599) != -1 || scroller.presentationComplete() ||
            frame(30, 600) != 0 || !scroller.presentationComplete() ||
            frame(30, 700) != -1)
            return false;

        config.scrollStartDelayMs = 100;
        config.scrollEndDelayMs = 150;
        config.scrollMode = ScrollMode::Loop;
        scroller.activate(0, true);
        frame(30, 0);
        if (frame(30, 500, 2) != 0 || frame(30, 4099, 2) != -34 ||
            scroller.presentationComplete() || frame(30, 4100, 2) != 0 ||
            !scroller.presentationComplete())
            return false;

        const ViewDurationConfig limited{ViewDurationPolicy::Content, 1000, 1500};
        const ViewDurationConfig extendedLimit{ViewDurationPolicy::Extended, 1000, 1500};
        return !limited.elapsed(999, 500, true) && limited.elapsed(1000, 500, true) &&
               !limited.elapsed(1499, 500, false) && limited.elapsed(1500, 500, false) &&
               !extendedLimit.elapsed(1499, 500, false) && extendedLimit.elapsed(1500, 500, false);
    }

    inline bool loopSuspension()
    {
        FrameBuffer buffer;
        Graphics graphics(buffer);
        Font5x7 font;
        graphics.setFont(font);
        TextView view;
        TextViewConfig config;
        std::strcpy(config.text, "ABCDEFGHIJK!");
        auto& presentation = config.appearance.presentation;
        presentation.overflow = ContentOverflow::Scroll;
        presentation.scrollMode = ScrollMode::Loop;
        presentation.scrollSpeed = 1000;
        presentation.scrollStartDelayMs = 0;
        if (graphics.measureText(config.text) != 67)
            return false;
        view.configure(config);
        view.onEnter(0);
        view.renderFrame(graphics, 0);

        SettingsView settings;
        settings.onEnter(1);
        settings.renderFrame(graphics, 400);
        settings.onExit(501);
        view.resumeAfterPause(500);
        view.renderFrame(graphics, 540);
        if (view.presentationComplete())
            return false;

        TemporaryOverlay brightness;
        const ContentRun run{config.text, MatrixColors::White};
        if (!brightness.show(graphics, &run, 1, config.appearance, 1000, 541))
            return false;
        brightness.render(graphics, 1441);
        view.resumeAfterPause(brightness.dismiss(1541));

        PresenceController presence;
        PresenceConfig presenceConfig;
        presenceConfig.inactivityTimeoutMs = 10;
        presenceConfig.staleTimeoutMs = 5000;
        presenceConfig.inactiveMode = PresenceInactiveMode::Off;
        presence.configure(presenceConfig);
        presence.observe({1542, false, false, true, true, 1, 1542}, 1542);
        presence.update(1552);
        if (presence.outputState() != PresenceController::State::Off)
            return false;

        // No normal frame during OFF. DIMMED resumes tracking with the same phase.
        view.resumeAfterPause(4000);
        presenceConfig.inactiveMode = PresenceInactiveMode::Dimmed;
        presence.configure(presenceConfig);
        presence.update(5592);
        if (presence.outputState() != PresenceController::State::Dimmed)
            return false;
        view.renderFrame(graphics, 5592); // 92 ms of visible time covers the 72 ms period.
        return view.presentationComplete();
    }

    inline bool durations()
    {
        const ViewDurationConfig timed{};
        const ViewDurationConfig content{ViewDurationPolicy::Content, 3000, 120000};
        const ViewDurationConfig extended{ViewDurationPolicy::Extended, 3000, 120000};
        if (timed.elapsed(4999, 5000, true) || !timed.elapsed(5000, 5000, false) ||
            content.elapsed(2999, 6000, true) || !content.elapsed(3000, 6000, true) ||
            content.elapsed(119999, 6000, false) || !content.elapsed(120000, 6000, false) ||
            extended.elapsed(4999, 5000, true) || !extended.elapsed(5000, 5000, true) ||
            extended.elapsed(6000, 5000, false) || !extended.elapsed(120000, 5000, false) ||
            extended.elapsed(120000, 150000, true) || !extended.elapsed(150000, 150000, false))
            return false;

        FrameBuffer buffer;
        Graphics graphics(buffer);
        Font5x7 font;
        graphics.setFont(font);
        TextView view;
        TextViewConfig config;
        std::strcpy(config.text, "ABCDEFGHIJK!");
        config.appearance.presentation.overflow = ContentOverflow::Scroll;
        config.appearance.presentation.scrollSpeed = 100;
        config.appearance.presentation.scrollStartDelayMs = 20;
        config.appearance.presentation.scrollEndDelayMs = 30;
        config.appearance.presentation.scrollGapPixels = 5;
        for (auto mode : {ScrollMode::Bounce, ScrollMode::Loop})
        {
            const uint64_t cycle = mode == ScrollMode::Bounce ? 870 : 740;
            config.appearance.presentation.scrollMode = mode;
            config.duration = {ViewDurationPolicy::Content, 10, 2000};
            view.configure(config);
            view.onEnter(0);
            view.renderFrame(graphics, cycle - 1);
            if (view.durationElapsed(cycle - 1, 100))
                return false;
            view.renderFrame(graphics, cycle);
            if (!view.durationElapsed(cycle, 100))
                return false;
            config.duration.policy = ViewDurationPolicy::Extended;
            view.configure(config);
            view.onEnter(0);
            view.renderFrame(graphics, cycle - 1);
            if (view.durationElapsed(cycle - 1, 100))
                return false;
            view.renderFrame(graphics, cycle);
            if (!view.durationElapsed(cycle, 100) || view.durationElapsed(cycle, 1000))
                return false;
        }
        config = TextViewConfig{};
        config.duration = extended;
        config.appearance.presentation.overflow = ContentOverflow::Scroll;
        config.appearance.presentation.scrollMode = ScrollMode::Once;
        config.appearance.presentation.scrollSpeed = 10;
        view.configure(config);
        view.onEnter(0);
        view.renderFrame(graphics, 0);
        if (view.presentationComplete() || view.durationElapsed(5000, 5000))
            return false;

        view.resumeAfterPause(2000);
        view.renderFrame(graphics, 2500);
        if (view.presentationComplete())
            return false;

        // Keep replacing content. The view's deadline is unaffected.
        config.text[0] = 'A';
        view.configure(config);
        view.renderFrame(graphics, 119999);
        config.text[0] = 'B';
        view.configure(config);
        view.renderFrame(graphics, 120000);
        return !view.presentationComplete() && !view.durationElapsed(119999, 5000) &&
               view.durationElapsed(120000, 5000);
    }

    inline bool run()
    {
        return positions() && rendering() && completion() && cycles() &&
               loopSuspension() && durations();
    }
}
