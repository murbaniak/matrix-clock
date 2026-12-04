#pragma once

#include "../services/ButtonState.h"

namespace ButtonTest
{
    inline bool cancelledAndWrappedGestures()
    {
        ButtonState state;
        ButtonAction action;
        const auto start = UINT64_MAX - 100;
        state.reset(false, start);
        if (state.update(true, start, true, action) ||
            !state.update(true, start + 30, true, action) || action != ButtonAction::Pressed ||
            state.update(true, start + 31, true, action) ||
            state.update(true, start + 529, true, action) ||
            !state.update(true, start + 530, true, action) || action != ButtonAction::Repeat)
            return false;

        state.reset(false, 0);
        if (state.update(true, 0, false, action) ||
            !state.update(true, 30, false, action) || action != ButtonAction::Pressed)
            return false;
        state.cancelGesture();
        if (state.update(true, 3030, false, action) ||
            state.update(false, 3040, false, action) ||
            state.update(false, 3070, false, action))
            return false;
        return !state.update(true, 3080, false, action) &&
               state.update(true, 3110, false, action) && action == ButtonAction::Pressed &&
               !state.update(false, 3120, false, action) &&
               state.update(false, 3150, false, action) && action == ButtonAction::ShortPress;
    }

    inline bool run()
    {
        ButtonState select;
        ButtonState plus;
        ButtonAction action;
        select.reset(true, 0);
        plus.reset(false, 0);

        // A button held at boot stays silent through release.
        if (select.update(true, 4000, false, action) ||
            select.update(false, 4010, false, action) ||
            select.update(false, 4040, false, action))
            return false;

        // Interleaved inputs debounce independently and discard contact bounce.
        if (select.update(true, 4050, false, action) ||
            plus.update(true, 4060, true, action) ||
            select.update(false, 4070, false, action) ||
            select.update(true, 4080, false, action) ||
            !plus.update(true, 4090, true, action) || action != ButtonAction::Pressed ||
            !select.update(true, 4110, false, action) || action != ButtonAction::Pressed)
            return false;

        if (plus.update(true, 4589, true, action) ||
            !plus.update(true, 4590, true, action) || action != ButtonAction::Repeat ||
            plus.update(true, 4739, true, action) ||
            !plus.update(true, 4740, true, action) || action != ButtonAction::Repeat ||
            !plus.update(true, 7100, true, action) || action != ButtonAction::Repeat ||
            plus.update(true, 7110, true, action) ||
            plus.update(false, 7120, true, action) ||
            plus.update(false, 7150, true, action))
            return false;

        if (select.update(true, 7109, false, action) ||
            !select.update(true, 7110, false, action) || action != ButtonAction::LongPress ||
            select.update(true, 7300, false, action) ||
            select.update(false, 7310, false, action) ||
            select.update(false, 7340, false, action))
            return false;

        return cancelledAndWrappedGestures() &&
            !plus.update(true, 7400, true, action) &&
            plus.update(true, 7430, true, action) && action == ButtonAction::Pressed &&
            !plus.update(false, 7490, true, action) &&
            !plus.update(false, 7519, true, action) &&
            plus.update(false, 7520, true, action) && action == ButtonAction::ShortPress;
    }
}
