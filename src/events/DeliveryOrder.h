#pragma once

#include <cstdint>

// Internal scheduler FIFO order. The caller provides synchronization.
class DeliveryOrder
{
public:
    static constexpr uint8_t Capacity = 72;
    static constexpr uint8_t InvalidIdentifier = 0xFF;

    DeliveryOrder() = default;
    DeliveryOrder(const DeliveryOrder&) = delete;
    DeliveryOrder& operator=(const DeliveryOrder&) = delete;

    // Identifiers 0–63 designate queue slots and 64–71 designate responses.
    bool append(uint8_t identifier);
    bool remove(uint8_t identifier);
    bool contains(uint8_t identifier) const;
    uint8_t at(uint8_t position) const;
    uint8_t count() const { return _count; }

private:
    uint8_t find(uint8_t identifier) const;

    uint8_t _order[Capacity]{};
    uint8_t _count = 0;
};
