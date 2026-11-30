
#pragma once

#include "View.h"

class ScrollingTextView : public View
{
public:
    ScrollingTextView(
        const char* text,
        const MatrixColor& color,
        uint16_t pixelsPerSecond = 15
    );

    const char* name() const override;

    void onEnter(
        uint64_t nowMs
    ) override;

    void render(
        Graphics& graphics,
        uint64_t nowMs
    ) override;

private:
    const char* _text;
    MatrixColor _color;

    uint16_t _pixelsPerSecond;
    uint64_t _startMs;
};
