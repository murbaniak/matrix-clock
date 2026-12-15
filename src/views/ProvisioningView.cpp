#include "ProvisioningView.h"

#include "../graphics/Font5x7.h"
#include "../services/LocalAddress.h"
#include <cstdio>
#include <mbedtls/platform_util.h>

bool ProvisioningView::visible() const
{
    using Phase = WiFiService::Provisioning;
    if (_wifi.provisioning() != Phase::Succeeded)
        return _wifi.provisioningVisible();

    return _wifi.provisionedAddress() != 0 &&
           (_phase != Phase::Succeeded || _successId != _wifi.provisioningSuccessId() ||
            !presentationComplete());
}

void ProvisioningView::onEnter(uint64_t nowMs)
{
    View::onEnter(nowMs);
    _phase = WiFiService::Provisioning::Inactive;
    _phaseStartedMs = nowMs;
}

void ProvisioningView::render(Graphics& graphics, uint64_t nowMs)
{
    using Phase = WiFiService::Provisioning;
    const auto phase = _wifi.provisioning();
    const auto successId = _wifi.provisioningSuccessId();
    if (_phase != phase || _successId != successId)
    {
        _phase = phase;
        _successId = successId;
        _phaseStartedMs = nowMs;
        _scroller.activate(nowMs, phase == Phase::Succeeded);
    }

    ProvisioningAccess access{};
    char message[100]{};
    const char* text = "WIFI SETUP   SET TO CANCEL";
    if (_wifi.stationMode() && phase != Phase::Succeeded)
        text = phase == Phase::Inactive || phase == Phase::Failed ? "WI-FI CHANGE FAILED" : "CONNECTING TO WI-FI";
    else if (phase == Phase::Verifying || phase == Phase::Verified)
        text = "CONNECTING   SET TO CANCEL";
    else if (phase == Phase::Succeeded)
    {
        char address[16];
        formatLocalAddress(_wifi.provisionedAddress(), address, sizeof(address));
        std::snprintf(message, sizeof(message), "CONNECTED   %s", address);
        text = message;
    }
    else if (phase == Phase::Failed && nowMs - _phaseStartedMs < 3500)
        text = _wifi.candidateFailure() == WiFiService::CandidateFailure::Persistence ? "SAVE FAILED" : "TRY AGAIN";
    else if (_wifi.copyProvisioningAccess(access))
    {
        char address[16];
        formatLocalAddress(access.address, address, sizeof(address));
        std::snprintf(message, sizeof(message), "WIFI SETUP   SSID %s   PASSWORD %s   %s   SET TO CANCEL",
                      access.ssid, access.password, address);
        text = message;
    }

    static constexpr ContentPresentationConfig Instructions{
        ContentAlignment::Center, ContentOverflow::Scroll, ScrollMode::Loop, 24, 450, 0, 12
    };
    static constexpr ContentPresentationConfig Success{
        ContentAlignment::Center, ContentOverflow::Scroll, ScrollMode::Once, 24, 450, 450, 0
    };
    static const Font5x7 SetupFont(true);
    if (const auto* previous = graphics.getFont())
    {
        graphics.setFont(SetupFont);
        const ContentRun run{text, MatrixColors::White};
        graphics.drawContent(0, FrameBuffer::Width, (FrameBuffer::Height - graphics.getFontHeight()) / 2,
                             &run, 1, _scroller, phase == Phase::Succeeded ? Success : Instructions, nowMs);
        graphics.setFont(*previous);
    }
    mbedtls_platform_zeroize(message, sizeof(message));
    mbedtls_platform_zeroize(&access, sizeof(access));
}
