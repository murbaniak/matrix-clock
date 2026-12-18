#pragma once

#include <cstring>
#include "ConfigurationLimits.h"
#include "ViewAppearanceConfig.h"
#include "ViewDurationConfig.h"
#include "ViewMode.h"

struct CopyrightViewConfig
{
    CopyrightViewConfig() { resetText(); }

    void resetText()
    {
        constexpr auto& message = "MATRIX CLOCK | \xC2\xA9 2026 Maciej Urbaniak";
        static_assert(sizeof(message) <= sizeof(text));
        std::memset(text, 0, sizeof(text));
        std::memcpy(text, message, sizeof(message));
    }

    char text[ConfigurationLimits::MaxTextLength + 1];
    NormalViewAppearanceConfig appearance{MatrixColors::White, MatrixColors::Black};
    ViewMode mode = ViewMode::Manual;
    ViewDurationConfig duration{ViewDurationPolicy::Extended};
};
