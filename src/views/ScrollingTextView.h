#pragma once

#include "View.h"
#include "../config/ScrollingTextViewConfig.h"

class ScrollingTextView : public View
{
public:
    ScrollingTextView() = default;

    void configure(
        const ScrollingTextViewConfig& config
    );

    const char* name() const override;

    void onEnter(uint64_t nowMs) override;

    void render(
        Graphics& graphics,
        uint64_t nowMs
    ) override;

private:
    ScrollingTextViewConfig _config{};

    uint64_t _startMs = 0;
};

