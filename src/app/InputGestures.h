#pragma once

#include "InputAction.h"

class InputGestures
{
public:
    struct Result
    {
        ButtonStateData events[2]{};
        bool toggleDisplayOnly[2]{};
        uint8_t count = 0;

        void append(const ButtonStateData& event, bool restricted = false)
        {
            events[count] = event;
            toggleDisplayOnly[count++] = restricted;
        }
    };

    bool tracks(ButtonId id) const
    {
        const auto index = static_cast<uint8_t>(id);
        return index < ButtonCount && _gestures[index].route != Route::None;
    }

    bool accepts(const ButtonStateData& button, uint64_t generation, bool consumePress, bool wakeOnly = false)
    {
        const auto index = static_cast<uint8_t>(button.id);
        if (index >= ButtonCount)
            return false;

        auto& gesture = _gestures[index];
        if (button.action == ButtonAction::Pressed)
        {
            if (button.id == ButtonId::Aux)
                _auxPressGeneration = button.auxGeneration;
            gesture.generation = generation;
            gesture.route = pressRoute(consumePress, wakeOnly);
            return !wakeOnly;
        }

        if (button.id == ButtonId::Aux && button.auxGeneration != _auxPressGeneration)
            return false;

        const bool accepted = gesture.route == Route::Actionable &&
            gesture.generation == generation;
        if (button.action != ButtonAction::Repeat)
            gesture.route = Route::None;
        return accepted;
    }

    void setDoublePressEnabled(ButtonId id, bool enabled)
    {
        const auto index = static_cast<uint8_t>(id);
        if (index < ButtonCount && _gestures[index].doublePressEnabled != enabled)
        {
            _gestures[index] = {};
            _gestures[index].doublePressEnabled = enabled;
        }
    }

    void invalidate(ButtonId id)
    {
        const auto index = static_cast<uint8_t>(id);
        if (index < ButtonCount)
            clear(_gestures[index]);
    }

    void invalidate()
    {
        for (auto& gesture : _gestures)
            clear(gesture);
    }

    // Call after processing queued samples through nowMs.
    Result expire(ButtonId id, uint32_t nowMs, uint64_t generation)
    {
        Result result;
        const auto index = static_cast<uint8_t>(id);
        if (index < ButtonCount)
            expire(_gestures[index], nowMs, generation, result);
        return result;
    }

    Result recognize(const ButtonStateData& button, uint64_t generation, bool consumePress,
                     bool wakeOnly = false, bool toggleDisplayOnly = false)
    {
        Result result;
        const auto index = static_cast<uint8_t>(button.id);
        if (index >= ButtonCount)
            return result;

        auto& gesture = _gestures[index];
        const bool aux = button.id == ButtonId::Aux;
        expire(gesture, button.sampleTimeMs, generation, result);
        if (button.action == ButtonAction::Pressed)
        {
            const Route route = pressRoute(consumePress, wakeOnly);
            const bool actionable = route == Route::Actionable;
            if (gesture.hasPending)
            {
                const bool consecutive = button.pressId == gesture.pending.pressId + uint32_t{1};
                const bool compatible = !aux || (button.auxGeneration == gesture.pending.auxGeneration &&
                                                 toggleDisplayOnly == gesture.pendingToggleDisplayOnly);
                if (gesture.reserved || (actionable && (!consecutive || !compatible)))
                    releasePending(gesture, result);
            }

            gesture.reserved = gesture.hasPending && actionable;
            if (aux)
                _auxPressGeneration = button.auxGeneration;
            gesture.pressId = button.pressId;
            gesture.pressSampleMs = button.sampleTimeMs;
            gesture.generation = generation;
            gesture.route = actionable && aux && toggleDisplayOnly ? Route::ToggleDisplayOnly : route;
            if (!wakeOnly)
                result.append(button, gesture.route == Route::ToggleDisplayOnly);
            return result;
        }

        if (gesture.route == Route::None || gesture.pressId != button.pressId ||
            (aux && button.auxGeneration != _auxPressGeneration) ||
            button.action == ButtonAction::DoublePress)
            return result;

        const bool restricted = gesture.route == Route::ToggleDisplayOnly;
        const bool actionable = gesture.route == Route::Actionable || restricted;
        if (button.action != ButtonAction::Repeat)
            gesture.route = Route::None;
        if (!actionable)
            return result;

        if (gesture.reserved)
        {
            if (button.action == ButtonAction::ShortPress)
            {
                gesture.hasPending = gesture.reserved = false;
                result.append({button.id, ButtonAction::DoublePress, button.sampleTimeMs, button.pressId,
                               aux ? _auxPressGeneration : 0}, restricted);
                return result;
            }
            releasePending(gesture, result);
        }

        if (gesture.doublePressEnabled && button.action == ButtonAction::ShortPress)
        {
            gesture.pending = button;
            gesture.pendingToggleDisplayOnly = restricted;
            gesture.hasPending = true;
        }
        else
            result.append(button, restricted);
        return result;
    }

private:
    static constexpr uint8_t ButtonCount = static_cast<uint8_t>(ButtonId::Aux) + 1;
    static constexpr uint32_t PairWindowMs = 350;
    // Allow the 3000 ms hold threshold plus sampling and debounce margin.
    static constexpr uint32_t ReservationTimeoutMs = 3250;
    enum class Route : uint8_t { None, Suppressed, Actionable, ToggleDisplayOnly };

    static Route pressRoute(bool consumePress, bool wakeOnly)
    {
        return consumePress || wakeOnly ? Route::Suppressed : Route::Actionable;
    }

    struct Gesture
    {
        uint64_t generation = 0;
        Route route = Route::None;
        uint32_t pressId = 0;
        uint32_t pressSampleMs = 0;
        ButtonStateData pending{};
        bool doublePressEnabled = false;
        bool hasPending = false;
        bool reserved = false;
        bool pendingToggleDisplayOnly = false;
    };

    static void clear(Gesture& gesture)
    {
        const bool enabled = gesture.doublePressEnabled;
        gesture = {};
        gesture.doublePressEnabled = enabled;
    }

    static void releasePending(Gesture& gesture, Result& result)
    {
        result.append(gesture.pending, gesture.pendingToggleDisplayOnly);
        gesture.hasPending = gesture.reserved = false;
    }

    static void expire(Gesture& gesture, uint32_t nowMs, uint64_t generation, Result& result)
    {
        if (gesture.generation != generation)
        {
            clear(gesture);
            return;
        }

        if (gesture.reserved && elapsedPast(nowMs, gesture.pressSampleMs, ReservationTimeoutMs))
            releasePending(gesture, result);

        if (gesture.hasPending && !gesture.reserved &&
            elapsedPast(nowMs, gesture.pending.sampleTimeMs, PairWindowMs))
            releasePending(gesture, result);
    }

    static bool elapsedPast(uint32_t nowMs, uint32_t sampleMs, uint32_t limitMs)
    {
        const uint32_t elapsed = nowMs - sampleMs;
        return elapsed > limitMs && elapsed < (uint32_t{1} << 31);
    }

    Gesture _gestures[ButtonCount]{};
    uint32_t _auxPressGeneration = 0;
};
