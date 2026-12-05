#pragma once

#include <cstdint>

// Read-only LD2410C basic and engineering report parser.
class Ld2410Parser
{
public:
    void reset()
    {
        _header = 0;
        _reading = false;
    }

    bool feed(uint8_t byte, uint8_t& targets)
    {
        _header = (_header << 8) | byte;
        // A report header also recovers from a truncated preceding report.
        if (_header == 0xF4F3F2F1)
        {
            _reading = true;
            _size = 0;
            _length = 0;
            return false;
        }
        if (!_reading)
            return false;

        _frame[_size++] = byte;
        if (_size == 2)
        {
            _length = _frame[0];
            if (_frame[1] || (_length != 13 && _length != 35))
                _reading = false;
        }
        if (_size < _length + 6 || !_reading)
            return false;

        _reading = false;
        const auto* data = _frame + 2;
        const auto* tail = data + _length;
        if (data[0] != (_length == 13 ? 0x02 : 0x01) || data[1] != 0xAA || data[2] > 3 ||
            tail[-2] != 0x55 || tail[-1] != 0 || tail[0] != 0xF8 || tail[1] != 0xF7 ||
            tail[2] != 0xF6 || tail[3] != 0xF5)
            return false;

        targets = data[2];
        return true;
    }

private:
    uint32_t _header = 0;
    uint8_t _frame[41]{};
    uint8_t _size = 0;
    uint8_t _length = 0;
    bool _reading = false;
};
