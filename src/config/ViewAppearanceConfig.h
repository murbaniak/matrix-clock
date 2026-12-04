#pragma once

#include <cstdint>
#include "ContentPresentationConfig.h"
#include "../graphics/MatrixColor.h"

struct ViewAppearanceConfig
{
    MatrixColor foregroundColor = MatrixColors::White;
    MatrixColor backgroundColor = MatrixColors::Black;
    uint8_t foregroundBrightness = 255;
    uint8_t backgroundBrightness = 0;
    ContentPresentationConfig presentation;
};
