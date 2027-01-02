#pragma once

#include "../events/Event.h"
#include "../config/SettingsTransaction.h"

namespace AppEvents
{
    constexpr EventId SettingsUpdated = 6;

    inline Event createSettingsUpdated(const SettingsResult& result)
    {
        return Event::create(SettingsUpdated, {QueuePolicy::FIFO, RetentionPolicy::None}, result);
    }

    constexpr EventId ModalActivationRequested = 2;
    constexpr EventId ModalDismissalRequested = 3;

    struct ModalActivationPayload
    {
        char viewId[32]{};
    };

    struct ModalDismissalPayload
    {
        uint8_t reserved = 0;
    };

    constexpr EventPolicy ModalRequestPolicy
    {
        QueuePolicy::FIFO,
        RetentionPolicy::None
    };

    inline Event createModalActivationRequested(
        const ModalActivationPayload& payload)
    {
        return Event::create(
            ModalActivationRequested,
            ModalRequestPolicy,
            payload
        );
    }

    inline Event createModalDismissalRequested()
    {
        return Event::create(
            ModalDismissalRequested,
            ModalRequestPolicy,
            ModalDismissalPayload{}
        );
    }    
}
