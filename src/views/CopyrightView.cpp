#include "CopyrightView.h"

namespace
{
    constexpr char CopyrightText[] = "MATRIX CLOCK | \xC2\xA9 2026 Maciej Urbaniak";
}

CopyrightView::CopyrightView() : TextView(CopyrightText)
{
}

void CopyrightView::configure(const CopyrightViewConfig& config, uint64_t nowMs)
{
    configureAppearance(config.appearance, nowMs);
    _duration = config.duration;
}

const char* CopyrightView::name() const
{
    return "Copyright";
}
