#pragma once

#include "View.h"

class SettingsView : public View
{
public:
    const char* name() const override { return "Settings"; }
    void render(Graphics& graphics, uint64_t) override
    {
        const int16_t y = (FrameBuffer::Height - graphics.getFontHeight()) / 2;
        graphics.drawTextCentered(y, "SET", MatrixColors::White);
    }
};
