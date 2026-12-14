#pragma once

#include "../graphics/FrameBuffer.h"

class BackgroundRenderer
{
public:
    static void render(FrameBuffer& buffer, MatrixColor color) { buffer.clear(color); }
};
