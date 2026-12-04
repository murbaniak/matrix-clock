#pragma once

#include <cstring>
#include "../config/ConfigurationColor.h"

namespace ConfigurationColorTest
{
    inline bool run()
    {
        constexpr struct
        {
            const char* name;
            const char* rgbw;
            const char* canonical;
        } cases[] = {
            {"black", "#00000000", "black"}, {"silver", "#C0C0C000", "silver"},
            {"gray", "#80808000", "gray"}, {"white", "#000000FF", "white"},
            {"maroon", "#80000000", "maroon"}, {"red", "#FF000000", "red"},
            {"purple", "#80008000", "purple"}, {"fuchsia", "#FF00FF00", "magenta"},
            {"green", "#00800000", "green"}, {"lime", "#00FF0000", "lime"},
            {"olive", "#80800000", "olive"}, {"yellow", "#FFFF0000", "yellow"},
            {"navy", "#00008000", "navy"}, {"blue", "#0000FF00", "blue"},
            {"teal", "#00808000", "teal"}, {"aqua", "#00FFFF00", "cyan"},
            {"orange", "#FFA50000", "orange"}, {"amber", "#FFBF0000", "amber"},
            {"cyan", "#00FFFF00", "cyan"}, {"magenta", "#FF00FF00", "magenta"},
            {"rgbwhite", "#FFFFFF00", "rgbwhite"}
        };
        for (const auto& entry : cases)
        {
            ConfigurationColor::Text uppercase;
            std::strcpy(uppercase, entry.name);
            for (char* c = uppercase; *c; ++c)
                *c = static_cast<char>(*c - ('a' - 'A'));

            MatrixColor expected, parsed, restored;
            ConfigurationColor::Text formatted;
            if (!ConfigurationColor::parse(entry.rgbw, expected) ||
                !ConfigurationColor::parse(entry.name, parsed) || parsed != expected ||
                !ConfigurationColor::parse(uppercase, parsed) || parsed != expected)
                return false;

            ConfigurationColor::format(parsed, formatted);
            if (std::strcmp(formatted, entry.canonical) != 0 ||
                !ConfigurationColor::parse(formatted, restored) || restored != expected)
                return false;
        }

        MatrixColor unnamed(0xAB, 0xCD, 0xEF, 0x12);
        ConfigurationColor::Text formatted;
        ConfigurationColor::format(unnamed, formatted);
        MatrixColor restored;
        return std::strcmp(formatted, "#ABCDEF12") == 0 &&
               ConfigurationColor::parse("#AbCdEf12", restored) && restored == unnamed &&
               ConfigurationColor::parse(formatted, restored) && restored == unnamed &&
               !ConfigurationColor::parse("notacolor", restored) &&
               !ConfigurationColor::parse("#FFFF00", restored) &&
               !ConfigurationColor::parse("#ABCDEF1Z", restored) &&
               !ConfigurationColor::parse(" white", restored) &&
               restored == unnamed;
    }
}
