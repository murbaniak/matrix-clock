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

protected:
    const ViewAppearanceConfig* appearance() const override { return &_config.appearance; }

private:
    ScrollingTextViewConfig _config{};

    uint64_t _startMs = 0;
};

