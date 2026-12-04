#pragma once

#include "../graphics/Font5x7.h"
#include "../graphics/FontSymbols.h"
#include "../views/ScrollingTextView.h"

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

        ScrollingTextView view;
        ScrollingTextViewConfig text;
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

        text.text[0] = 'A';
        text.text[1] = '\0';
        view.configure(text);
        const int16_t shortRight = FrameBuffer::Width - reference.measureText(text.text);
        return matchesAt(10300, shortRight) && matchesAt(12000, shortRight);
    }

    inline bool run()
    {
        return positions() && rendering();
    }
}
