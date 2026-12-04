#pragma once

#include "../graphics/MatrixColor.h"

namespace ConfigurationColor
{
    using Text = char[10];

    bool parse(const char* text, MatrixColor& color);
    void format(const MatrixColor& color, Text& text);
}
