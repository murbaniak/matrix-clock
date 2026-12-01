#pragma once

#include "../graphics/MatrixColor.h"

struct TimeViewConfig
{
    MatrixColor color = MatrixColors::White;

    bool use24HourFormat = true;

    bool blinkColon = true;
};