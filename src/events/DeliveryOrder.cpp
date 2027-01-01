#include "DeliveryOrder.h"

bool DeliveryOrder::append(uint8_t identifier)
{
    if (identifier >= Capacity || _count == Capacity || contains(identifier))
    {
        return false;
    }

    _order[_count++] = identifier;
    return true;
}

bool DeliveryOrder::remove(uint8_t identifier)
{
    uint8_t position = find(identifier);
    if (position == InvalidIdentifier)
    {
        return false;
    }

    --_count;
    for (; position < _count; ++position)
    {
        _order[position] = _order[position + 1];
    }
    return true;
}

bool DeliveryOrder::contains(uint8_t identifier) const
{
    return find(identifier) != InvalidIdentifier;
}

uint8_t DeliveryOrder::at(uint8_t position) const
{
    return position < _count ? _order[position] : InvalidIdentifier;
}

uint8_t DeliveryOrder::find(uint8_t identifier) const
{
    if (identifier < Capacity)
    {
        for (uint8_t position = 0; position < _count; ++position)
        {
            if (_order[position] == identifier)
            {
                return position;
            }
        }
    }
    return InvalidIdentifier;
}
