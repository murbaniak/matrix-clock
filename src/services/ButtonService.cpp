#include "ButtonService.h"

#include <Arduino.h>
#include <esp_timer.h>

#include "BoardConfig.h"
#include "ButtonState.h"
#include "../app/AppEvents.h"
#include "../config/ConfigurationManager.h"
#include "../events/EventQueue.h"

namespace
{
    using namespace BoardConfig;

    constexpr struct
    {
        uint8_t pin;
        ButtonId id;
        bool autoRepeat;
        const char* name;
    } Buttons[] = {
        {BUTTON_SELECT, ButtonId::Select, false, "SELECT"},
        {BUTTON_PLUS, ButtonId::Plus, true, "PLUS"},
        {BUTTON_MINUS, ButtonId::Minus, true, "MINUS"},
        {BUTTON_SET, ButtonId::Set, false, "SET"},
        {BUTTON_AUX, ButtonId::Aux, false, "AUX"}
    };

    constexpr size_t ButtonCount = sizeof(Buttons) / sizeof(Buttons[0]);
    static_assert(sizeof(ButtonEvent) <= Event::MaxPayloadSize);

    uint64_t monotonicMs()
    {
        return esp_timer_get_time() / 1000ULL;
    }

    const char* actionName(ButtonAction action)
    {
        switch (action)
        {
            case ButtonAction::Pressed: return "Pressed";
            case ButtonAction::ShortPress: return "ShortPress";
            case ButtonAction::LongPress: return "LongPress";
            case ButtonAction::Repeat: return "Repeat";
            case ButtonAction::DoublePress: return "DoublePress";
        }
        return "";
    }
}

bool ButtonService::begin()
{
    if (_task)
        return true;

    for (const auto& button : Buttons)
        pinMode(button.pin, INPUT_PULLUP);

    return xTaskCreatePinnedToCore(taskEntry, "buttons", 4096, this, 1, &_task, 0) == pdPASS;
}

bool ButtonService::publicationWatermark(uint32_t& cutoffMs) const
{
    if (!_publicationWatermarkValid.load(std::memory_order_acquire))
        return false;

    cutoffMs = _publicationWatermark.load(std::memory_order_acquire);
    return true;
}

void ButtonService::taskEntry(void* context)
{
    static_cast<ButtonService*>(context)->run();
}

void ButtonService::run()
{
    ButtonState states[ButtonCount];
    uint32_t pressIds[ButtonCount]{};
    uint32_t auxGeneration = 0;
    const uint64_t initialTime = monotonicMs();
    for (size_t i = 0; i < ButtonCount; ++i)
        states[i].reset(digitalRead(Buttons[i].pin) == LOW, initialTime);

    TickType_t wakeTime = xTaskGetTickCount();
    for (;;)
    {
        vTaskDelayUntil(&wakeTime, pdMS_TO_TICKS(10));
        const uint64_t now = monotonicMs();
        for (size_t i = 0; i < ButtonCount; ++i)
        {
            const auto& button = Buttons[i];
            ButtonAction action;
            if (!states[i].update(digitalRead(button.pin) == LOW, now, button.autoRepeat, action))
                continue;

            const bool aux = button.id == ButtonId::Aux;
            if (action == ButtonAction::Pressed)
            {
                ++pressIds[i];
                if (aux)
                    auxGeneration = _configurationManager.auxGeneration();
            }

            const auto result = _queue.publish(AppEvents::createButtonInput(
                {button.id, action, static_cast<uint32_t>(now), pressIds[i], aux ? auxGeneration : 0}));
            if (action == ButtonAction::Pressed && result != PublishResult::Enqueued)
                states[i].cancelGesture();

            char line[48];
            const int length = snprintf(line, sizeof(line), "[BUTTON] %s %s%s\r\n",
                button.name, actionName(action), result == PublishResult::Enqueued ? "" : " (dropped)");
            if (length > 0 && length < static_cast<int>(sizeof(line)) &&
                Serial.availableForWrite() >= length)
            {
                Serial.write(reinterpret_cast<const uint8_t*>(line), length);
            }
        }

        // A catch-up iteration can share this millisecond, so close only earlier samples.
        _publicationWatermark.store(static_cast<uint32_t>(now) - uint32_t{1},
                                    std::memory_order_release);
        _publicationWatermarkValid.store(1, std::memory_order_release);
    }
}
