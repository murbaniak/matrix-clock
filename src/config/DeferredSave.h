#pragma once

#include <cstdint>

constexpr uint64_t ConfigurationSaveDelayMs = 5000;

class DeferredSave
{
public:
    void schedule(uint64_t nowMs) { _since = nowMs; _pending = true; }
    void clear() { _pending = false; }
    bool pending() const { return _pending; }
    bool ready(uint64_t nowMs) const
    {
        const uint64_t elapsed = nowMs - _since;
        return _pending && elapsed >= ConfigurationSaveDelayMs && elapsed < (uint64_t{1} << 63);
    }

private:
    uint64_t _since = 0;
    bool _pending = false;
};
