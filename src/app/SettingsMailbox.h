#pragma once

#include <freertos/FreeRTOS.h>
#include "../config/SettingsTransaction.h"

class SettingsMailbox
{
public:
    bool submit(const SettingsRequest& request)
    {
        portENTER_CRITICAL(&_lock);
        const bool available = !_occupied && !_systemBusy;
        if (available)
        {
            _request = request;
            _occupied = true;
            _systemBusy = request.operation != SystemOperation::None;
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

    void releaseSystemOperation()
    {
        portENTER_CRITICAL(&_lock);
        _systemBusy = false;
        portEXIT_CRITICAL(&_lock);
    }

    bool reserveSystemOperation()
    {
        portENTER_CRITICAL(&_lock);
        const bool available = !_occupied && !_systemBusy;
        if (available)
            _systemBusy = true;
        portEXIT_CRITICAL(&_lock);
        return available;
    }

    bool isSystemBusy() const
    {
        portENTER_CRITICAL(&_lock);
        const bool busy = _systemBusy;
        portEXIT_CRITICAL(&_lock);
        return busy;
    }

private:
    mutable portMUX_TYPE _lock = portMUX_INITIALIZER_UNLOCKED;
    SettingsRequest _request;
    bool _occupied = false;
    bool _systemBusy = false;
};
