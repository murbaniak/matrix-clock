#pragma once

#include "Event.h"

class EventListener
{
public:
    virtual ~EventListener() = default;

    virtual void onEvent(const Event& event) = 0;
};

class NotificationContext;
class RequestContext;
class ResponseContext;

class SchedulerEventListener
{
public:
    virtual ~SchedulerEventListener() = default;

    virtual void onNotification(const NotificationContext&) {}
    virtual void onRequest(RequestContext&) {}
    virtual void onResponse(ResponseContext&) {}
};
