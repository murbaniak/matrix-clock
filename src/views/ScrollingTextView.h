#pragma once

#include "View.h"
#include "../config/ScrollingTextViewConfig.h"

class ScrollingTextView : public View
{
public:
    ScrollingTextView() = default;

    void configure(
        const ScrollingTextViewConfig& config, uint64_t nowMs = 0
    );

    const char* name() const override;

    void render(
        Graphics& graphics,
        uint64_t nowMs
    ) override;

protected:
    const ViewDurationConfig& durationConfig() const override { return _config.duration; }
    const ViewAppearanceConfig* appearance() const override { return &_config.appearance; }

private:
    ScrollingTextViewConfig _config{};

};

