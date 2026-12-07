#pragma once

#include "../app/SettingsMailbox.h"
#include "../config/ConfigurationMailbox.h"
#include "../services/RestRuntimeCommand.h"

namespace RuntimeCommandTest
{
    inline bool run()
    {
        using Command = RestRuntimeCommand::Route;
        using Wait = ConfigurationMailbox::WaitResult;
        using Response = ConfigurationMailbox::Response;
        const auto valid = [](Command route, const char* body)
        {
            JsonDocument document;
            return !deserializeJson(document, body) &&
                RestRuntimeCommand::valid(route, document.as<JsonObjectConst>());
        };
        if (RestRuntimeCommand::route("/api/v1/display/navigation?source=ui") != Command::Navigation ||
            RestRuntimeCommand::route("/api/v1/system/restart?source=ui") != Command::Restart ||
            RestRuntimeCommand::route("/api/v1/system/factory-reset?source=ui") != Command::FactoryReset ||
            RestRuntimeCommand::route("/api/v1/system/restart-other?source=ui") != Command::None ||
            !RestRequestPath::matches("/api/v1/system/password?source=ui", "/api/v1/system/password") ||
            !valid(Command::Navigation, R"({"action":"next"})") ||
            valid(Command::Navigation, R"({"action":"previous"})") ||
            valid(Command::Navigation, R"({"action":"next","extra":true})") ||
            !valid(Command::Restart, R"({"confirm":"restart"})") ||
            valid(Command::Restart, R"({"confirm":"factory-reset"})") ||
            !valid(Command::FactoryReset, R"({"confirm":"factory-reset"})") ||
            valid(Command::FactoryReset, "{}") ||
            valid(Command::FactoryReset, R"({"confirm":true})"))
            return false;

        ConfigurationMailbox box;
        SettingsMailbox settings;
        auto request = ConfigurationMailbox::Request(new (std::nothrow) ConfigurationRequest);
        ConfigurationMailbox::Request reply;
        if (!request)
            return false;
        request->data.emplace<DisplayNavigation>();
        const auto navigation = box.submit(request);
        if (!navigation || box.claim() || !box.claim(true) || !box.complete() ||
            box.collect(navigation, reply) != Wait::Ready)
            return false;
        for (const auto operation : {SystemOperation::Restart, SystemOperation::FactoryReset})
        {
            reply->data.emplace<SystemOperation>(operation);
            const auto id = box.submit(reply);
            auto* owner = box.claim();
            if (!id || !owner || box.claim(true) || !settings.reserveSystemOperation() ||
                settings.submit(SettingsRequest{}) || settings.reserveSystemOperation())
                return false;
            box.suspend();
            owner->result = ConfigurationUpdateResult::Success;
            if (!box.complete() || box.takeResponse() != Response::Pending ||
                box.collect(id, reply) != Wait::Ready || box.takeResponse() != Response::Pending)
                return false;
            box.finishResponse(navigation, true);
            if (box.takeResponse() != Response::Pending || box.submit(reply))
                return false;
            const bool sent = operation == SystemOperation::Restart;
            box.finishResponse(id, sent);
            if (box.takeResponse() != (sent ? Response::Sent : Response::Failed))
                return false;
            box.resume();
            settings.releaseSystemOperation();
        }
        const auto abandoned = box.submit(reply);
        auto* owner = box.claim();
        if (!owner || box.collect(abandoned, reply, true) != Wait::OutcomeUnknown)
            return false;
        owner->result = ConfigurationUpdateResult::Success;
        return !box.complete() && box.takeResponse() == Response::Pending;
    }
}
