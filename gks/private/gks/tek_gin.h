#pragma once

#include <gks/character_terminal.h>
#include <gks/tek_parameters.h>

#include <cstdint>
#include <limits>

namespace gks
{
enum class TekGinTerminator { Optional, None, Cr, EotCr, CrEot };
enum class TekGinReport { Legacy, Extended, NativeLocator, NativeStroke, NativePick };

class TekGin
{
public:
    explicit TekGin(TekGinTerminator terminator = TekGinTerminator::Optional,
        bool wyseReports = false) : terminator(terminator), wyseReports(wyseReports) {}
    void begin(GFunction function, const Gpoint &scale, std::string &output,
        bool cursorValuator = true, TekGinReport format = TekGinReport::Legacy,
        Gint deviceFunction = 0, Gimode mode = GREQUEST)
    {
        active = usesGraphicsCursor(function) || (cursorValuator && function == GFN_REQUEST_VALUATOR);
        stroke = function == GFN_REQUEST_STROKE;
        trigger = false;
        separatorExpected = false;
        coordinateScale = scale;
        report = format;
        nativeFunction = deviceFunction;
        nativePickMode = mode;
        samplePending = false;
        nativeStrokeHasPoint = false;
        nativeStrokeReleased = false;
        if (active && !(report == TekGinReport::NativePick && nativePickMode == GSAMPLE))
        {
            arm(output);
        }
    }

    bool hasPendingTrigger() const { return trigger; }

    bool pollNativePick(std::string &output)
    {
        if (report != TekGinReport::NativePick || nativePickMode != GSAMPLE || samplePending)
        {
            return false;
        }
        arm(output);
        output.append("\x1bIP");
        appendTekInteger(nativeFunction, output);
        samplePending = true;
        return true;
    }

    static void appendNativeSignatures(Gint deviceFunction, std::string &output)
    {
        output.append("\x1bIS");
        appendTekInteger(deviceFunction, output);
        appendTekInteger(locatorStart, output);
        appendTekInteger(locatorEnd, output);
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
        if (report == TekGinReport::NativeStroke)
        {
            return decodeNativeStroke(bytes, output);
        }
        const bool native = report == TekGinReport::NativeLocator || report == TekGinReport::NativePick;
        if (native && bytes.front() == locatorEnd)
        {
            bytes.erase(0, 1);
            return InputEvent{InputEventKind::Break, {}};
        }
        const std::string_view trailing = suffix();
        const std::size_t payloadSize = report == TekGinReport::NativePick
            ? (nativePickMode == GEVENT ? 13 : 14)
            : native ? 8 : report == TekGinReport::Extended ? 13 : 5;
        const std::size_t size = payloadSize + trailing.size();
        if (bytes.size() < size)
        {
            return std::nullopt;
        }
        if (bytes.compare(payloadSize, trailing.size(), trailing) != 0)
        {
            return InputEvent{InputEventKind::Failed, {}};
        }
        const std::string_view frame = std::string_view{bytes}.substr(0, payloadSize);
        const std::optional<Gpoint> position = decodeReport(frame);
        if (!position)
        {
            return InputEvent{InputEventKind::Failed, {}};
        }
        // A printable terminator is unambiguous even with a CR report suffix.
        const unsigned char key = bytes[native ? 1 : 0];
        if (native && (key == '\x03' || key == '\x1b'))
        {
            bytes.erase(0, size);
            return InputEvent{InputEventKind::Break, {}};
        }
        std::optional<ResidentPick> picked;
        if (report == TekGinReport::NativePick)
        {
            const std::optional<Gint> segment = nativePickInteger(frame.substr(7, 3));
            const std::optional<Gint> identifier = nativePickInteger(frame.substr(10, 3));
            if (!segment || !identifier)
            {
                return InputEvent{InputEventKind::Failed, {}};
            }
            picked = ResidentPick{*segment, *identifier};
        }
        trigger = !stroke || key == '.' || (wyseReports && key == 0xf1);
        bytes.erase(0, size);
        if (wyseReports)
        {
            output.push_back('\x1f');
        }
        if (!trigger)
        {
            separatorExpected = terminator == TekGinTerminator::Optional;
            arm(output);
        }
        InputEvent event{InputEventKind::Position, *position};
        event.residentPick = picked;
        return event;
    }

    std::optional<Gpoint> decodePosition(std::string_view bytes) const
    {
        if (bytes.size() != 4 || !std::all_of(bytes.begin(), bytes.end(), isCoordinateGroup))
        {
            return std::nullopt;
        }
        return Gpoint{static_cast<Gfloat>(address(bytes[0], bytes[1])) * coordinateScale.x,
            static_cast<Gfloat>(address(bytes[2], bytes[3])) * coordinateScale.y};
    }

private:
    static constexpr char locatorStart = 'L';
    static constexpr char locatorEnd = 'Z';

    void arm(std::string &output) const
    {
        if (report == TekGinReport::NativeLocator || report == TekGinReport::NativeStroke
            || report == TekGinReport::NativePick)
        {
            output.append("\x1bIE");
            appendTekInteger(nativeFunction, output);
            const bool stream = report == TekGinReport::NativeStroke
                || (report == TekGinReport::NativePick && nativePickMode == GEVENT);
            appendTekInteger(stream ? 0 : 1, output);
        }
        else
        {
            output.append("\x1b\x1a");
        }
    }

    std::optional<Gpoint> decodeReport(std::string_view frame) const
    {
        switch (report)
        {
        case TekGinReport::Legacy: return decodePosition(frame.substr(1));
        case TekGinReport::Extended: return decodeExtendedPosition(frame.substr(1));
        case TekGinReport::NativeLocator: return decodeNativeLocator(frame);
        case TekGinReport::NativePick:
            return nativePickMode == GEVENT && frame.front() == locatorStart
                ? decodeNativeXY(frame.substr(2, 5)) : decodeNativeLocator(frame);
        case TekGinReport::NativeStroke: break;
        }
        return std::nullopt;
    }

    static std::optional<Gint> nativePickInteger(std::string_view field)
    {
        const unsigned char high = field[0];
        const unsigned char middle = field[1];
        const unsigned char low = field[2];
        if (high < 0x20 || high > 0x3f || middle < 0x20 || middle > 0x5f
            || low < 0x30 || low > 0x3f)
        {
            return std::nullopt;
        }
        return ((high - 0x20) << 10) | ((middle - 0x20) << 4) | (low & 15);
    }

    static std::optional<Gpoint> decodeNativeLocator(std::string_view frame)
    {
        if (frame.front() != locatorStart || frame.back() != locatorEnd)
        {
            return std::nullopt;
        }
        return decodeNativeXY(frame.substr(2, 5));
    }

    static std::optional<Gpoint> decodeNativeXY(std::string_view xy)
    {
        // Native XY reports use the same coordinate groups as the wire address,
        // but all five characters use the 0x20 tag and expose the low two bits.
        if (!std::all_of(xy.begin(), xy.end(), isCoordinateGroup))
        {
            return std::nullopt;
        }
        const int extra = xy[1] & 0x0f;
        const int x = 4 * address(xy[3], xy[4]) + (extra & 3);
        const int y = 4 * address(xy[0], xy[2]) + (extra >> 2);
        return Gpoint{static_cast<Gfloat>(x), static_cast<Gfloat>(y)};
    }

    std::optional<InputEvent> decodeNativeStroke(std::string &bytes, std::string &output)
    {
        if (bytes.front() == locatorEnd)
        {
            bytes.erase(0, 1);
            active = false;
            return InputEvent{nativeStrokeHasPoint ? InputEventKind::Trigger : InputEventKind::Break, {}};
        }
        if (bytes.front() != locatorStart)
        {
            return InputEvent{InputEventKind::Failed, {}};
        }
        constexpr std::size_t reportSize = 7;
        if (bytes.size() < reportSize)
        {
            return std::nullopt;
        }
        const char key = bytes[1];
        const std::optional<Gpoint> point = decodeNativeXY(std::string_view{bytes}.substr(2, 5));
        bytes.erase(0, reportSize);
        if (key == 'O')
        {
            // Pen release does not guarantee a valid position.
            if (!nativeStrokeReleased)
            {
                output.append("\x1bID");
                appendTekInteger(nativeFunction, output);
                nativeStrokeReleased = true;
            }
            return InputEvent{InputEventKind::Idle, {}};
        }
        if (!point)
        {
            return InputEvent{InputEventKind::Failed, {}};
        }
        nativeStrokeHasPoint = true;
        return InputEvent{InputEventKind::Position, *point};
    }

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

public:
    bool hasOptionalTerminator() const { return terminator == TekGinTerminator::Optional; }

    std::string_view suffix() const
    {
        switch (terminator)
        {
        case TekGinTerminator::Cr: return "\r";
        case TekGinTerminator::EotCr: return "\x04\r";
        case TekGinTerminator::CrEot: return "\r\x04";
        default: return {};
        }
    }

    static bool isCoordinateGroup(char value)
    {
        return value >= 0x20 && value <= 0x3f;
    }

private:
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
    TekGinReport report = TekGinReport::Legacy;
    Gint nativeFunction = 0;
    Gimode nativePickMode = GREQUEST;
    bool samplePending = false;
    bool nativeStrokeHasPoint = false;
    bool nativeStrokeReleased = false;
};
}
