
#pragma once

#if defined(ENABLE_DIAGNOSTICS) && ENABLE_DIAGNOSTICS

class ViewRegistry;

class ConfigurationSerializerTest
{
public:
    static bool run(const ViewRegistry& registry);

private:
    ConfigurationSerializerTest() = delete;
};

#endif
