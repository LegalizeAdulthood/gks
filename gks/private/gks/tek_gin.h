#pragma once

#include <gks/character_terminal.h>

#include <cstdint>
#include <limits>

namespace gks
{
enum class TekGinTerminator { Optional, None, Cr, EotCr };

class TekGin
{
public:
    explicit TekGin(TekGinTerminator terminator = TekGinTerminator::Optional,
        bool wyseReports = false) : terminator(terminator), wyseReports(wyseReports) {}
    void begin(GFunction function, const Gpoint &scale, std::string &output,
        bool cursorValuator = true, bool extendedCoordinates = false)
    {
        active = usesGraphicsCursor(function) || (cursorValuator && function == GFN_REQUEST_VALUATOR);
        stroke = function == GFN_REQUEST_STROKE;
        trigger = false;
        separatorExpected = false;
        coordinateScale = scale;
        extendedCoordinateReport = extendedCoordinates;
        if (active)
        {
            output.append("\x1b\x1a");
        }
    }

    bool hasPendingTrigger() const { return trigger; }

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
        const std::size_t payloadSize = extendedCoordinateReport ? 13 : 5;
        const std::size_t size = payloadSize + trailing.size();
        if (bytes.size() < size)
        {
            return std::nullopt;
        }
        if (bytes.compare(payloadSize, trailing.size(), trailing) != 0)
        {
            return InputEvent{InputEventKind::Failed, {}};
        }
        const std::string_view coordinates = std::string_view{bytes}.substr(1, payloadSize - 1);
        const std::optional<Gpoint> position = extendedCoordinateReport
            ? decodeExtendedPosition(coordinates) : decodePosition(coordinates);
        if (!position)
        {
            return InputEvent{InputEventKind::Failed, {}};
        }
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
        return InputEvent{InputEventKind::Position, *position};
    }

    std::optional<Gpoint> decodePosition(std::string_view bytes) const
    {
        if (bytes.size() != 4 || !std::all_of(bytes.begin(), bytes.end(), [](char value) {
                return value >= 0x20 && value <= 0x3f;
            }))
        {
            return std::nullopt;
        }
        return Gpoint{static_cast<Gfloat>(address(bytes[0], bytes[1])) * coordinateScale.x,
            static_cast<Gfloat>(address(bytes[2], bytes[3])) * coordinateScale.y};
    }

private:
    static std::optional<std::int32_t> extendedReportInteger(std::string_view bytes)
    {
        // UX16 uses five six-bit groups offset by 32, then a signed low nibble.
        const char low = bytes.back();
        if (low < 0x20 || low > 0x3f)
        {
            return std::nullopt;
        }

        std::int64_t magnitude = 0;
        bytes.remove_suffix(1);
        for (const unsigned char high : bytes)
        {
            if (high < 0x20 || high > 0x5f)
            {
                return std::nullopt;
            }
            magnitude = (magnitude << 6) | (high - 0x20);
        }

        magnitude = (magnitude << 4) | (low & 0x0f);
        const std::int64_t value = (low & 0x10) ? magnitude : -magnitude;
        if (value < std::numeric_limits<std::int32_t>::min()
            || value > std::numeric_limits<std::int32_t>::max())
        {
            return std::nullopt;
        }
        return static_cast<std::int32_t>(value);
    }

    std::optional<Gpoint> decodeExtendedPosition(std::string_view coordinates) const
    {
        const std::optional<std::int32_t> x = extendedReportInteger(coordinates.substr(0, 6));
        const std::optional<std::int32_t> y = extendedReportInteger(coordinates.substr(6));
        if (!x || !y)
        {
            return std::nullopt;
        }
        return Gpoint{static_cast<Gfloat>(*x) * coordinateScale.x,
            static_cast<Gfloat>(*y) * coordinateScale.y};
    }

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
    bool extendedCoordinateReport = false;
};
}
