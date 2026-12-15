#pragma once

#include "../app/InputAction.h"
#include "../services/ButtonState.h"
#include "../config/BrightnessSaveState.h"
#include "../config/BrightnessOverlayConfig.h"
#include "../display/BrightnessAdjustment.h"
#include "../display/PowerLimiter.h"
#include "../display/TemporaryOverlay.h"
#include "../graphics/Font5x7.h"
#include "../graphics/FontSymbols.h"

namespace BrightnessFeedbackTest
{
    inline bool values()
    {
        using namespace BrightnessAdjustment;
        return adjust(BrightnessMode::Manual, 75, true) == 80 &&
               adjust(BrightnessMode::Manual, 97, true) == 100 &&
               adjust(BrightnessMode::Manual, 6, false) == 5 &&
               adjust(BrightnessMode::Manual, 5, false) == 5 &&
               manualLevel(25) == 64 && manualLevel(100) == 255 &&
               manualPercent(0) == 5 && manualPercent(64) == 25 &&
               adjust(BrightnessMode::Automatic, 100, false) == 90 &&
               adjust(BrightnessMode::Automatic, 29, false) == 20 &&
               adjust(BrightnessMode::Automatic, 198, true) == 200 &&
               correctedLevel(64, 100) == 64 && correctedLevel(64, 150) == 96 &&
               correctedLevel(200, 200) == 255;
    }

    inline bool correctionGrid()
    {
        constexpr auto mode = BrightnessMode::Automatic;
        constexpr uint8_t cases[][3] = {
            {20, 30, 20}, {25, 30, 20}, {30, 40, 20}, {95, 100, 90},
            {100, 110, 90}, {105, 110, 100}, {195, 200, 190}, {200, 200, 190}
        };
        for (const auto& row : cases)
        {
            for (const auto gesture : {ButtonAction::ShortPress, ButtonAction::Repeat})
            {
                if (inputAction({ButtonId::Plus, gesture}, false) != InputAction::MoreBrightness ||
                    inputAction({ButtonId::Minus, gesture}, false) != InputAction::LessBrightness ||
                    BrightnessAdjustment::adjust(mode, row[0], true) != row[1] ||
                    BrightnessAdjustment::adjust(mode, row[0], false) != row[2])
                    return false;
            }
        }

        uint8_t fromMinimum = AutomaticCorrection::Minimum;
        uint8_t fromMaximum = AutomaticCorrection::Maximum;
        for (int i = AutomaticCorrection::Minimum; i < AutomaticCorrection::Default; i += AutomaticCorrection::Step)
            fromMinimum = BrightnessAdjustment::adjust(mode, fromMinimum, true);
        for (int i = AutomaticCorrection::Maximum; i > AutomaticCorrection::Default; i -= AutomaticCorrection::Step)
            fromMaximum = BrightnessAdjustment::adjust(mode, fromMaximum, false);
        return fromMinimum == AutomaticCorrection::Default && fromMaximum == AutomaticCorrection::Default;
    }

    inline bool gestures()
    {
        ButtonState plus;
        plus.reset(false, 0);
        ButtonAction action{};
        plus.update(true, 0, true, action);
        if (!plus.update(true, 30, true, action) ||
            inputAction({ButtonId::Plus, action}, false) != InputAction::None)
            return false;
        if (!plus.update(true, 530, true, action) ||
            inputAction({ButtonId::Plus, action}, false) != InputAction::MoreBrightness ||
            inputAction({ButtonId::Plus, action}, true) != InputAction::None ||
            !plus.update(true, 680, true, action))
            return false;
        plus.update(false, 700, true, action);
        if (plus.update(false, 730, true, action))
            return false;
        plus.update(true, 800, true, action);
        plus.update(true, 830, true, action);
        plus.update(false, 850, true, action);
        return plus.update(false, 880, true, action) &&
               inputAction({ButtonId::Minus, action}, false) == InputAction::LessBrightness &&
               inputAction({ButtonId::Select, ButtonAction::ShortPress}, false) == InputAction::AdvanceView &&
               inputAction({ButtonId::Select, ButtonAction::LongPress}, true) == InputAction::ToggleSettings &&
               inputAction({ButtonId::Set, ButtonAction::Pressed}, false) == InputAction::DismissOverlay &&
               inputAction({ButtonId::Aux, ButtonAction::Pressed}, false) == InputAction::None;
    }

    inline bool unassignedAuxGestures()
    {
        ButtonState aux;
        ButtonAction action{};
        aux.reset(false, 0);
        aux.update(true, 0, false, action);

        if (!aux.update(true, 30, false, action) ||
            inputAction({ButtonId::Aux, action}, false) != InputAction::None ||
            aux.update(true, 3029, false, action) ||
            !aux.update(true, 3030, false, action) ||
            action != ButtonAction::LongPress ||
            aux.update(true, 4000, false, action))
            return false;

        // A button held at boot still needs a fresh press after release.
        aux.reset(true, 0);
        if (aux.update(true, 4000, false, action))
            return false;
        aux.update(false, 4010, false, action);
        if (aux.update(false, 4040, false, action))
            return false;

        for (const auto gesture : {ButtonAction::Pressed, ButtonAction::ShortPress,
                                   ButtonAction::LongPress, ButtonAction::Repeat})
        {
            const ButtonEvent event{ButtonId::Aux, gesture};
            if (inputAction(event, false) != InputAction::None ||
                inputAction(event, true) != InputAction::None ||
                inputAction(event, true, true) != InputAction::None ||
                inputAction(event, true, false, true) != InputAction::None)
                return false;
        }
        return true;
    }

    inline bool persistence()
    {
        BrightnessSaveState state;
        state.change(true, 30, 0);
        state.change(true, 35, 100);
        if (state.ready(99).manualPercent || state.ready(5099).manualPercent)
            return false;

        const auto first = state.ready(5100);
        if (first.manualPercent != 35 || first.automaticCorrectionPercent != 0)
            return false;

        state.finish(first.generation, false, 5100);
        if (state.ready(10099).manualPercent || state.ready(10100).manualPercent != 35)
            return false;

        state.change(false, 110, 10200);
        state.finish(first.generation, true, 10300);
        const auto second = state.ready(15200);
        if (second.manualPercent != 35 || second.automaticCorrectionPercent != 110)
            return false;
        state.finish(second.generation, true, 15201);
        if (state.ready(15300).manualPercent || state.ready(15300).automaticCorrectionPercent)
            return false;

        state.change(true, 40, UINT64_MAX - 1000);
        return !state.ready(3998).manualPercent && state.ready(3999).manualPercent == 40;
    }

    inline bool overlay()
    {
        FrameBuffer buffer;
        Graphics graphics(buffer);
        Font5x7 font;
        graphics.setFont(font);
        TemporaryOverlay overlay;
        BrightnessOverlayConfig config;
        config.appearance.foregroundBrightness = 128;
        config.appearance.backgroundColor = MatrixColors::Red;
        config.appearance.backgroundBrightness = 64;
        const ContentRun shortRuns[] = {
            {nullptr, MatrixColors::White, FontSymbols::Sun}, {"75%", MatrixColors::Green}
        };
        if (!overlay.show(graphics, shortRuns, 2, config.appearance, config.durationMs, 0))
            return false;
        overlay.render(graphics, 10);
        if (buffer.getPixel(0, 0) != MatrixColor(64, 0, 0, 0) ||
            overlay.expired(3009) || !overlay.expired(3010))
            return false;
        bool green = false;
        for (size_t i = 0; i < FrameBuffer::PixelCount; ++i)
            green |= buffer.data()[i] == MatrixColor(0, 128, 0, 0);
        if (!green || PowerLimiter{}.evaluate(buffer, 0).effectiveBrightness != 0 ||
            overlay.dismiss(3010) != 3010 || overlay.active())
            return false;

        config.appearance.presentation.scrollSpeed = 1;
        config.appearance.presentation.scrollStartDelayMs = 700;
        config.appearance.presentation.scrollEndDelayMs = 900;
        for (const char* percent : {"100%", "200%"})
        {
            const ContentRun longRuns[] = {
                {nullptr, MatrixColors::White, FontSymbols::Sun}, {percent, MatrixColors::Green}
            };
            const int32_t overflow = graphics.measureContent(longRuns, 2) - FrameBuffer::Width;
            if (overflow <= 0 || !overlay.show(graphics, longRuns, 2, config.appearance, 100, 4000))
                return false;
            overlay.render(graphics, 4010);
            const uint64_t endpoint = 4010 + 700 + overflow * 1000;
            const uint64_t expiry = endpoint + 900;
            if (overlay.expired(expiry))
                return false;
            overlay.render(graphics, endpoint);
            if (buffer.getPixel(FrameBuffer::Width - 1, 2) != MatrixColor(0, 128, 0, 0) ||
                overlay.expired(expiry - 1) || !overlay.expired(expiry))
                return false;
            if (!overlay.show(graphics, longRuns, 2, config.appearance, 100, expiry))
                return false;
            overlay.render(graphics, expiry);
            if (overlay.expired(expiry + 100) || overlay.dismiss(expiry + 101) != expiry + 101 - 4000)
                return false;
        }
        return true;
    }

    inline bool run()
    {
        return values() && correctionGrid() && gestures() && unassignedAuxGestures() && persistence() && overlay();
    }
}
