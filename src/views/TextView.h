#pragma once

#include "View.h"
#include "../config/TextViewConfig.h"

class TextView : public View
{
public:
    TextView() = default;

    void configure(
        const TextViewConfig& config, uint64_t nowMs = 0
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
    TextViewConfig _config{};

};

