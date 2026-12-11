#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace gks
{
struct TekCoordinateFields
{
    char highY;
    char extra;
    char lowY;
    char highX;
    char lowX;
};

inline TekCoordinateFields tekCoordinateFields(int x, int y, bool enhanced)
{
    const int coarseX = enhanced ? x >> 2 : x;
    const int coarseY = enhanced ? y >> 2 : y;
    return {
        static_cast<char>(0x20 | (coarseY >> 5)),
        static_cast<char>(0x60 | ((y & 3) << 2) | (x & 3)),
        static_cast<char>(0x60 | (coarseY & 0x1f)),
        static_cast<char>(0x20 | (coarseX >> 5)),
        static_cast<char>(0x40 | (coarseX & 0x1f)),
    };
}

inline void appendTekCoordinateFields(const TekCoordinateFields &fields,
    const TekCoordinateFields *previous, bool enhanced, bool escapeDel, std::string &output,
    bool clearFractionOnSeed = false)
{
    const bool highX = !previous || previous->highX != fields.highX;
    const bool extra = enhanced && (!previous || previous->extra != fields.extra);
    if (!previous || previous->highY != fields.highY)
    {
        output.push_back(fields.highY);
    }
    if (!previous && clearFractionOnSeed)
    {
        // Two additional low groups carry the four fractional bits
        // of each 4663 coordinate. Whole ADUs clear both groups.
        output.append(2, '`');
    }
    if (extra)
    {
        output.push_back(fields.extra);
    }
    // Low Y distinguishes High X from High Y and Extra from Low Y.
    if (highX || extra || previous->lowY != fields.lowY)
    {
        if (escapeDel && fields.lowY == '\x7f')
        {
            output.append("\x1b?");
        }
        else
        {
            output.push_back(fields.lowY);
        }
    }
    if (highX)
    {
        output.push_back(fields.highX);
    }
    output.push_back(fields.lowX);
}

inline void appendTekCoordinate(int x, int y, bool enhanced, bool escapeDel, std::string &output)
{
    appendTekCoordinateFields(tekCoordinateFields(x, y, enhanced), nullptr, enhanced,
        escapeDel, output);
}

class TekCoordinateEncoder
{
public:
    explicit TekCoordinateEncoder(bool enhanced, bool escapeDel = false,
        bool clearFractionOnSeed = false)
        : enhanced(enhanced), escapeDel(escapeDel), clearFractionOnSeed(clearFractionOnSeed) {}

    void append(int x, int y, std::string &output)
    {
        const TekCoordinateFields fields = tekCoordinateFields(x, y, enhanced);
        appendTekCoordinateFields(fields, previous ? &*previous : nullptr, enhanced,
            escapeDel, output, clearFractionOnSeed);
        previous = fields;
    }

    void reset() { previous.reset(); }

private:
    bool enhanced;
    bool escapeDel;
    bool clearFractionOnSeed;
    std::optional<TekCoordinateFields> previous;
};


inline void appendTekPlotterAddress(char address, std::string &output)
{
    output.push_back('\x1b');
    output.push_back(address);
}

inline void appendTekPlotterCommand(char address, std::string_view command, std::string &output)
{
    appendTekPlotterAddress(address, output);
    if (!command.empty() && command.back() == '\r')
    {
        // SUB terminates an argument without a reprocessed Alpha CR.
        output.append(command.substr(0, command.size() - 1)).push_back('\x1a');
    }
    else
    {
        output.append(command);
    }
}
} // namespace gks
