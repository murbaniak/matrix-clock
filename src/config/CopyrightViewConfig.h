#pragma once

#include "ViewAppearanceConfig.h"
#include "ViewDurationConfig.h"
#include "ViewMode.h"

struct CopyrightViewConfig
{
    NormalViewAppearanceConfig appearance{MatrixColors::White, MatrixColors::Black};
    ViewMode mode = ViewMode::Manual;
    ViewDurationConfig duration{ViewDurationPolicy::Extended};
};
