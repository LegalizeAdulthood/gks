#pragma once

#include <gks/character_terminal.h>

namespace gks
{
class TekGin
{
public:
    void begin(GFunction function, const Gpoint &scale, std::string &output,
        bool cursorValuator = true)
    {
        active = usesCursor(function) || (cursorValuator && function == GFN_REQUEST_VALUATOR);
        stroke = function == GFN_REQUEST_STROKE;
        trigger = false;
        separatorExpected = false;
        coordinateScale = scale;
        if (active)
        {
            output.append("\x1b\x1a");
        }
    }

    std::optional<InputEvent> decode(std::string &bytes, std::string &output)
    {
        if (!active)
        {
            return decodeTerminalKey(bytes);
        }
        if (trigger)
        {
            trigger = false;
            return InputEvent{InputEventKind::Trigger, {}};
        }
        if (separatorExpected)
        {
            const std::size_t first = bytes.find_first_not_of("\r\n\x04");
            bytes.erase(0, first);
            separatorExpected = bytes.empty();
        }
        if (bytes.empty())
        {
            return std::nullopt;
        }
        if (bytes.front() == '\x03' || bytes.front() == '\x1b')
        {
            return decodeTerminalKey(bytes);
        }
        if (bytes.size() < 5)
        {
            return std::nullopt;
        }
        for (std::size_t i = 1; i < 5; ++i)
        {
            if (bytes[i] < 0x20 || bytes[i] > 0x3f)
            {
                return InputEvent{InputEventKind::Failed, {}};
            }
        }
        const Gpoint position{
            static_cast<Gfloat>(address(bytes[1], bytes[2])) * coordinateScale.x,
            static_cast<Gfloat>(address(bytes[3], bytes[4])) * coordinateScale.y};
        trigger = !stroke || bytes.front() == '\r';
        bytes.erase(0, 5);
        if (!trigger)
        {
            separatorExpected = true;
            output.append("\x1b\x1a");
        }
        return InputEvent{InputEventKind::Position, position};
    }

    static bool usesCursor(GFunction function)
    {
        return function == GFN_REQUEST_LOCATOR || function == GFN_REQUEST_STROKE ||
            function == GFN_REQUEST_PICK;
    }

private:
    static int address(char high, char low)
    {
        return (high - 0x20) * 32 + low - 0x20;
    }

    Gpoint coordinateScale{};
    bool active = false;
    bool stroke = false;
    bool trigger = false;
    bool separatorExpected = false;
};
}
