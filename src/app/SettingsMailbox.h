#pragma once

#include <freertos/FreeRTOS.h>
#include "../config/SettingsTransaction.h"

class SettingsMailbox
{
public:
    bool submit(const SettingsRequest& request)
    {
        portENTER_CRITICAL(&_lock);
        const bool available = !_occupied;
        if (available)
        {
            _request = request;
            _occupied = true;
        }
        portEXIT_CRITICAL(&_lock);
        return available;
    }

    bool take(SettingsRequest& request)
    {
        portENTER_CRITICAL(&_lock);
        const bool available = _occupied;
        if (available)
        {
            request = _request;
            _occupied = false;
        }
        portEXIT_CRITICAL(&_lock);
        return available;
    }

private:
    portMUX_TYPE _lock = portMUX_INITIALIZER_UNLOCKED;
    SettingsRequest _request;
    bool _occupied = false;
};
