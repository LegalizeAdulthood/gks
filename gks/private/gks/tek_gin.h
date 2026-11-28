#pragma once

#include <gks/character_terminal.h>

namespace gks
{
enum class TekGinTerminator { Optional, None, Cr, EotCr };

class TekGin
{
public:
    explicit TekGin(TekGinTerminator terminator = TekGinTerminator::Optional,
        bool wyseReports = false) : terminator(terminator), wyseReports(wyseReports) {}
    void begin(GFunction function, const Gpoint &scale, std::string &output,
        bool cursorValuator = true)
    {
        active = usesGraphicsCursor(function) || (cursorValuator && function == GFN_REQUEST_VALUATOR);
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
        const std::string_view trailing = suffix();
        const std::size_t size = 5 + trailing.size();
        if (bytes.size() < size)
        {
            return std::nullopt;
        }
        if (bytes.compare(5, trailing.size(), trailing) != 0)
        {
            return InputEvent{InputEventKind::Failed, {}};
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
        // A printable terminator is unambiguous even with a CR report suffix.
        const unsigned char key = bytes.front();
        trigger = !stroke || key == '.' || (wyseReports && key == 0xf1);
        bytes.erase(0, size);
        if (wyseReports)
        {
            output.push_back('\x1f');
        }
        if (!trigger)
        {
            separatorExpected = terminator == TekGinTerminator::Optional;
            output.append("\x1b\x1a");
        }
        return InputEvent{InputEventKind::Position, position};
    }

private:
    std::string_view suffix() const
    {
        switch (terminator)
        {
        case TekGinTerminator::Cr: return "\r";
        case TekGinTerminator::EotCr: return "\x04\r";
        default: return {};
        }
    }

    static int address(char high, char low)
    {
        return (high - 0x20) * 32 + low - 0x20;
    }

    const TekGinTerminator terminator;
    const bool wyseReports;
    Gpoint coordinateScale{};
    bool active = false;
    bool stroke = false;
    bool trigger = false;
    bool separatorExpected = false;
};
}
