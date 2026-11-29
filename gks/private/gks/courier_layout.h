#pragma once

#include <gks/courier_metrics.h>
#include <gks/text.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <ostream>
#include <string_view>

namespace gks
{
inline constexpr Gfloat courierCapHeight = 0.562f;
inline constexpr Gfloat courierAdvance = 0.600f;
inline constexpr Gfloat courierTop = 0.805f;
inline constexpr Gfloat courierBottom = -0.250f;

struct NativeText
{
    Gpoint origin;
    Gpoint x;
    Gpoint y;
    Gfloat advance;
    Gfloat concatenation;

    Gpoint map(Gfloat u, Gfloat v) const
    {
        return {origin.x + x.x * u + y.x * v, origin.y + x.y * u + y.y * v};
    }

    Gextent extent() const
    {
        return {map(concatenation, 0), map(0, courierBottom), map(advance, courierBottom),
            map(advance, courierTop), map(0, courierTop)};
    }
};

inline std::optional<NativeText> courierLayout(const gks::Text &text)
{
    if (text.font.font != 1 || text.font.prec != GP_STRING || text.path != GTP_RIGHT
        || text.string.size() > 65535
        || text.spacing != 0 || !std::isfinite(text.expansion)
        || std::any_of(text.string.begin(), text.string.end(), [](unsigned char byte)
            { return byte < 32 || (byte >= 127 && byte < 160); }))
    {
        return std::nullopt;
    }

    const Gfloat advance = courierAdvance * static_cast<Gfloat>(text.string.size());
    Gfloat xOffset = 0;
    Gfloat concat = advance;
    if (text.alignment.hor == GAH_CENTER)
    {
        xOffset = advance / 2;
        concat = xOffset;
    }
    else if (text.alignment.hor == GAH_RIGHT)
    {
        xOffset = advance;
        concat = 0;
    }

    Gfloat yOffset = 0;
    switch (text.alignment.ver)
    {
    case GAV_TOP: yOffset = courierTop; break;
    case GAV_CAP: yOffset = courierCapHeight; break;
    case GAV_HALF: yOffset = 0.426f; break;
    case GAV_BOTTOM: yOffset = courierBottom; break;
    default: break;
    }
    const Gfloat widen = text.expansion / courierCapHeight;
    const Gpoint x{text.base.x * widen, text.base.y * widen};
    const Gpoint y{text.up.x / courierCapHeight, text.up.y / courierCapHeight};
    const Gpoint origin{text.anchor.x - xOffset * x.x - yOffset * y.x,
        text.anchor.y - xOffset * x.y - yOffset * y.y};
    const auto finite = [](Gpoint point)
    {
        return std::isfinite(point.x) && std::isfinite(point.y);
    };
    if (!finite(origin) || !finite(x) || !finite(y)
        || x.x * y.y == x.y * y.x)
    {
        return std::nullopt;
    }
    return NativeText{origin, x, y, advance, concat};
}

template<typename Visit>
void visitCourierInk(const NativeText &layout, std::string_view text, const Visit &visit)
{
    for (std::size_t index = 0; index < text.size(); ++index)
    {
        const CourierInk glyph = courierInk[static_cast<unsigned char>(text[index])];
        if (glyph.left == glyph.right || glyph.bottom == glyph.top)
        {
            continue;
        }
        const Gfloat origin = static_cast<Gfloat>(index) * courierAdvance;
        const Gfloat left = origin + glyph.left / 1000.0f;
        const Gfloat right = origin + glyph.right / 1000.0f;
        const Gfloat bottom = glyph.bottom / 1000.0f;
        const Gfloat top = glyph.top / 1000.0f;
        if (!visit(std::array<Gpoint, 4>{layout.map(left, bottom), layout.map(right, bottom),
                layout.map(right, top), layout.map(left, top)}))
        {
            return;
        }
    }
}

inline void writeLiteral(std::ostream &out, std::string_view text)
{
    out << '(';
    std::size_t column = 1;
    for (unsigned char byte : text)
    {
        const bool quote = byte == '(' || byte == ')' || byte == '\\';
        const bool octal = byte < 32 || byte > 126;
        const std::size_t length = octal ? 4 : quote ? 2 : 1;
        // Reserve space for a continuation or the closing ") show".
        if (column + length > 248)
        {
            out << "\\\n";
            column = 0;
        }
        column += length;
        if (quote)
        {
            out << '\\' << static_cast<char>(byte);
        }
        else if (octal)
        {
            out << '\\' << static_cast<char>('0' + (byte >> 6))
                << static_cast<char>('0' + ((byte >> 3) & 7))
                << static_cast<char>('0' + (byte & 7));
        }
        else
        {
            out << static_cast<char>(byte);
        }
    }
    out << ')';
}
}
