#pragma once

#include "View.h"
#include "../config/TextViewConfig.h"

class TextView : public View
{
public:
    TextView();

    void configure(
        const TextViewConfig& config, uint64_t nowMs = 0
    );

    const char* name() const override;

    void render(
        Graphics& graphics,
        uint64_t nowMs
    ) override;

protected:
    enum class TextAccess : uint8_t { ReadWrite, ReadOnly };
    explicit TextView(TextAccess access);

    // Trusted typed configuration may replace text even in a read-only view.
    void applyConfiguration(const char (&text)[ConfigurationLimits::MaxTextLength + 1],
                            const NormalViewAppearanceConfig& appearance, ViewMode mode,
                            const ViewDurationConfig& duration, uint64_t nowMs);

    const ViewDurationConfig& durationConfig() const override { return _config.duration; }
    const ViewAppearanceConfig* appearance() const override { return &_config.appearance; }

private:
    TextViewConfig _config{};
    const TextAccess _textAccess;
};

