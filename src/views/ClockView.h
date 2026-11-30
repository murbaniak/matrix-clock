
#pragma once

#include "View.h"

class ClockView : public View
{
public:
    ClockView(
        uint8_t initialHour,
        uint8_t initialMinute,
        const MatrixColor& color
    );

    const char* name() const override;

    void render(
        Graphics& graphics,
        uint64_t nowMs
    ) override;

private:
    uint32_t _initialSeconds;
    MatrixColor _color;
};
