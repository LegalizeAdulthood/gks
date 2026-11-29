#pragma once

#include <gks/polyline.h>
#include <gks/text.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace gks
{
struct TekPlotterAlpha
{
    std::array<Gint, 2> origin;
    Gint characters;
    Gint lines;
    Gint rotation;
    Gint font;
};

inline std::optional<Gint> tekPlotterAlphaAngle(const gks::Text &text)
{
    if (text.base.x > 0 && text.base.y == 0 && text.up.x == 0 && text.up.y > 0)
    {
        return 0;
    }
    if (text.base.x == 0 && text.base.y > 0 && text.up.x < 0 && text.up.y == 0)
    {
        return 90;
    }
    if (text.base.x < 0 && text.base.y == 0 && text.up.x == 0 && text.up.y < 0)
    {
        return 180;
    }
    if (text.base.x == 0 && text.base.y < 0 && text.up.x > 0 && text.up.y == 0)
    {
        return 270;
    }
    return std::nullopt;
}

inline bool tekPlotterAlphaGlyph(char value, Gint font)
{
    if (font == 0)
    {
        return value >= ' ' && value <= '~';
    }
    // Use the alphanumerics common to the old and new resident tables.
    return value == ' ' || (value >= '0' && value <= '9')
        || (value >= 'A' && value <= 'Z') || (value >= 'a' && value <= 'z');
}

inline std::optional<TekPlotterAlpha> realizeTekPlotterAlpha(const Text &text, const Gtran &transform,
    const Glimit &page, Gextent &extent)
{
    const std::optional<Gint> angle = tekPlotterAlphaAngle(text);
    const Gfloat scale = gks::workstationScale(transform);
    const Gfloat height = std::hypot(text.up.x, text.up.y) * scale;
    if (!angle || !(scale > 0) || !(height >= 2 && height <= 512)
        || text.font.font < 1 || text.font.font > 7 || text.font.prec != GP_STRING
        || text.path != GTP_RIGHT || text.alignment.ver != GAV_BOTTOM
        || text.expansion != 1 || text.spacing != 0 || text.string.empty()
        || text.string.size() > 96)
    {
        return std::nullopt;
    }
    const Gint font = text.font.font - 1;
    if (!std::all_of(text.string.begin(), text.string.end(),
            [font](char value) { return tekPlotterAlphaGlyph(value, font); }))
    {
        return std::nullopt;
    }

    const Gint characters = static_cast<Gint>(std::lround(height * 0.9f));
    const Gint lines = static_cast<Gint>(std::lround(height * 18.0f / 11.0f));
    const Gfloat advance = static_cast<Gfloat>(text.string.size() * characters);
    const Gfloat glyphHeight = lines * (11.0f / 18.0f);
    const Gfloat offset = text.alignment.hor == GAH_CENTER ? advance / 2
        : (text.alignment.hor == GAH_RIGHT ? advance : 0.0f);
    static constexpr Gpoint axes[]{{1, 0}, {0, 1}, {-1, 0}, {0, -1}};
    const Gpoint direction = axes[*angle / 90];
    const Gpoint anchor = gks::mapWorkstationPoint(text.anchor, transform, scale);
    if (!std::isfinite(anchor.x) || !std::isfinite(anchor.y))
    {
        return std::nullopt;
    }
    const Gpoint origin{std::round(anchor.x - offset * direction.x),
        std::round(anchor.y - offset * direction.y)};
    const auto at = [&](Gfloat along, Gfloat up) -> Gpoint {
        return {origin.x + along * direction.x - up * direction.y,
            origin.y + along * direction.y + up * direction.x};
    };
    std::array<Gpoint, 4> corners{origin, at(advance, 0), at(advance, glyphHeight), at(0, glyphHeight)};
    const auto contains = [](const Glimit &clip, Gpoint point) {
        return point.x >= clip.xmin && point.x <= clip.xmax
            && point.y >= clip.ymin && point.y <= clip.ymax;
    };
    for (Gpoint &point : corners)
    {
        if (!contains(page, point))
        {
            return std::nullopt;
        }
        point = {transform.w.xmin + (point.x - transform.v.xmin) / scale,
            transform.w.ymin + (point.y - transform.v.ymin) / scale};
        if (!contains(transform.w, point) || (text.clip && !contains(*text.clip, point)))
        {
            return std::nullopt;
        }
    }
    extent = {corners[1], corners[0], corners[1], corners[2], corners[3]};
    return TekPlotterAlpha{{static_cast<Gint>(origin.x), static_cast<Gint>(origin.y)},
        characters, lines, *angle, font};
}
} // namespace gks
