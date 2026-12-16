#include "ConfigurationPatchParser.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace
{
    struct RequestReader
    {
        const char* cursor;
        const char* end;

        int read() { return cursor == end ? -1 : static_cast<unsigned char>(*cursor++); }
        size_t readBytes(char* output, size_t size)
        {
            const size_t available = std::min(size, static_cast<size_t>(end - cursor));
            std::memcpy(output, cursor, available);
            cursor += available;
            return available;
        }
    };

    bool whitespace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

    bool strictJsonTokens(const char* cursor, const char* end, size_t& members)
    {
        // ArduinoJson accepts some JavaScript extensions. Restrict token
        // spelling here and leave structure and decoding to ArduinoJson.
        const auto digit = [](char c) { return c >= '0' && c <= '9'; };
        char previous = 0;
        while (cursor != end)
        {
            const char c = *cursor++;
            if (whitespace(c))
                continue;
            if (c == '"')
            {
                bool closed = false;
                while (cursor != end)
                {
                    const char value = *cursor++;
                    if (value == '"')
                    {
                        closed = true;
                        break;
                    }
                    if (static_cast<unsigned char>(value) < 32)
                        return false;
                    if (value == 92)
                    {
                        if (cursor == end || !*cursor || !std::strchr("\"\\/bfnrtu", *cursor++))
                            return false;
                        if (cursor[-1] == 'u')
                        {
                            for (unsigned i = 0; i < 4; ++i)
                                if (cursor == end || !std::isxdigit(static_cast<unsigned char>(*cursor++)))
                                    return false;
                        }
                    }
                }
                if (!closed)
                    return false;
            }
            else if (c == '-' || digit(c))
            {
                const char* number = cursor - 1 + (c == '-');
                if (number == end || !digit(*number))
                    return false;
                cursor = number + 1;
                if (*number != '0')
                    while (cursor != end && digit(*cursor)) ++cursor;
                if (cursor != end && *cursor == '.')
                {
                    if (++cursor == end || !digit(*cursor))
                        return false;
                    while (cursor != end && digit(*cursor)) ++cursor;
                }
                if (cursor != end && (*cursor == 'e' || *cursor == 'E'))
                {
                    ++cursor;
                    if (cursor != end && (*cursor == '+' || *cursor == '-')) ++cursor;
                    if (cursor == end || !digit(*cursor))
                        return false;
                    while (cursor != end && digit(*cursor)) ++cursor;
                }
                if (cursor != end && !whitespace(*cursor) && !std::strchr(",]}", *cursor))
                    return false;
            }
            else if (const char* literal = c == 't' ? "rue" : c == 'f' ? "alse" : c == 'n' ? "ull" : nullptr)
            {
                const auto size = std::strlen(literal);
                if (static_cast<size_t>(end - cursor) < size || std::memcmp(cursor, literal, size))
                    return false;
                cursor += size;
            }
            else if ((c == ':' && previous != '"') ||
                     ((c == '}' || c == ']') && previous == ',') ||
                     !c || !std::strchr("{}[],:", c))
                return false;
            if (c == ':')
                ++members;
            previous = c;
        }
        return true;
    }
}

ConfigurationPatchParser::Result ConfigurationPatchParser::parse(
    const char* payload, size_t length, JsonDocument& document)
{
    if (length > MaxPayloadSize)
        return {Error::TooLarge, 0};
    if (!payload || !length)
        return {Error::IncompleteObject, 0};

    RequestReader reader{payload, payload + length};
    size_t members = 0;
    if (!strictJsonTokens(reader.cursor, reader.end, members))
        return {Error::MalformedJson, 0};

    const auto parsed = deserializeJson(document, reader, DeserializationOption::NestingLimit(12));
    if (parsed == DeserializationError::NoMemory)
        return {Error::NoMemory, 0};

    while (reader.cursor != reader.end && whitespace(*reader.cursor))
        ++reader.cursor;
    if (parsed || reader.cursor != reader.end || !document.is<JsonObject>())
        return {Error::IncompleteObject, 0};

    return {Error::Success, members};
}
