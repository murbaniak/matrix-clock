#pragma once

#include "BrightnessConfig.h"
#include "DisplayPresenceConfig.h"
#include "DisplaySequenceConfig.h"
#include "ViewsConfig.h"

struct DisplayConfig
{
    BrightnessConfig brightness;

    DisplayPresenceConfig presence;

    DisplaySequenceConfig sequence;

    ViewsConfig views;
};