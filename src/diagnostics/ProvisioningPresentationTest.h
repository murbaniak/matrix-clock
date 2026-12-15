#pragma once

#include "../graphics/Font5x7.h"
#include "../views/ProvisioningView.h"

struct ProvisioningPresentationTest
{
    static bool run()
    {
        using Phase = WiFiService::Provisioning;
        WiFiService wifi;
        ProvisioningView view(wifi);
        FrameBuffer buffer;
        Font5x7 font(true);
        Graphics graphics(buffer);
        graphics.setFont(font);

        const auto frame = [&](uint64_t now) {
            buffer.clear(MatrixColors::Black);
            view.renderFrame(graphics, now);
        };
        const auto connected = [&] {
            wifi._verifiedAddress = 0xc0a80164;
            ++wifi._provisioningSuccessId;
            wifi._provisioning = Phase::Succeeded;
        };

        // The whole verification may finish before the display renders once.
        wifi._provisioning = Phase::Verifying;
        connected();
        if (wifi.provisioningVisible() || !view.visible())
            return false;
        view.onEnter(0);
        frame(10000);
        if (!view.visible() || view.presentationComplete())
            return false;

        // Wait for the full word and address to reach the last visible column.
        const ContentRun message{"CONNECTED   192.168.1.100", MatrixColors::White};
        const auto travel = (1000 * (graphics.measureContent(&message, 1) - FrameBuffer::Width) + 23) / 24;
        const uint64_t endpoint = 10000 + 450 + travel;
        frame(endpoint - 1);
        if (!view.visible())
            return false;
        frame(endpoint);
        bool lastColumnLit = false;
        for (int y = 0; y < FrameBuffer::Height; ++y)
            lastColumnLit |= buffer.getPixel(FrameBuffer::Width - 1, y) != MatrixColors::Black;
        frame(endpoint + 449);
        if (!lastColumnLit || !view.visible())
            return false;
        frame(endpoint + 450);
        if (view.visible())
            return false;
        wifi._stationFeedback = true;
        if (view.visible())
            return false;

        // A later station change can interrupt old feedback. A slow attempt
        // stays eligible, and its success outlives the station feedback timer.
        wifi._stationMode = true;
        wifi._stationFeedback = true;
        wifi._provisioning = Phase::Verifying;
        if (!view.visible())
            return false;
        view.onEnter(20000);
        frame(20000);
        frame(35000);
        if (!view.visible())
            return false;
        connected();
        wifi._stationFeedback = false;
        if (!view.visible())
            return false;
        frame(35001);
        if (!view.visible())
            return false;
        wifi._verifiedAddress = 0;
        if (view.visible())
            return false;

        wifi._stationMode = false;
        wifi._provisioning = Phase::Requested;
        return view.visible();
    }
};
