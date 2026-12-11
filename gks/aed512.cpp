#include <gks/aed512.h>
#include <gks/display_escapes.h>
#include <gks/terminal_control.h>
#include <gks/terminal_escapes.h>
#include <gks/aed_color.h>
#include <gks/aed_profile.h>
#include <gks/aed_cursor.h>
#include <gks/aed_wire.h>
#include <gks/character_terminal.h>
#include <gks/gdp.h>
#include <gks/hardcopy.h>
#include <gks/raster_pattern.h>
#include <gks/stroke_text.h>
#include <gks/terminal_stroke.h>

#include <algorithm>
#include <charconv>
#include <cmath>

namespace
{
using Rgb = std::array<unsigned char, 3>;
using Position = std::array<Gint, 2>;
using Stipple = std::array<unsigned char, 8>;

struct LabelFont
{
    char size;
    char font;
    Gint glyphHeight;
    Gint advance;
    Gint cellHeight;
};

constexpr LabelFont labelFonts[]{{'1', '5', 8, 6, 9}, {'1', '7', 9, 8, 13},
    {'2', '5', 16, 12, 18}, {'2', '7', 18, 16, 26}};

struct Label
{
    Position origin;
    const LabelFont *font;
    Gint finish;
    Gint advance;
};

std::optional<Label> realizeLabel(const gks::Text &text, const Gtran &transform,
    Gipoint raster, bool aed1024, Gextent &extent)
{
    if (text.font.font != 1 || text.font.prec != GP_STRING || text.path != GTP_RIGHT
        || (text.alignment.ver != GAV_BOTTOM && text.alignment.ver != GAV_BASE)
        || text.expansion != 1 || !std::isfinite(text.spacing) || text.string.empty()
        || text.string.size() >= static_cast<std::size_t>(raster.x)
        || !std::all_of(text.string.begin(), text.string.end(),
            [](char value) { return value >= ' ' && value <= '~'; }))
    {
        return std::nullopt;
    }
    const Gfloat scale = gks::workstationScale(transform);
    // The 1024 normal font is a 7 by 12 bitmap in an 8 by 13 cell.
    static constexpr LabelFont largeRasterFonts[]{{'1', '5', 8, 6, 9},
        {'1', '7', 12, 8, 13}, {'2', '5', 16, 12, 18}};
    const LabelFont *first = aed1024 ? std::begin(largeRasterFonts) : std::begin(labelFonts);
    const LabelFont *last = aed1024 ? std::end(largeRasterFonts) : std::end(labelFonts);
    const LabelFont *font = std::find_if(first, last, [&](const LabelFont &candidate) {
        return std::abs(text.up.y * scale - candidate.glyphHeight) < 0.001f;
    });
    if (font == last || text.up.x != 0 || text.base.y != 0 || text.base.x <= 0)
    {
        return std::nullopt;
    }

    const Gfloat step = font->advance + text.spacing * font->glyphHeight;
    const Gfloat rounded = std::round(step);
    const Gint glyphWidth = (font->font == '5' ? 5 : 7) * (font->size == '2' ? 2 : 1);
    if (rounded < glyphWidth || rounded > 127 || std::abs(rounded - step) >= 0.001f)
    {
        return std::nullopt;
    }
    const Gint advance = static_cast<Gint>(rounded);
    const Gint width = advance * static_cast<Gint>(text.string.size());
    const Gpoint anchor = gks::mapWorkstationPoint(text.anchor, transform, scale);
    const Gfloat offset = text.alignment.hor == GAH_CENTER ? width / 2.0f
        : text.alignment.hor == GAH_RIGHT ? static_cast<Gfloat>(width) : 0.0f;
    const Gfloat x = std::round(anchor.x - offset);
    const Gfloat y = std::round(anchor.y);
    if (!(x >= 0 && x + width < raster.x && y >= 0 && y + font->cellHeight < raster.y))
    {
        return std::nullopt;
    }
    const auto fromDevice = [&](Gfloat deviceX, Gfloat deviceY) {
        return Gpoint{transform.w.xmin + (deviceX - transform.v.xmin) / scale,
            transform.w.ymin + (deviceY - transform.v.ymin) / scale};
    };
    const Gpoint lower = fromDevice(x, y);
    const Gpoint right = fromDevice(x + width, y);
    const Gpoint upper = fromDevice(x + width, y + font->cellHeight);
    const Gpoint left = fromDevice(x, y + font->cellHeight);
    for (const Gpoint &corner : {lower, right, upper, left})
    {
        const auto contains = [&](const Glimit &bounds) {
            return corner.x >= bounds.xmin && corner.x <= bounds.xmax
                && corner.y >= bounds.ymin && corner.y <= bounds.ymax;
        };
        if (!contains(transform.w) || (text.clip && !contains(*text.clip)))
        {
            return std::nullopt;
        }
    }
    extent = {right, lower, right, upper, left};
    return Label{{static_cast<Gint>(x), static_cast<Gint>(y)}, font,
        static_cast<Gint>(x) + width, advance};
}

bool appendDelta(std::string &output, Position first, Position last)
{
    const Gint dx = last[0] - first[0];
    const Gint dy = last[1] - first[1];
    if (dx < -128 || dx > 127 || dy < -128 || dy > 127 || (dx == 0 && dy == 0))
    {
        return false;
    }
    gks::aed::appendByte(output, static_cast<unsigned int>(dx));
    gks::aed::appendByte(output, static_cast<unsigned int>(dy));
    return true;
}

void appendAddress(std::string &output, Position next, const std::optional<Position> &previous,
    char absoluteOpcode, char relativeOpcode)
{
    const std::size_t opcode = output.size();
    output.push_back(absoluteOpcode);
    if (previous && appendDelta(output, *previous, next))
    {
        output[opcode] = relativeOpcode;
    }
    else
    {
        gks::aed::appendPoint(output, {next[0], next[1]});
    }
}

void flushVectorDeltas(std::string &operands, std::string &output)
{
    // DMV spends three bytes on the opcode and terminator. It wins
    // over individual DVR opcodes starting with four coordinates.
    if (operands.size() >= 8)
    {
        output.push_back('m');
        output.append(operands);
        output.append(2, '\0');
    }
    else
    {
        for (std::size_t offset = 0; offset < operands.size(); offset += 2)
        {
            output.push_back('l');
            output.append(operands, offset, 2);
        }
    }
    operands.clear();
}

bool appendPixelStep(std::string &output, Position first, Position last)
{
    // Use signed deltas common to the documented WMP range and the wire byte.
    return last[0] - first[0] != -128 && last[1] - first[1] != -128
        && appendDelta(output, first, last);
}

Rgb encodeColor(const Gcobundl &color)
{
    const auto convert = [](Gfloat component) {
        return static_cast<unsigned char>(std::lround(std::clamp(component, 0.0f, 1.0f) * 255));
    };
    return {convert(color.red), convert(color.green), convert(color.blue)};
}

struct AedGlyphBitmap
{
    AedGlyphBitmap(Gipoint dimensions, Gint index)
        : size(dimensions), color(index),
          bytes((static_cast<std::size_t>(size.x) * size.y + 7) / 8) {}

    void mark(Gint x, Gint y)
    {
        const std::size_t bit = static_cast<std::size_t>(y) * size.x + x;
        bytes[bit / 8] |= static_cast<unsigned char>(0x80 >> (bit % 8));
    }

    bool marked(Gint x, Gint y) const
    {
        const std::size_t bit = static_cast<std::size_t>(y) * size.x + x;
        return (bytes[bit / 8] & (0x80 >> (bit % 8))) != 0;
    }

    bool matches(const AedGlyphBitmap &other) const
    {
        return size.x == other.size.x && size.y == other.size.y
            && color == other.color && bytes == other.bytes;
    }

    Gipoint size;
    Gint color;
    std::vector<unsigned char> bytes;
};

struct AedGlyphSlot
{
    AedGlyphBitmap bitmap;
    bool defined;
};

struct AedGlyphPlacement
{
    Position origin;
    AedGlyphBitmap bitmap;
};

struct AntialiasRamp
{
    Gint firstIndex;
    Rgb background;
    std::array<Rgb, 16> colors{};
};

class AedProtocol : public gks::TerminalProtocol, public gks::TerminalNativePolyline,
    public gks::TerminalDisplayView, public gks::TerminalHardcopy
{
public:
    AedProtocol(gks::aed::Profile model, std::optional<gks::aed::TabletMapping> tablet)
        : profile(model), shadow(profile.raster.x, profile.raster.y),
          cursor(profile.visibleRaster(), profile.memory, tablet, profile.model == gks::aed::Model::Aed1024,
              profile.tabletMode)
    {
        std::transform(gks::aedPalette.begin(), gks::aedPalette.end(), sent.begin(), encodeColor);
        desired = sent;
        dirty.fill(true);
    }

    GError validateCopy([[maybe_unused]] const gks::TerminalByteSink &sink,
        const Ghardcopy &request) const override
    {
        if (request.destination != GHC_COLOR_COPIER)
        {
            return GERROR_ESCAPE_NOT_SUPPORTED;
        }
        constexpr Gint maxOperand = 15;
        return request.unit >= 0 && request.unit <= maxOperand && request.copies <= maxOperand
            && request.dimensions.x == 0 && request.options == 0
            && request.paperOffset.x == 0 && request.paperOffset.y == 0
            ? GERROR_NONE : GERROR_INVALID_ESCAPE_DATA;
    }

    GError copyPicture(gks::TerminalByteSink &sink, const Ghardcopy &request,
        Ghardcopyresult &result, [[maybe_unused]] std::string &queuedInput) override
    {
        std::string command{')'};
        gks::aed::appendByte(command, request.unit);
        gks::aed::appendByte(command, request.copies);
        if (!gks::writeTerminalBytes(sink, command))
        {
            return GERROR_IO_ERROR_WHILE_WRITING_WS;
        }
        result.completion = GHC_SUBMITTED;
        return GERROR_NONE;
    }

    void setColor(Gint index, const Gcobundl &color,
        [[maybe_unused]] std::string &output) override
    {
        if (index < 0 || index >= static_cast<Gint>(profile.colors))
        {
            return;
        }
        desired[index] = encodeColor(color);
        if (preserving)
        {
            dirty[index] = true;
        }
    }

    void prepareUpdate(std::string &output) override
    {
        appendPalette(output);
        appendBlink(output);
    }

    GError setPlanes(const Gaedplanes &request, std::string &output)
    {
        const Gint maximum = static_cast<Gint>(profile.colors) - 1;
        if (request.writable < 0 || request.writable > maximum
            || request.visible < 0 || request.visible > maximum)
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }
        if ((ramp || antialiasing) && (request.writable != maximum || request.visible != maximum))
        {
            return GERROR_ESCAPE_NOT_SUPPORTED;
        }
        if (!planes || planes->writable != request.writable || planes->visible != request.visible)
        {
            suspendCursor(output);
        }
        planes = request;
        appendPlanes(*planes, output);
        return GERROR_NONE;
    }

    GError setGrid(const Gaedgrid &request, std::string &output)
    {
        if (profile.model == gks::aed::Model::Aed512)
        {
            return GERROR_ESCAPE_NOT_SUPPORTED;
        }
        if ((request.visible != 0 && request.visible != 1) || request.snapStep < 1
            || request.snapStep > 128 || (request.snapStep & (request.snapStep - 1)) != 0)
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }
        grid = request;
        appendGrid(*grid, output);
        return GERROR_NONE;
    }

    GError setPaletteBlink(const Gaedblink &request, std::string &output)
    {
        if (preserving)
        {
            return GERROR_ESCAPE_NOT_SUPPORTED;
        }
        const bool steady = request.baseFields == 0 && request.alternateFields == 0;
        const Gcobundl &color = request.alternate;
        if (request.index < 0 || request.index >= static_cast<Gint>(profile.colors)
            || (!steady && (request.baseFields < 1 || request.baseFields > 255
                || request.alternateFields < 1 || request.alternateFields > 255
                || !(color.red >= 0 && color.red <= 1 && color.green >= 0 && color.green <= 1
                    && color.blue >= 0 && color.blue <= 1))))
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }
        if (steady && !blinkSettings[request.index])
        {
            return GERROR_NONE;
        }
        const Rgb alternate = steady ? Rgb{} : encodeColor(color);
        blinkSettings[request.index] = Blink{
            alternate[0], alternate[1], alternate[2], request.baseFields, request.alternateFields};
        appendPalette(output);
        appendBlink(output);
        return GERROR_NONE;
    }

    void outputCompleted(bool written) override
    {
        shadow.outputCompleted(written);
        cap.outputCompleted(written);
        graphicsColor.outputCompleted(written);
        lineStyle.outputCompleted(written);
        antialiasMode.outputCompleted(written);
        rampSelection.outputCompleted(written);
        alphaFont.outputCompleted(written);
        cursor.outputCompleted(written);
        stipple.outputCompleted(written);
        stippleSelection.outputCompleted(written);
        gridVisible.outputCompleted(written);
        activeWriteMask.outputCompleted(written);
        activeReadMask.outputCompleted(written);
        for (gks::TerminalAttribute<Blink> &blink : sentBlink)
        {
            blink.outputCompleted(written);
        }
        if (written)
        {
            sent = effectivePalette();
            dirty.fill(false);
            if (releasingRamp)
            {
                ramp.reset();
            }
            if (pendingDisplayView)
            {
                displayView = pendingDisplayView;
                cursor.setDisplayView(*displayView);
            }
        }
        else
        {
            for (AedGlyphSlot &slot : glyphs)
            {
                slot.defined = false;
            }
        }
        pendingDisplayView.reset();
        releasingRamp = false;
    }

    GError copyPixels(const Gpixelcopy &request, bool &changed, std::string &output)
    {
        if (profile.model != gks::aed::Model::Aed1024 || writeMask() != defaultPlaneMask())
        {
            return GERROR_ESCAPE_NOT_SUPPORTED;
        }
        if (!gks::validRasterCopy(request, profile.raster)
            || request.dimensions.x > 256 || request.dimensions.y > 256)
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }
        suspendCursor(output);
        const std::optional<Position> previous = cap.current();
        move({request.source.x, request.source.y - request.dimensions.y + 1}, output);
        output.push_back('r');
        gks::aed::appendPoint(output, {request.source.x + request.dimensions.x - 1, request.source.y});
        output.push_back('+');
        gks::aed::appendPoint(output,
            {request.destination.x, request.destination.y - request.dimensions.y + 1});
        cap.outputCompleted(false);
        if (previous)
        {
            move(*previous, output);
        }
        shadow.copyRectangle(request);
        changed = true;
        return GERROR_NONE;
    }

    GError setDisplayView(const Gdisplayview &view, std::string &output) override
    {
        if (view.zoom.x < 1 || view.zoom.x > 16 || view.zoom.y < 1 || view.zoom.y > 16)
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }
        const Gipoint screen = profile.visibleRaster();
        const Gipoint visible{(screen.x - 1) / view.zoom.x + 1,
            (screen.y - 1) / view.zoom.y + 1};
        if (view.upperLeft.x < 0 || view.upperLeft.x > profile.memory.x - visible.x
            || view.upperLeft.y < visible.y - 1 || view.upperLeft.y >= profile.memory.y)
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }
        const Gdisplayview current = displayView.value_or(defaultDisplayView());
        const bool inheritedView = preserving && !displayView;
        const bool changeZoom = view.zoom.x != current.zoom.x || view.zoom.y != current.zoom.y;
        if (!inheritedView && !changeZoom && view.upperLeft.x == current.upperLeft.x
            && view.upperLeft.y == current.upperLeft.y)
        {
            return GERROR_NONE;
        }
        suspendCursor(output);
        emitDisplayView(view, inheritedView || changeZoom, output);
        pendingDisplayView = view;
        return GERROR_NONE;
    }

    void open(std::string &output) override
    {
        output += "\x1bG1888NHS";
        if (profile.model == gks::aed::Model::Aed512)
        {
            output.push_back('-');
            output.push_back(profile.visible ? '\x01' : '\0');
        }
        emitDisplayView(displayView.value_or(defaultDisplayView()), true, output);
        // Set background, write mask, and the four display read masks.
        const Gint mask = defaultPlaneMask();
        output.append("[\0", 2);
        appendPlanes(planes.value_or(Gaedplanes{mask, mask}), output);
        selectIndexedDrawing(output);
        if (grid || profile.model == gks::aed::Model::Aed1024)
        {
            appendGrid(grid.value_or(Gaedgrid{0, 1}), output);
        }
        selectLineStyle({255, 255}, output);
    }

    bool openPreserving(std::string &output) override
    {
        preserving = true;
        dirty.fill(false);
        configurePreserving(output);
        return true;
    }

    void resynchronize(std::string &output) override
    {
        suspendCursor(output);
        if (preserving)
        {
            configurePreserving(output);
        }
        else
        {
            open(output);
        }
    }
    void close(std::string &output) override
    {
        cursor.end(output);
        output.push_back('\r');
    }
    void clear(std::string &output) override
    {
        suspendCursor(output);
        output.push_back('~');
        writeShadow(0, 0, profile.raster.x, profile.raster.y, 0);
        releasingRamp = ramp.has_value();
    }
    void polyline(const std::vector<Gpoint> &points, Gint lineType,
        Gint color, std::string &output, [[maybe_unused]] Gfloat widthScale) override
    {
        if (points.size() < 2)
        {
            return;
        }
        const Glimit bounds{0, profile.raster.x - 1.0f, 0, profile.raster.y - 1.0f};
        gks::forEachClippedPolyline(points, bounds, [&](const std::vector<Gpoint> &path) {
            suspendCursor(output);
            selectColor(color, output);
            if (path.size() == 2 && lineType == GLN_DOTTED)
            {
                selectLineStyle({0xaa, 255}, output);
                drawPath(path, output);
            }
            else if (path.size() == 2 && lineType == GLN_DASHED)
            {
                selectLineStyle({0x0f, 85}, output);
                drawPath(path, output);
            }
            else
            {
                selectLineStyle({255, 255}, output);
                gks::forEachDashedPolyline(path, lineType,
                    [&](const std::vector<Gpoint> &run) { drawPath(run, output); });
            }
        });
    }

    bool tryNativePolyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint color, const Glimit *clip, std::string &output) override
    {
        if (lineType == GLN_DOTTED || lineType == GLN_DASHED)
        {
            return drawTexturePath(points, transform, lineType, color, clip, output);
        }
        if (!antialiasing || lineType != GLN_SOLID || color != antialiasing->baseIndex
            || points.size() < 2)
        {
            return false;
        }
        const Gfloat scale = gks::workstationScale(transform);
        if (!(scale > 0) || !std::isfinite(scale))
        {
            return false;
        }

        constexpr Gint fringe = 2;
        const Gfloat margin = fringe / scale;
        const auto inside = [margin](const Glimit &bounds, const Gpoint &point) {
            return point.x >= bounds.xmin + margin && point.x <= bounds.xmax - margin
                && point.y >= bounds.ymin + margin && point.y <= bounds.ymax - margin;
        };
        Position lower{profile.raster.x, profile.raster.y};
        Position upper{};
        std::vector<Gpoint> path;
        path.reserve(points.size());
        for (const Gpoint &vertex : points)
        {
            if (!inside(transform.w, vertex) || (clip && !inside(*clip, vertex)))
            {
                return false;
            }
            const Gpoint device = gks::mapWorkstationPoint(vertex, transform, scale);
            if (!(device.x >= fringe && device.x <= profile.raster.x - 1 - fringe
                && device.y >= fringe && device.y <= profile.raster.y - 1 - fringe))
            {
                return false;
            }
            const Position pixel = point(device);
            lower = {std::min(lower[0], pixel[0] - fringe), std::min(lower[1], pixel[1] - fringe)};
            upper = {std::max(upper[0], pixel[0] + fringe), std::max(upper[1], pixel[1] + fringe)};
            path.push_back(device);
        }
        if (uniformColor(lower, upper) != antialiasing->backgroundIndex
            || !prepareRamp(*antialiasing))
        {
            return false;
        }

        suspendCursor(output);
        selectColor(color, output);
        selectLineStyle({255, 255}, output);
        selectRamp(*antialiasing, output);
        drawPath(path, output, true);
        shadow.forget(lower[0], lower[1], upper[0] + 1, upper[1] + 1);
        return true;
    }

    bool drawMarker(const Gpoint &center, Gint type, Gint color, std::string &output) override
    {
        constexpr Gint radius = static_cast<Gint>(gks::nominalMarkerRadius);
        if (type == GMK_PLUS && supportsGlyphCache())
        {
            const Position middle = point(center);
            const Position origin{middle[0] - radius, middle[1] - radius};
            AedGlyphBitmap glyph({2 * radius + 1, 2 * radius + 1}, color);
            for (Gint offset = 0; offset < glyph.size.x; ++offset)
            {
                glyph.mark(radius, offset);
                glyph.mark(offset, radius);
            }
            if (glyphFits(glyph, origin) && canCacheGlyph(glyph))
            {
                drawGlyph(glyph, origin, output);
                return true;
            }
        }
        if (type != GMK_DOT && type != GMK_CIRCLE)
        {
            return false;
        }
        return drawNativeMarker(center, color, type == GMK_CIRCLE ? radius : 0, output);
    }

    bool drawScaledMarker(const Gpoint &center, Gint type, Gint color, Gfloat radius,
        std::string &output) override
    {
        return profile.model == gks::aed::Model::Aed1024 && type == GMK_CIRCLE
            && radius >= 1 && radius <= 127 && std::round(radius) == radius
            && drawNativeMarker(center, color, static_cast<Gint>(radius), output);
    }

    bool nativeGdpFill(const gks::GdpPath &curve, const Gtran &transform, const gks::FillArea &area,
        std::string &output) override
    {
        if (curve.identifier == GGDP_AED_BOUNDARY_FILL)
        {
            return drawBoundaryFill(curve, transform, area, output);
        }
        const bool solid = area.interior == GSOLID;
        if ((!solid && area.interior != GHOLLOW) || !gks::gdpBoundsWithin(curve, transform.w)
            || (area.clip && !gks::gdpBoundsWithin(curve, *area.clip)))
        {
            return false;
        }
        if (curve.identifier == GGDP_RING)
        {
            return solid && profile.model == gks::aed::Model::Aed1024
                && drawNativeRing(curve, transform, area.colorIndex, output);
        }
        const std::optional<gks::AxisAlignedGdp> ellipse = gks::axisAlignedGdp(curve);
        if (!ellipse)
        {
            return false;
        }
        const Gfloat scale = gks::workstationScale(transform);
        const Gpoint center = gks::mapWorkstationPoint(curve.center, transform, scale);
        const double xRadius = std::round(ellipse->radiusX * scale);
        const double yRadius = std::round(ellipse->radiusY * scale);
        if (!solid && curve.identifier == GGDP_ELLIPSE && profile.model != gks::aed::Model::Aed512)
        {
            // Both manuals give overall axis sizes in the ELP ellipse examples.
            return drawNativeEllipse(center, std::round(ellipse->radiusX * scale * 2),
                std::round(ellipse->radiusY * scale * 2), area.colorIndex, output);
        }
        if (curve.identifier != GGDP_CIRCLE || std::abs(ellipse->radiusX - ellipse->radiusY)
            > 8 * std::numeric_limits<Gfloat>::epsilon() * ellipse->radiusX
            || xRadius < 1 || xRadius > 127)
        {
            return false;
        }
        const Gint radius = static_cast<Gint>(xRadius);
        return solid ? fillNativeCircle(center, radius, area.colorIndex, output)
                     : drawNativeMarker(center, area.colorIndex, radius, output);
    }

    bool drawCachedStrokeText(const gks::Text &text, const Gtran &transform,
        Gextent &extent, std::string &output) const
    {
        if (!supportsGlyphCache() || text.font.prec != GP_STROKE || gks::usesGliFilledFont(text)
            || text.path != GTP_RIGHT || (text.alignment.hor != GAH_LEFT
                && text.alignment.hor != GAH_NORMAL)
            || text.base.y != 0 || text.base.x <= 0 || text.up.x != 0 || text.up.y <= 0
            || text.string.empty() || text.string.size() > 32)
        {
            return false;
        }
        const Gfloat scale = gks::workstationScale(transform);
        if (!(scale > 0) || !std::isfinite(scale))
        {
            return false;
        }

        std::vector<AedGlyphPlacement> placements;
        gks::Text character = text;
        for (Gchar value : text.string)
        {
            character.string.assign(1, value);
            if (value != ' ')
            {
                std::optional<AedGlyphPlacement> glyph = rasterizeStrokeGlyph(character, transform, scale);
                if (!glyph || !glyphFits(glyph->bitmap, glyph->origin))
                {
                    return false;
                }
                placements.push_back(std::move(*glyph));
            }
            character.anchor = gks::strokeTextExtent(character).concat;
        }
        if (placements.empty() || !canCacheGlyphs(placements))
        {
            return false;
        }

        for (const AedGlyphPlacement &glyph : placements)
        {
            drawGlyph(glyph.bitmap, glyph.origin, output);
        }
        extent = gks::strokeTextExtent(text);
        return true;
    }

    std::optional<AedGlyphPlacement> rasterizeStrokeGlyph(const gks::Text &character,
        const Gtran &transform, Gfloat scale) const
    {
        const auto inside = [](const Gpoint &vertex, const Glimit &bounds) {
            return vertex.x >= bounds.xmin && vertex.x <= bounds.xmax
                && vertex.y >= bounds.ymin && vertex.y <= bounds.ymax;
        };
        const Glimit raster{0, profile.raster.x - 1.0f, 0, profile.raster.y - 1.0f};
        Position lower{profile.raster.x, profile.raster.y};
        Position upper{};
        bool clipped = false;
        std::vector<std::vector<Position>> strokes;
        gks::forEachTextStroke(character, [&](const std::vector<Gpoint> &path) {
            if (clipped || path.size() < 2)
            {
                return;
            }
            std::vector<Position> &stroke = strokes.emplace_back();
            stroke.reserve(path.size());
            for (const Gpoint &vertex : path)
            {
                const Gpoint device = gks::mapWorkstationPoint(vertex, transform, scale);
                if (!inside(device, raster) || !inside(vertex, transform.w)
                    || (character.clip && !inside(vertex, *character.clip)))
                {
                    clipped = true;
                    return;
                }
                const Position pixel = point(device);
                lower = {std::min(lower[0], pixel[0]), std::min(lower[1], pixel[1])};
                upper = {std::max(upper[0], pixel[0]), std::max(upper[1], pixel[1])};
                stroke.push_back(pixel);
            }
        });

        const Gipoint size{upper[0] - lower[0] + 1, upper[1] - lower[1] + 1};
        if (clipped || strokes.empty() || size.x > 16 || size.y > 16)
        {
            return std::nullopt;
        }

        AedGlyphBitmap glyph(size, character.colorIndex);
        for (const std::vector<Position> &stroke : strokes)
        {
            for (std::size_t index = 1; index < stroke.size(); ++index)
            {
                markGlyphStroke(glyph, lower, stroke[index - 1], stroke[index]);
            }
        }
        return AedGlyphPlacement{lower, std::move(glyph)};
    }

    static void markGlyphStroke(AedGlyphBitmap &glyph, Position origin, Position start, Position end)
    {
        const Gint dx = end[0] - start[0];
        const Gint dy = end[1] - start[1];
        const Gint length = std::max(std::abs(dx), std::abs(dy));
        for (Gint step = 0; step <= length; ++step)
        {
            const double fraction = static_cast<double>(step) / std::max(1, length);
            const Gint x = static_cast<Gint>(std::lround(start[0] + dx * fraction)) - origin[0];
            const Gint y = static_cast<Gint>(std::lround(start[1] + dy * fraction)) - origin[1];
            glyph.mark(x, y);
        }
    }

    bool canCacheGlyphs(const std::vector<AedGlyphPlacement> &placements) const
    {
        std::vector<const AedGlyphBitmap *> needed;
        for (const AedGlyphPlacement &glyph : placements)
        {
            if (findGlyph(glyph.bitmap) == glyphs.cend()
                && std::none_of(needed.begin(), needed.end(),
                    [&](const AedGlyphBitmap *bitmap) { return bitmap->matches(glyph.bitmap); }))
            {
                needed.push_back(&glyph.bitmap);
            }
        }
        return glyphs.size() + needed.size() <= glyphCapacity;
    }

    bool supportsGlyphCache() const
    {
        return profile.model == gks::aed::Model::Aed1024 && !preserving;
    }

    bool glyphFits(const AedGlyphBitmap &glyph, Position origin) const
    {
        const Position upper{origin[0] + glyph.size.x - 1, origin[1] + glyph.size.y - 1};
        // A DSF mask can add planes to an existing pixel. Require a zero underlay.
        return glyph.color > 0 && glyph.color <= 255 && uniformColor(origin, upper) == 0;
    }

    std::vector<AedGlyphSlot>::const_iterator findGlyph(const AedGlyphBitmap &glyph) const
    {
        return std::find_if(glyphs.cbegin(), glyphs.cend(),
            [&](const AedGlyphSlot &slot) { return slot.bitmap.matches(glyph); });
    }

    bool canCacheGlyph(const AedGlyphBitmap &glyph) const
    {
        return glyphs.size() < glyphCapacity || findGlyph(glyph) != glyphs.cend();
    }

    void drawGlyph(const AedGlyphBitmap &glyph, Position origin, std::string &output) const
    {
        suspendCursor(output);
        const std::vector<AedGlyphSlot>::const_iterator found = findGlyph(glyph);
        const Gint slot = static_cast<Gint>(found - glyphs.cbegin()) + 1;
        if (found == glyphs.cend())
        {
            glyphs.push_back({glyph, false});
        }
        AedGlyphSlot &definition = glyphs[slot - 1];
        if (!definition.defined)
        {
            output.push_back('7'); // DSF
            gks::aed::appendByte(output, slot);
            gks::aed::appendByte(output, glyph.size.x);
            gks::aed::appendByte(output, glyph.size.y);
            gks::aed::appendByte(output, glyph.color);
            output.append(glyph.bytes.begin(), glyph.bytes.end());
            output.push_back('\0');
            definition.defined = true;
        }

        move(origin, output);
        output.push_back('8'); // WSF
        gks::aed::appendByte(output, slot);
        output.append(3, '\0'); // no cursor advance, then end the string
        for (Gint y = 0; y < glyph.size.y; ++y)
        {
            for (Gint x = 0; x < glyph.size.x; ++x)
            {
                if (glyph.marked(x, y))
                {
                    writeShadow(origin[0] + x, origin[1] + y,
                        origin[0] + x + 1, origin[1] + y + 1, glyph.color);
                }
            }
        }
    }

    bool drawBoundaryFill(const gks::GdpPath &seed, const Gtran &transform,
        const gks::FillArea &area, std::string &output)
    {
        const Gint boundary = seed.boundaryColor;
        if (boundary < 0 || static_cast<std::size_t>(boundary) >= profile.colors || area.clip
            || !gks::gdpBoundsWithin(seed, transform.w))
        {
            return false;
        }
        const Gfloat scale = gks::workstationScale(transform);
        const Gpoint device = gks::mapWorkstationPoint(seed.center, transform, scale);
        if (!(device.x >= 0 && device.x <= profile.raster.x - 1
            && device.y >= 0 && device.y <= profile.raster.y - 1))
        {
            return false;
        }

        suspendCursor(output);
        move(point(device), output);
        selectColor(area.colorIndex, output);
        output.push_back('B');
        gks::aed::appendByte(output, boundary);
        // Coverage depends on the existing pixels and open boundaries.
        shadow.invalidate();
        cap = {};
        return true;
    }

    bool drawNativeRing(const gks::GdpPath &curve, const Gtran &transform,
        Gint color, std::string &output)
    {
        const Gfloat scale = gks::workstationScale(transform);
        constexpr double tolerance = 0.01;
        const double radius = std::hypot(curve.axisX.x, curve.axisX.y) * scale;
        const double otherRadius = std::hypot(curve.axisY.x, curve.axisY.y) * scale;
        const double dot = static_cast<double>(curve.axisX.x) * curve.axisY.x
            + static_cast<double>(curve.axisX.y) * curve.axisY.y;
        const double inner = radius * curve.innerRadiusRatio;
        const double roundedOuter = std::round(radius);
        const double roundedInner = std::round(inner);
        if (!(roundedInner >= 1 && roundedOuter <= 127 && roundedInner < roundedOuter)
            || std::abs(radius - roundedOuter) > tolerance
            || std::abs(inner - roundedInner) > tolerance
            || std::abs(radius - otherRadius) > tolerance
            || std::abs(dot) * scale * scale > tolerance * radius)
        {
            return false;
        }
        const Gpoint center = gks::mapWorkstationPoint(curve.center, transform, scale);
        const Gint outer = static_cast<Gint>(roundedOuter);
        if (center.x < outer || center.y < outer || center.x > profile.raster.x - 1 - outer
            || center.y > profile.raster.y - 1 - outer)
        {
            return false;
        }
        const Position position = point(center);
        if (std::abs(center.x - position[0]) > tolerance || std::abs(center.y - position[1]) > tolerance)
        {
            return false;
        }

        suspendCursor(output);
        move(position, output);
        selectColor(color, output);
        selectLineStyle({255, 255}, output);
        for (Gint ring = outer; ring >= static_cast<Gint>(roundedInner); --ring)
        {
            output.push_back('n'); // DFC draws contiguous one-pixel rings.
            gks::aed::appendByte(output, ring);
        }
        shadow.forget(position[0] - outer, position[1] - outer,
            position[0] + outer + 1, position[1] + outer + 1);
        return true;
    }

    bool fillNativeCircle(const Gpoint &center, Gint radius, Gint color, std::string &output)
    {
        const Position position = point(center);
        if (center.x != position[0] || center.y != position[1] || radius < 2)
        {
            return false;
        }
        const Position lower{position[0] - radius, position[1] - radius};
        const Position upper{position[0] + radius, position[1] + radius};
        const std::optional<Gint> background = uniformColor(lower, upper);
        if (!background || *background == color || !drawNativeMarker(center, color, radius, output))
        {
            return false;
        }
        // The circle is a closed boundary in the selected fill color.
        output.push_back('B');
        gks::aed::appendByte(output, color);
        cap.outputCompleted(false);
        return true;
    }

    bool drawNativeEllipse(const Gpoint &center, double width, double height,
        Gint color, std::string &output)
    {
        if (width < 1 || width > 255 || height < 1 || height > 255)
        {
            return false;
        }
        const double ratio = std::min(width, height) / std::max(width, height);
        const Gint shape = static_cast<Gint>(std::lround(255 * ratio * ratio));
        if (shape < 1 || shape > 128)
        {
            return false;
        }
        const Gint x = static_cast<Gint>(std::ceil(width / 2));
        const Gint y = static_cast<Gint>(std::ceil(height / 2));
        const Position position = point(center);
        if (position[0] < x || position[0] >= profile.raster.x - x
            || position[1] < y || position[1] >= profile.raster.y - y)
        {
            return false;
        }
        suspendCursor(output);
        move(position, output);
        selectColor(color, output);
        selectLineStyle({255, 255}, output);
        output.append("+\"");
        gks::aed::appendByte(output, static_cast<Gint>(width));
        gks::aed::appendByte(output, static_cast<Gint>(height));
        gks::aed::appendByte(output, shape);
        // Require an explicit current access position on the next draw.
        cap = {};
        shadow.forget(position[0] - x, position[1] - y,
            position[0] + x + 1, position[1] + y + 1);
        return true;
    }

    bool drawNativeMarker(const Gpoint &center, Gint color, Gint radius, std::string &output)
    {
        const Position position = point(center);
        const Gint margin = radius;
        if (position[0] < margin || position[0] >= profile.raster.x - margin
            || position[1] < margin || position[1] >= profile.raster.y - margin)
        {
            return false;
        }
        suspendCursor(output);
        move(position, output);
        if (radius == 0)
        {
            output.push_back('T');
            gks::aed::appendByte(output, static_cast<unsigned int>(color));
            writeShadow(position[0], position[1], position[0] + 1, position[1] + 1, color);
        }
        else
        {
            selectColor(color, output);
            selectLineStyle({255, 255}, output);
            output.push_back('O');
            gks::aed::appendByte(output, radius);
            shadow.forget(position[0] - radius, position[1] - radius,
                position[0] + radius + 1, position[1] + radius + 1);
        }
        return true;
    }

    bool supportsDotBatch() const override { return profile.model == gks::aed::Model::Aed1024; }

    void drawDots(const std::vector<Gpoint> &positions, Gint color, std::string &output) override
    {
        for (std::size_t first = 0; first < positions.size();)
        {
            drawNativeMarker(positions[first], color, 0, output);
            Position previous = point(positions[first]);
            std::string steps;
            std::size_t next = first + 1;
            for (; next < positions.size(); ++next)
            {
                const Position current = point(positions[next]);
                if (!appendPixelStep(steps, previous, current))
                {
                    break;
                }
                previous = current;
            }
            const std::size_t count = next - first - 1;
            const std::size_t overhead = graphicsColor.current() == color ? 3 : 5;
            if (overhead + steps.size() < count * 6)
            {
                selectColor(color, output);
                output.push_back('k');
                output += steps;
                output.append(2, '\0');
                cap.select(previous);
                for (std::size_t i = first + 1; i < next; ++i)
                {
                    const Position pixel = point(positions[i]);
                    writeShadow(pixel[0], pixel[1], pixel[0] + 1, pixel[1] + 1, color);
                }
                first = next;
            }
            else
            {
                ++first;
            }
        }
    }

    void setLocatorPromptEchoType(Gint type) { cursor.setLocatorPromptEchoType(type); }

    GError setAntialiasing(const Gaedantialias &options)
    {
        if (!profile.indexedExtensions || preserving)
        {
            return GERROR_ESCAPE_NOT_SUPPORTED;
        }
        if (options.firstRampIndex == 0)
        {
            antialiasing.reset();
            return GERROR_NONE;
        }
        if (planes && (planes->writable != defaultPlaneMask() || planes->visible != defaultPlaneMask()))
        {
            return GERROR_ESCAPE_NOT_SUPPORTED;
        }
        if (options.baseIndex < 0 || options.baseIndex > 7 || options.backgroundIndex < 0
            || options.backgroundIndex >= options.firstRampIndex
            || options.firstRampIndex < 128 || options.firstRampIndex > 240
            || options.baseIndex == options.backgroundIndex
            || uniformColor({0, 0}, {profile.raster.x - 1, profile.raster.y - 1})
                != options.backgroundIndex)
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }
        antialiasing = options;
        return GERROR_NONE;
    }

    bool supportsRequests() const override { return true; }
    bool supportsContinuousInput() const override { return true; }
    bool pollsNativeEvents() const override { return true; }
    bool staysArmedAfterTrigger() const override { return profile.indexedExtensions; }

    void pollInput(std::string &output) override
    {
        cursor.poll(output);
    }

    void beginInput(const gks::InputPrompt &prompt, std::string &output) override
    {
        cursor.begin(prompt, output);
        if (profile.model != gks::aed::Model::Aed1024 || cursor.controlsGraphicsCursor())
        {
            cap.outputCompleted(false);
        }
    }

    std::optional<gks::InputEvent> decodeInput(std::string &bytes, std::string &output) override
    {
        return cursor.decode(bytes, output);
    }

    void endInput(std::string &output) override
    {
        const bool invalidateCap = profile.model != gks::aed::Model::Aed1024
            || cursor.controlsGraphicsCursor();
        cursor.end(output);
        if (invalidateCap)
        {
            cap.outputCompleted(false);
        }
    }

    gks::ColorRead readColors(gks::TerminalByteSink &sink, Gint first, std::size_t count,
        Gcobundl *colors) const override
    {
        using gks::ColorRead;
        if (!profile.indexedExtensions)
        {
            return ColorRead::Unavailable;
        }
        if (first < 0 || first >= static_cast<Gint>(sent.size()) || !colors || count == 0
            || count > sent.size() - static_cast<std::size_t>(first))
        {
            return ColorRead::Failed;
        }
        std::string reply(count * 3, '\0');
        for (std::size_t offset = 0; offset < count;)
        {
            const std::size_t index = first + offset;
            if (blinkSettings[index])
            {
                std::copy(sent[index].begin(), sent[index].end(), reply.data() + offset * 3);
                ++offset;
                continue;
            }
            const auto next = std::find_if(blinkSettings.begin() + index,
                blinkSettings.begin() + first + count,
                [](const std::optional<Blink> &entry) { return entry.has_value(); });
            const std::size_t transfer = std::min<std::size_t>(255,
                static_cast<std::size_t>(next - (blinkSettings.begin() + index)));
            std::string command;
            gks::aed::appendByte(command, 0x81); // RCT in eight-bit command mode.
            gks::aed::appendByte(command, static_cast<unsigned int>(first + offset));
            gks::aed::appendByte(command, static_cast<unsigned int>(transfer));
            if (!gks::writeTerminalBytes(sink, command)
                || !readExact(sink, reply.data() + offset * 3, transfer * 3))
            {
                return ColorRead::Failed;
            }
            offset += transfer;
        }
        for (std::size_t index = 0; index < count; ++index)
        {
            const char *rgb = reply.data() + index * 3;
            colors[index] = {gks::aed::byte(rgb[0]) / 255.0f, gks::aed::byte(rgb[1]) / 255.0f,
                gks::aed::byte(rgb[2]) / 255.0f};
        }
        return ColorRead::Complete;
    }

    bool supportsDevicePixelReadback(Gpixelformat format) const override
    {
        return format == GPIXEL_INDEX;
    }

    bool supportsPixelReadback() const override { return true; }
    bool canReadPixelsFromStream(bool inputActive, bool outputPending) const override
    {
        return (!inputActive || cursor.canReadPixels())
            && (!outputPending || !profile.indexedExtensions);
    }

    bool readPixels(Gipoint upperLeft, Gipoint dimensions, Gint *indices,
        std::size_t stride) const override
    {
        return validRead(upperLeft, dimensions, indices, stride)
            && shadow.read(upperLeft, dimensions, indices, stride);
    }

    bool readPixelsFromStream(gks::TerminalByteSink &sink, Gipoint upperLeft,
        Gipoint dimensions, Gint *indices, std::size_t stride) const override
    {
        if (!validRead(upperLeft, dimensions, indices, stride))
        {
            return false;
        }
        if (dimensions.x != 1 || dimensions.y != 1)
        {
            return readArea(sink, upperLeft, dimensions, indices, stride);
        }
        std::string command;
        suspendCursor(command);
        const std::optional<Position> previous = cap.current();
        move({upperLeft.x, upperLeft.y}, command);
        command.push_back('Y');
        if (!writeQuery(sink, command))
        {
            return false;
        }
        char pixel = 0;
        const bool received = readExact(sink, &pixel, 1);
        if (!received)
        {
            cap.outputCompleted(false);
        }
        if (profile.indexedExtensions && !restoreReadPosition(sink, previous))
        {
            return false;
        }
        if (!received)
        {
            return false;
        }
        *indices = static_cast<unsigned char>(pixel);
        return true;
    }

    bool supportsVectorFill() const override { return true; }

    bool nativeFillArea(const gks::FillArea &area, const Gtran &transform,
        std::string &output) override
    {
        if (area.interior == GSOLID && !gks::isAxisAlignedRectangle(area.points))
        {
            return fillSolidPolygon(area, transform, output);
        }
        const bool patterned = profile.indexedExtensions
            && area.interior == GPATTERN && area.indexedPattern;
        if ((area.interior != GSOLID && !patterned) || !gks::isAxisAlignedRectangle(area.points))
        {
            return false;
        }
        const Gfloat scale = gks::workstationScale(transform);
        if (!(scale > 0) || !std::isfinite(scale))
        {
            return false;
        }
        const Gpoint &a = area.points[0];
        const Gpoint &b = area.points[2];
        const Glimit &clip = area.clip ? *area.clip : transform.w;
        const Gpoint lower = gks::mapWorkstationPoint({
            std::max({std::min(a.x, b.x), clip.xmin, transform.w.xmin}),
            std::max({std::min(a.y, b.y), clip.ymin, transform.w.ymin})}, transform, scale);
        const Gpoint upper = gks::mapWorkstationPoint({
            std::min({std::max(a.x, b.x), clip.xmax, transform.w.xmax}),
            std::min({std::max(a.y, b.y), clip.ymax, transform.w.ymax})}, transform, scale);
        const Gfloat left = std::ceil(std::max(0.0f, lower.x));
        const Gfloat bottom = std::ceil(std::max(0.0f, lower.y));
        const Gfloat right = std::floor(std::min(profile.raster.x - 1.0f, upper.x));
        Gfloat top = std::floor(std::min(profile.raster.y - 1.0f, upper.y));
        if (patterned)
        {
            const Gpoint uncropped = gks::mapWorkstationPoint({a.x, std::max(a.y, b.y)},
                transform, scale);
            top = std::min(top, std::ceil(uncropped.y) - 1);
        }
        if (left > right || bottom > top)
        {
            return true;
        }
        const Position first = point({left, bottom});
        const Position last = point({right, top});
        if (patterned)
        {
            return fillStipple(area, transform, scale, first, last, output);
        }
        fillRectangle(first, last, area.colorIndex, output);
        return true;
    }

    void drawCellArray(const gks::CellArray &array, const Gtran &transform,
        std::string &output) override
    {
        const Gint width = profile.raster.x;
        std::vector<Gint> pixels(static_cast<std::size_t>(width) * profile.raster.y, -1);
        gks::forEachRasterCell(array, transform, {width, profile.raster.y},
            [&](const gks::CellPixelRect &cell, Gint color) {
                for (Gint row = cell.top; row < cell.bottom; ++row)
                {
                    std::fill_n(pixels.data() + row * width + cell.left, cell.width(), color);
                }
                writeShadow(cell.left, profile.raster.y - cell.bottom, cell.right, profile.raster.y - cell.top, color);
            });
        for (Gint row = 0; row < profile.raster.y; ++row)
        {
            const Gint *first = pixels.data() + row * width;
            const Gint *last = first + width;
            if (profile.indexedExtensions)
            {
                const Gint rows = writeRepeatedRows(first, profile.raster.y - row, output);
                if (rows > 1)
                {
                    row += rows - 1;
                    continue;
                }
            }
            for (const Gint *pixel = first; pixel != last;)
            {
                const Gint *start = std::find_if(pixel, last, [](Gint color) { return color >= 0; });
                if (start == last)
                {
                    break;
                }
                pixel = std::find(start, last, -1);
                writeRow({static_cast<Gint>(start - first), profile.raster.y - 1 - row},
                    start, pixel, output);
            }
        }
    }

    bool supportsStrokeText() const override { return true; }

    bool graphicText(const gks::Text &text, const Gtran &transform, Gextent &extent,
        std::string *output) const override
    {
        if (output && drawCachedStrokeText(text, transform, extent, *output))
        {
            return true;
        }
        const bool usesMargins = profile.model == gks::aed::Model::Aed1024;
        const std::optional<Label> label = realizeLabel(text, transform, profile.raster,
            usesMargins, extent);
        if (!label)
        {
            return false;
        }
        // CR moves to the left margin. The programmable range starts at 1.
        if (usesMargins && label->origin[0] == 0)
        {
            return false;
        }
        if (output)
        {
            suspendCursor(*output);
            const std::optional<Position> previous = cap.current();
            const LabelFont &font = *label->font;
            selectColor(text.colorIndex, *output);
            if (alphaFont.select({label->font, label->advance}))
            {
                output->push_back('^');
                output->push_back(font.size);
                output->push_back(font.font);
                gks::aed::appendByte(*output, label->advance);
                gks::aed::appendByte(*output, font.cellHeight);
                output->push_back('L');
            }
            if (usesMargins)
            {
                appendMargins(label->origin[0], profile.raster.x - 1, *output);
            }
            move(label->origin, *output);
            output->push_back('\r');
            output->append(text.string).push_back('\x1b');
            if (usesMargins)
            {
                appendMargins(0, 0, *output);
            }
            cap.select({label->finish, label->origin[1]});
            if (previous)
            {
                move(*previous, *output);
            }
            shadow.forget(label->origin[0], label->origin[1], label->finish,
                label->origin[1] + font.cellHeight);
        }
        return true;
    }

    bool usesSoftwareLineWidths() const override { return true; }

    bool strokePolyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint color, Gfloat width, const Glimit *clip, std::string &output) override
    {
        return gks::strokeTerminalPolyline(points, transform, lineType, width, clip,
            {profile.raster.x, profile.raster.y}, gks::aed512MaxLineWidth,
            [&](const gks::CellPixelRect &span) {
                const Gfloat y = static_cast<Gfloat>(profile.raster.y - 1 - span.top);
                polyline({{static_cast<Gfloat>(span.left), y},
                    {static_cast<Gfloat>(span.right - 1), y}}, GLN_SOLID, color, output, 1.0f);
            });
    }

private:
    void suspendCursor(std::string &output) const
    {
        if (cursor.disarmEcho(output))
        {
            cap.outputCompleted(false);
        }
    }

    bool readArea(gks::TerminalByteSink &sink, Gipoint upperLeft, Gipoint dimensions,
        Gint *indices, std::size_t stride) const
    {
        const std::size_t count = static_cast<std::size_t>(dimensions.x) * dimensions.y;
        const bool useRuns = shouldReadRuns(upperLeft, dimensions, count);
        std::string command;
        suspendCursor(command);
        const std::optional<Position> previous = cap.current();
        move({upperLeft.x, upperLeft.y}, command);
        command.push_back('r');
        gks::aed::appendPoint(command, {upperLeft.x + dimensions.x - 1,
            upperLeft.y - dimensions.y + 1});
        command.push_back(useRuns ? 'a' : 't');
        if (!writeQuery(sink, command))
        {
            return false;
        }

        std::string pixels(count, '\0');
        const bool received = useRuns ? readRuns(sink, pixels)
            : readExact(sink, pixels.data(), pixels.size());
        cap.outputCompleted(false);
        if (!restoreReadPosition(sink, previous) || !received)
        {
            return false;
        }
        for (Gint row = 0; row < dimensions.y; ++row)
        {
            const char *first = pixels.data() + static_cast<std::size_t>(row) * dimensions.x;
            std::transform(first, first + dimensions.x, indices + row * stride,
                [](char pixel) { return static_cast<unsigned char>(pixel); });
        }
        return true;
    }

    bool shouldReadRuns(Gipoint upperLeft, Gipoint dimensions, std::size_t count) const
    {
        if (count <= 8)
        {
            return false;
        }
        if (profile.model != gks::aed::Model::Aed1024)
        {
            return true;
        }
        // The shadow estimates wire size only. Replies always come from the device.
        std::vector<Gint> pixels(count);
        if (!shadow.read(upperLeft, dimensions, pixels.data(), dimensions.x))
        {
            return true;
        }
        return encodePixelRuns(pixels.data(), pixels.data() + count).size() + 1 < count;
    }

    bool restoreReadPosition(gks::TerminalByteSink &sink, const std::optional<Position> &previous) const
    {
        if (!previous)
        {
            return true;
        }
        std::string command;
        move(*previous, command);
        return writeQuery(sink, command);
    }

    static bool readRuns(gks::TerminalByteSink &sink, std::string &pixels)
    {
        std::size_t offset = 0;
        bool fits = true;
        // Even a worst-case valid image contains at most one run per pixel.
        for (std::size_t run = 0; run <= pixels.size(); ++run)
        {
            char length = 0;
            if (!readExact(sink, &length, 1))
            {
                return false;
            }
            if (length == 0)
            {
                return fits && offset == pixels.size();
            }
            const unsigned count = static_cast<unsigned char>(length);
            char pixel = 0;
            if (!readExact(sink, &pixel, 1))
            {
                return false;
            }
            fits = fits && count <= pixels.size() - offset;
            if (fits)
            {
                std::fill_n(pixels.data() + offset, count, pixel);
                offset += count;
            }
        }
        return false;
    }

    bool validRead(Gipoint upperLeft, Gipoint dimensions, const Gint *indices,
        std::size_t stride) const
    {
        return indices && upperLeft.x >= 0 && upperLeft.y < profile.raster.y
            && dimensions.x > 0 && dimensions.x <= profile.raster.x - upperLeft.x
            && dimensions.y > 0 && upperLeft.y >= dimensions.y - 1
            && stride >= static_cast<std::size_t>(dimensions.x);
    }

    bool writeQuery(gks::TerminalByteSink &sink, const std::string &command) const
    {
        const bool written = gks::writeTerminalBytes(sink, command);
        cap.outputCompleted(written);
        return written;
    }

    static bool readExact(gks::TerminalByteSink &sink, char *output, std::size_t length)
    {
        while (length > 0)
        {
            const gks::TerminalReadResult result = sink.readSome(output, length);
            if (result.status != gks::TerminalReadStatus::Data || result.count == 0
                || result.count > length)
            {
                return false;
            }
            output += result.count;
            length -= result.count;
        }
        return true;
    }

    Gint writeRepeatedRows(const Gint *row, Gint remainingRows, std::string &output)
    {
        if (remainingRows < 2)
        {
            return 1;
        }
        const Gint width = profile.raster.x;
        const Gint *last = row + width;
        const Gint *start = std::find_if(row, last, [](Gint color) { return color >= 0; });
        if (start == last)
        {
            return 1;
        }
        const Gint color = *start;
        const Gint *end = std::find(start, last, -1);
        const bool uniform = std::all_of(start, end, [color](Gint value) { return value == color; });
        if ((!uniform && profile.model != gks::aed::Model::Aed1024)
            || !std::all_of(end, last, [](Gint value) { return value == -1; }))
        {
            return 1;
        }
        Gint rows = 1;
        while (rows < remainingRows && std::equal(row, last, row + rows * width))
        {
            ++rows;
        }
        if (rows == 1)
        {
            return 1;
        }
        const Gint span = static_cast<Gint>(end - start);
        const std::string runs = encodePixelRuns(start, end);
        const std::size_t perRow = std::min(static_cast<std::size_t>(3 + span), 6 + runs.size());
        const std::size_t runLength = uniform ? 2 * ((span * rows + 254) / 255)
            : runs.size() * rows;
        if (10 + runLength >= (4 + perRow) * rows)
        {
            return 1;
        }

        suspendCursor(output);
        move({static_cast<Gint>(start - row), remainingRows - 1}, output);
        output.push_back('r');
        gks::aed::appendPoint(output, {static_cast<Gint>(end - row) - 1, remainingRows - rows});
        output.push_back('\\');
        if (uniform)
        {
            appendPixelRuns(output, span * rows, color);
        }
        else
        {
            for (Gint rowIndex = 0; rowIndex < rows; ++rowIndex)
            {
                output += runs;
            }
        }
        output.push_back('\0');
        cap.outputCompleted(false);
        return rows;
    }

    static void appendPixelRuns(std::string &output, Gint count, Gint color)
    {
        for (; count > 0; count -= 255)
        {
            gks::aed::appendByte(output, static_cast<unsigned int>(std::min(count, 255)));
            gks::aed::appendByte(output, static_cast<unsigned int>(color));
        }
    }

    static std::string encodePixelRuns(const Gint *first, const Gint *last)
    {
        std::string output;
        for (const Gint *pixel = first; pixel != last;)
        {
            const Gint color = *pixel;
            const Gint *end = std::find_if(pixel, last, [color](Gint next) { return next != color; });
            appendPixelRuns(output, static_cast<Gint>(end - pixel), color);
            pixel = end;
        }
        return output;
    }

    void writeRow(Position start, const Gint *first, const Gint *last, std::string &output)
    {
        suspendCursor(output);
        move(start, output);
        const unsigned int count = static_cast<unsigned int>(last - first);
        const std::string runs = encodePixelRuns(first, last);
        std::string alternate;
        if (runs.size() + 2 < count + 3)
        {
            for (std::size_t offset = 0; offset < runs.size();)
            {
                const char color = runs[offset + 1];
                Gint length = 0;
                do
                {
                    length += gks::aed::byte(runs[offset]);
                    offset += 2;
                } while (offset < runs.size() && runs[offset + 1] == color);
                while (length > 0)
                {
                    const Gint chunk = std::min(length, 254);
                    alternate.push_back(static_cast<char>(chunk));
                    alternate.push_back(color);
                    length -= chunk;
                }
            }
        }
        if (!alternate.empty() && alternate.size() + 2 < std::min<std::size_t>(runs.size() + 6, count + 3))
        {
            output.push_back('s');
            output.append(alternate).push_back('\0');
        }
        else if (runs.size() + 6 < count + 3)
        {
            output.push_back('r');
            gks::aed::appendPoint(output, {start[0] + static_cast<Gint>(count) - 1, start[1]});
            output.push_back('\\');
            output += runs;
            output.push_back('\0');
        }
        else
        {
            output.push_back('u');
            gks::aed::appendWord(output, count);
            for (const Gint *pixel = first; pixel != last; ++pixel)
            {
                gks::aed::appendByte(output, static_cast<unsigned int>(*pixel));
            }
        }
        // The next transfer sets its start explicitly.
        cap.outputCompleted(false);
    }

    bool fillSolidPolygon(const gks::FillArea &area, const Gtran &transform, std::string &output)
    {
        if (!profile.legacyDfp || area.points.size() < 3 || area.points.size() > 32767)
        {
            return false;
        }
        const Gfloat scale = gks::workstationScale(transform);
        if (!(scale > 0) || !std::isfinite(scale))
        {
            return false;
        }
        const auto contains = [](const Glimit &bounds, const Gpoint &pt) {
            return pt.x >= bounds.xmin && pt.x <= bounds.xmax
                && pt.y >= bounds.ymin && pt.y <= bounds.ymax;
        };
        const Glimit raster{0, profile.raster.x - 1.0f, 0, profile.raster.y - 1.0f};
        Position lower{profile.raster.x, profile.raster.y};
        Position upper{};
        std::vector<Position> vertices;
        vertices.reserve(area.points.size());
        for (const Gpoint &source : area.points)
        {
            const Gpoint device = gks::mapWorkstationPoint(source, transform, scale);
            if (!contains(transform.w, source) || (area.clip && !contains(*area.clip, source))
                || !contains(raster, device) || std::round(device.x) != device.x
                || std::round(device.y) != device.y)
            {
                return false;
            }
            const Position destination = point(device);
            if (vertices.empty() || vertices.back() != destination)
            {
                vertices.push_back(destination);
                lower = {std::min(lower[0], destination[0]), std::min(lower[1], destination[1])};
                upper = {std::max(upper[0], destination[0]), std::max(upper[1], destination[1])};
            }
        }
        if (vertices.front() == vertices.back())
        {
            vertices.pop_back();
        }
        if (vertices.size() < 3 || lower[0] == upper[0] || lower[1] == upper[1])
        {
            return false;
        }
        const std::optional<Gint> scratch = polygonScratch(lower, upper, area.colorIndex);
        if (!scratch)
        {
            return false;
        }

        suspendCursor(output);
        selectColor(area.colorIndex, output);
        selectLineStyle({255, 255}, output);
        // The legacy manual specifies the complete DFP command in 3DDDN.
        output += "G3DDDNDFP";
        appendDecimal(output, *scratch);
        appendDecimal(output, static_cast<Gint>(vertices.size()));
        for (const Position &vertex : vertices)
        {
            appendDecimal(output, vertex[0]);
            appendDecimal(output, vertex[1]);
        }
        output += "SEN1888N";
        cap.outputCompleted(false);
        shadow.forget(lower[0], lower[1], upper[0] + 1, upper[1] + 1);
        return true;
    }

    static void appendMargins(Gint left, Gint right, std::string &output)
    {
        output += "G3DDDNMAR";
        appendDecimal(output, left);
        appendDecimal(output, right);
        output += "SEN1888N";
    }

    static void appendDecimal(std::string &output, Gint value)
    {
        output += std::to_string(value);
        output.push_back('.');
    }

    std::optional<Gint> uniformColor(Position lower, Position upper) const
    {
        const Gipoint size{upper[0] - lower[0] + 1, upper[1] - lower[1] + 1};
        if (size.x <= 0 || size.y <= 0 || lower[0] < 0 || lower[1] < 0
            || upper[0] >= profile.raster.x || upper[1] >= profile.raster.y)
        {
            return std::nullopt;
        }
        std::vector<Gint> pixels(static_cast<std::size_t>(size.x) * size.y);
        if (!shadow.readQueued({lower[0], upper[1]}, size, pixels.data(), size.x)
            || !std::all_of(pixels.begin(), pixels.end(),
                [&](Gint pixel) { return pixel == pixels.front(); }))
        {
            return std::nullopt;
        }
        return pixels.front();
    }

    std::optional<Gint> polygonScratch(Position lower, Position upper, Gint color) const
    {
        const Gipoint size{upper[0] - lower[0] + 1, upper[1] - lower[1] + 1};
        std::vector<Gint> pixels(static_cast<std::size_t>(size.x) * size.y);
        if (!shadow.readQueued({lower[0], upper[1]}, size, pixels.data(), size.x))
        {
            return std::nullopt;
        }
        std::array<bool, 256> used{};
        used[static_cast<std::size_t>(color)] = true;
        for (Gint pixel : pixels)
        {
            used[static_cast<std::size_t>(pixel)] = true;
        }
        const auto free = std::find(used.rbegin(), used.rend(), false);
        if (free == used.rend())
        {
            return std::nullopt;
        }
        return static_cast<Gint>(used.rend() - free - 1);
    }

    void selectStipple(unsigned int slot, std::string &output)
    {
        if (stippleSelection.select(slot))
        {
            output.push_back('"');
            gks::aed::appendByte(output, slot);
        }
    }

    bool fillStipple(const gks::FillArea &area, const Gtran &transform, Gfloat scale,
        Position lower, Position upper, std::string &output)
    {
        const gks::RasterPattern grid = gks::realizeIndexedPattern(area, transform, scale, 0);
        if (grid.width != 8 || grid.height != 8)
        {
            return false;
        }
        const auto wrap = [](int value) { return (value % 8 + 8) % 8; };
        Stipple rows{};
        Gint foreground = 0;
        for (int y = 0; y < 8; ++y)
        {
            for (int x = 0; x < 8; ++x)
            {
                const Gint index = gks::indexedPatternColor(*area.indexedPattern, grid,
                    wrap(x - grid.xOrigin), wrap(-y - grid.yOrigin));
                if (index == 0)
                {
                    continue;
                }
                if (foreground != 0 && foreground != index)
                {
                    return false;
                }
                foreground = index;
                rows[y] |= static_cast<unsigned char>(0x80 >> x);
            }
        }
        if (profile.model == gks::aed::Model::Aed1024
            && (foreground == 0 || std::all_of(rows.begin(), rows.end(),
                [](unsigned char row) { return row == 0xff; })))
        {
            fillRectangle(lower, upper, foreground, output);
            return true;
        }

        const bool equalRows = std::all_of(rows.begin(), rows.end(),
            [&](unsigned char row) { return row == rows.front(); });
        if (foreground == 0 || (!equalRows && !profile.stippleBottomUp))
        {
            return false;
        }

        fillRectangle(lower, upper, 0, output);
        if (stipple.select(rows))
        {
            gks::aed::appendByte(output, 0x7f); // DSP in eight-bit command mode.
            gks::aed::appendByte(output, 1);
            for (unsigned char row : rows)
            {
                gks::aed::appendByte(output, row);
            }
        }
        selectStipple(1, output);
        emitRectangle(lower, upper, foreground, output);
        selectStipple(0, output);
        const Gint bandHeight = equalRows ? upper[1] - lower[1] + 1 : 1;
        for (Gint y = lower[1]; y <= upper[1]; y += bandHeight)
        {
            for (Gint x = lower[0]; x <= upper[0]; ++x)
            {
                if ((rows[y % 8] & (0x80 >> (x % 8))) != 0)
                {
                    writeShadow(x, y, x + 1, y + bandHeight, foreground);
                }
            }
        }
        return true;
    }

    void fillRectangle(Position lower, Position upper, Gint color, std::string &output)
    {
        emitRectangle(lower, upper, color, output);
        writeShadow(lower[0], lower[1], upper[0] + 1, upper[1] + 1, color);
    }

    void emitRectangle(Position lower, Position upper, Gint color, std::string &output)
    {
        suspendCursor(output);
        selectColor(color, output);
        move(lower, output);
        // The available 512/767 manual scan flags FRR as unverified.
        const std::optional<Position> start = profile.model == gks::aed::Model::Aed1024
            ? std::optional<Position>{lower} : std::nullopt;
        appendAddress(output, upper, start, 'o', ',');
        cap.select(upper);
    }

    void selectLineStyle(std::array<unsigned int, 2> style, std::string &output)
    {
        if (lineStyle.select(style))
        {
            output.push_back('1');
            gks::aed::appendByte(output, style[0]);
            gks::aed::appendByte(output, style[1]);
        }
    }

    static Position point(const Gpoint &position)
    {
        return {static_cast<Gint>(std::lround(position.x)),
            static_cast<Gint>(std::lround(position.y))};
    }

    void selectColor(Gint color, std::string &output) const
    {
        if (graphicsColor.select(color))
        {
            output.push_back('C');
            gks::aed::appendByte(output, static_cast<unsigned int>(color));
        }
    }

    using Blink = std::array<Gint, 5>;

    void appendBlink(std::string &output)
    {
        const std::array<Rgb, 256> base = effectivePalette();
        for (std::size_t index = 0; index < profile.colors; ++index)
        {
            if (!blinkSettings[index])
            {
                continue;
            }
            Blink wire = *blinkSettings[index];
            if (wire[3] == 0)
            {
                // Match the base in both phases. SBL documents positive
                // field counts and does not specify a disable opcode.
                wire = {base[index][0], base[index][1], base[index][2], 1, 1};
            }
            if (sentBlink[index].select(wire))
            {
                output.push_back('4');
                gks::aed::appendByte(output, static_cast<unsigned>(index));
                for (Gint operand : wire)
                {
                    gks::aed::appendByte(output, operand);
                }
            }
        }
    }

    std::array<std::optional<Blink>, 256> blinkSettings{};
    std::array<gks::TerminalAttribute<Blink>, 256> sentBlink;

    void move(Position position, std::string &output) const
    {
        const std::optional<Position> previous = cap.current();
        if (cap.select(position))
        {
            appendAddress(output, position, previous, 'Q', 'i');
        }
    }

    bool drawTexturePath(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint color, const Glimit *clip, std::string &output)
    {
        const Gfloat scale = gks::workstationScale(transform);
        if (points.size() < 3 || !(scale > 0) || !std::isfinite(scale))
        {
            return false;
        }
        const auto contains = [](const Glimit &bounds, const Gpoint &vertex) {
            return vertex.x >= bounds.xmin && vertex.x <= bounds.xmax
                && vertex.y >= bounds.ymin && vertex.y <= bounds.ymax;
        };
        const Glimit device{0, profile.raster.x - 1.0f, 0, profile.raster.y - 1.0f};
        const Gint period = lineType == GLN_DOTTED ? 2 : 16;
        std::vector<Gpoint> path;
        path.reserve(points.size());
        for (const Gpoint &vertex : points)
        {
            const Gpoint mapped = gks::mapWorkstationPoint(vertex, transform, scale);
            if (!contains(transform.w, vertex) || (clip && !contains(*clip, vertex))
                || !contains(device, mapped) || mapped.x != std::round(mapped.x)
                || mapped.y != std::round(mapped.y))
            {
                return false;
            }
            if (!path.empty())
            {
                const Gint dx = std::abs(static_cast<Gint>(mapped.x - path.back().x));
                const Gint dy = std::abs(static_cast<Gint>(mapped.y - path.back().y));
                if ((dx != 0 && dy != 0) || dx + dy == 0
                    || (path.size() + 1 != points.size() && (dx + dy) % period != 0))
                {
                    return false;
                }
            }
            path.push_back(mapped);
        }

        suspendCursor(output);
        selectColor(color, output);
        selectLineStyle(lineType == GLN_DOTTED ? std::array<unsigned int, 2>{0xaa, 255}
            : std::array<unsigned int, 2>{0x0f, 85}, output);
        // Each corner lands on the start of the same pattern.
        drawPath(path, output);
        return true;
    }

    void drawPath(const std::vector<Gpoint> &path, std::string &output, bool smooth = false)
    {
        selectAntialiasMode(smooth, output);
        const Position start = point(path.front());
        move(start, output);
        std::string relative;
        Position previous = start;
        for (std::size_t index = 1; index < path.size(); ++index)
        {
            const Position next = point(path[index]);
            if (!appendDelta(relative, previous, next))
            {
                flushVectorDeltas(relative, output);
                output.push_back('A');
                gks::aed::appendPoint(output, {next[0], next[1]});
            }
            previous = next;
        }
        flushVectorDeltas(relative, output);
        cap.select(previous);
        const auto horizontal = std::minmax_element(path.begin(), path.end(),
            [](Gpoint a, Gpoint b) { return a.x < b.x; });
        const auto vertical = std::minmax_element(path.begin(), path.end(),
            [](Gpoint a, Gpoint b) { return a.y < b.y; });
        shadow.forget(std::lround(horizontal.first->x), std::lround(vertical.first->y),
            std::lround(horizontal.second->x) + 1, std::lround(vertical.second->y) + 1);
    }

    void selectIndexedDrawing(std::string &output)
    {
        if (profile.indexedExtensions)
        {
            // AAV 0 and SPF 0 select solid indexed graphics.
            selectAntialiasMode(false, output);
            selectStipple(0, output);
        }
    }

    Gdisplayview defaultDisplayView() const
    {
        return {{0, profile.visibleRaster().y - 1}, {1, 1}};
    }

    static void emitDisplayView(const Gdisplayview &view, bool setZoom, std::string &output)
    {
        output.push_back('&'); // DPA
        if (setZoom)
        {
            output.push_back('E'); // SZR
            gks::aed::appendByte(output, view.zoom.x);
            gks::aed::appendByte(output, view.zoom.y);
        }
        output.push_back('g'); // BSO
        gks::aed::appendPoint(output, view.upperLeft);
    }

    void configurePreserving(std::string &output)
    {
        // Enter the interpreter, choose the wire encoding, and enable writes.
        const Gint mask = defaultPlaneMask();
        output.append("\x1bG1888N");
        if (planes)
        {
            appendPlanes(*planes, output);
        }
        else if (activeWriteMask.select(mask))
        {
            output.push_back('L');
            gks::aed::appendByte(output, mask);
        }
        if (displayView)
        {
            emitDisplayView(*displayView, true, output);
        }
        selectIndexedDrawing(output);
        selectLineStyle({255, 255}, output);
        if (grid)
        {
            appendGrid(*grid, output);
        }
    }

    Gint defaultPlaneMask() const { return static_cast<Gint>(profile.colors) - 1; }

    Gint writeMask() const
    {
        return planes ? planes->writable : defaultPlaneMask();
    }

    void writeShadow(Gint left, Gint bottom, Gint right, Gint top, Gint color) const
    {
        const Gint mask = writeMask();
        if (mask == defaultPlaneMask())
        {
            shadow.fill(left, bottom, right, top, color);
        }
        else if (mask != 0)
        {
            shadow.transform(left, bottom, right, top,
                [mask, color](Gint old) { return old < 0 ? old : ((old & ~mask) | (color & mask)); });
        }
    }

    void appendPlanes(const Gaedplanes &request, std::string &output)
    {
        if (activeWriteMask.select(request.writable))
        {
            output.push_back('L');
            gks::aed::appendByte(output, request.writable);
        }
        if (activeReadMask.select(request.visible))
        {
            output.push_back('M');
            output.append(4, static_cast<char>(request.visible));
        }
    }

    std::optional<Gaedplanes> planes;
    gks::TerminalAttribute<Gint> activeWriteMask;
    gks::TerminalAttribute<Gint> activeReadMask;

    void appendGrid(const Gaedgrid &request, std::string &output)
    {
        if (gridVisible.select(request.visible != 0))
        {
            gks::aed::appendByte(output, 0x83);
            gks::aed::appendByte(output, request.visible);
        }
        cursor.setConstraint(request.snapStep - 1, output);
    }

    std::optional<Gaedgrid> grid;
    gks::TerminalAttribute<bool> gridVisible;

    bool prepareRamp(const Gaedantialias &options)
    {
        const Rgb &background = desired[options.backgroundIndex];
        const Rgb &foreground = desired[options.baseIndex];
        if (ramp)
        {
            return ramp->firstIndex == options.firstRampIndex
                && ramp->background == background && ramp->colors.back() == foreground;
        }

        ramp.emplace(AntialiasRamp{options.firstRampIndex, background});
        for (Gint step = 1; step <= 16; ++step)
        {
            for (std::size_t channel = 0; channel < background.size(); ++channel)
            {
                ramp->colors[step - 1][channel] = static_cast<unsigned char>(
                    (background[channel] * (16 - step) + foreground[channel] * step + 8) / 16);
            }
        }
        return true;
    }

    void selectRamp(const Gaedantialias &options, std::string &output)
    {
        if (rampSelection.select({options.baseIndex, options.firstRampIndex}))
        {
            gks::aed::appendByte(output, 0x84); // LAT
            gks::aed::appendByte(output, options.baseIndex);
            for (Gint step = 0; step < 16; ++step)
            {
                gks::aed::appendByte(output, options.firstRampIndex + step);
            }
        }
    }

    void selectAntialiasMode(bool smooth, std::string &output)
    {
        if (profile.indexedExtensions && antialiasMode.select(smooth))
        {
            gks::aed::appendByte(output, 0x82); // AAV
            gks::aed::appendByte(output, smooth ? 1 : 0);
        }
    }

    std::array<Rgb, 256> effectivePalette() const
    {
        std::array<Rgb, 256> colors = desired;
        if (ramp && !releasingRamp)
        {
            std::copy(ramp->colors.begin(), ramp->colors.end(), colors.begin() + ramp->firstIndex);
        }
        return colors;
    }

    void appendPalette(std::string &output)
    {
        const std::array<Rgb, 256> colors = effectivePalette();
        std::size_t index = 0;
        while (index < profile.colors)
        {
            const std::size_t start = index;
            while (index < profile.colors && (dirty[index] || colors[index] != sent[index])
                && index - start < 255)
            {
                dirty[index++] = true;
            }
            if (index == start)
            {
                ++index;
                continue;
            }
            output.push_back('K');
            gks::aed::appendByte(output, static_cast<unsigned int>(start));
            gks::aed::appendByte(output, static_cast<unsigned int>(index - start));
            for (std::size_t entry = start; entry < index; ++entry)
            {
                for (unsigned char component : colors[entry])
                {
                    gks::aed::appendByte(output, component);
                }
            }
        }
    }

    static constexpr std::size_t glyphCapacity = 16;
    mutable std::vector<AedGlyphSlot> glyphs;
    const gks::aed::Profile profile;
    std::optional<Gdisplayview> displayView;
    std::optional<Gdisplayview> pendingDisplayView;
    std::optional<Gaedantialias> antialiasing;
    std::optional<AntialiasRamp> ramp;
    bool releasingRamp = false;
    gks::TerminalAttribute<std::array<Gint, 2>> rampSelection;
    gks::TerminalAttribute<bool> antialiasMode;
    mutable gks::TerminalRasterShadow shadow;
    mutable gks::TerminalAttribute<Position> cap;
    mutable gks::TerminalAttribute<Gint> graphicsColor;
    mutable gks::TerminalAttribute<std::pair<const LabelFont *, Gint>> alphaFont;
    gks::TerminalAttribute<std::array<unsigned int, 2>> lineStyle;
    gks::TerminalAttribute<Stipple> stipple;
    gks::TerminalAttribute<unsigned int> stippleSelection;
    mutable gks::aed::CursorInput cursor;
    std::array<Rgb, 256> desired{};
    std::array<Rgb, 256> sent{};
    std::array<bool, 256> dirty{};
    bool preserving = false;
};

class AedStream : public gks::TerminalByteSink
{
public:
    explicit AedStream(std::unique_ptr<gks::TerminalByteSink> stream) : sink(std::move(stream)) {}

    bool supportsRead() const override { return sink->supportsRead(); }

    gks::TerminalReadResult readSome(char *bytes, std::size_t capacity) override
    {
        return sink->readSome(bytes, capacity);
    }

    gks::TerminalReadResult pollSome(char *bytes, std::size_t capacity) override
    {
        return sink->pollSome(bytes, capacity);
    }

    gks::TerminalWriteResult writeSome(std::string_view bytes) override
    {
        // Finish a previously interrupted command before writing a new one.
        while (!remaining.empty())
        {
            const gks::TerminalWriteResult result = sink->writeSome(remaining);
            if (result.count > remaining.size())
            {
                return {0, true};
            }
            remaining.erase(0, result.count);
            if (result.failed || result.count == 0)
            {
                return {0, true};
            }
        }
        const gks::TerminalWriteResult result = sink->writeSome(bytes);
        if (result.count <= bytes.size() && (result.failed || result.count == 0))
        {
            remaining.assign(bytes.substr(result.count));
        }
        return result;
    }

private:
    std::unique_ptr<gks::TerminalByteSink> sink;
    std::string remaining;
};

bool valid767Raster(Gipoint raster)
{
    return (raster.x == 512 || raster.x == 640 || raster.x == 768)
        && (raster.y == 483 || raster.y == 575);
}

bool consumePrefix(std::string_view &address, std::string_view prefix)
{
    if (address.substr(0, prefix.size()) != prefix)
    {
        return false;
    }
    address.remove_prefix(prefix.size());
    return true;
}

template<typename Number>
bool consumeNumber(std::string_view &address, char separator, Number &value)
{
    const std::size_t length = address.find(separator);
    if (length == std::string_view::npos)
    {
        return false;
    }
    const char *end = address.data() + length;
    const std::from_chars_result parsed = std::from_chars(address.data(), end, value);
    if (parsed.ec != std::errc{} || parsed.ptr != end)
    {
        return false;
    }
    address.remove_prefix(length + 1);
    return true;
}

bool consumeTablet(std::string_view &address, std::optional<gks::aed::TabletMapping> &tablet)
{
    if (!consumePrefix(address, "tablet="))
    {
        return true;
    }
    gks::aed::TabletMapping mapping{};
    if (!consumeNumber(address, ',', mapping.xOrigin) || mapping.xOrigin > 65535
        || !consumeNumber(address, ',', mapping.yOrigin) || mapping.yOrigin > 65535
        || !consumeNumber(address, ',', mapping.xScale) || mapping.xScale == 0 || mapping.xScale > 255
        || !consumeNumber(address, ':', mapping.yScale) || mapping.yScale == 0 || mapping.yScale > 255)
    {
        return false;
    }
    tablet = mapping;
    return true;
}

std::unique_ptr<gks::Workstation> openAed(std::unique_ptr<gks::TerminalByteSink> sink,
    gks::aed::Profile profile, std::optional<gks::aed::TabletMapping> tablet,
    gks::TerminalOpenMode mode = gks::TerminalOpenMode::Standard)
{
    if (!sink)
    {
        return nullptr;
    }
    return gks::openCharacterTerminal(std::make_unique<AedStream>(std::move(sink)),
        std::make_unique<AedProtocol>(profile, tablet), profile.raster, mode);
}

}

Gcobundl gks::realizeAedColor(const Gcobundl &color)
{
    const Rgb rgb = encodeColor(color);
    return {rgb[0] / 255.0f, rgb[1] / 255.0f, rgb[2] / 255.0f};
}

namespace gks
{
static std::unique_ptr<Workstation> openAed512WithMode(const Gconn *connection,
    TerminalOpenMode mode, bool superoam = false)
{
    if (!connection)
    {
        return nullptr;
    }
    std::string_view address(connection);
    constexpr std::string_view ccirPrefix = "ccir:";
    const bool ccir = address.substr(0, ccirPrefix.size()) == ccirPrefix;
    if (ccir)
    {
        address.remove_prefix(ccirPrefix.size());
    }

    std::optional<aed::TabletMapping> tablet;
    if (!consumeTablet(address, tablet))
    {
        return nullptr;
    }
    const Gint height = ccir ? aed512CcirHeight : aed512NtscHeight;
    const aed::Profile profile = superoam ? aed::profile512Superoam(height) : aed::profile512(height);
    return openAed(openTerminalByteStream(address.data()), profile, tablet, mode);
}

void setAedLocatorPromptEchoType(Workstation &workstation, Gint type)
{
    if (AedProtocol *protocol = dynamic_cast<AedProtocol *>(characterTerminalProtocol(workstation)))
    {
        protocol->setLocatorPromptEchoType(type);
    }
}

GError copyAedPixels(Workstation &display, const Gpixelcopy &request, bool &changed)
{
    AedProtocol *target = dynamic_cast<AedProtocol *>(characterTerminalProtocol(display));
    if (!target)
    {
        return GERROR_ESCAPE_NOT_SUPPORTED;
    }
    return writeCharacterTerminalControl(display,
        [&](std::string &output) { return target->copyPixels(request, changed, output); });
}

GError setAedPlanes(Workstation &display, const Gaedplanes &request)
{
    AedProtocol *target = dynamic_cast<AedProtocol *>(characterTerminalProtocol(display));
    if (!target)
    {
        return GERROR_ESCAPE_NOT_SUPPORTED;
    }
    return writeCharacterTerminalControl(display,
        [&](std::string &output) { return target->setPlanes(request, output); });
}

GError setAedGrid(Workstation &display, const Gaedgrid &request)
{
    AedProtocol *target = dynamic_cast<AedProtocol *>(characterTerminalProtocol(display));
    if (!target)
    {
        return GERROR_ESCAPE_NOT_SUPPORTED;
    }
    return writeCharacterTerminalControl(display,
        [&](std::string &output) { return target->setGrid(request, output); });
}

GError setAedPaletteBlink(Workstation &display, const Gaedblink &request)
{
    AedProtocol *target = dynamic_cast<AedProtocol *>(characterTerminalProtocol(display));
    if (!target)
    {
        return GERROR_ESCAPE_NOT_SUPPORTED;
    }
    return writeCharacterTerminalControl(display,
        [&](std::string &output) { return target->setPaletteBlink(request, output); });
}

GError setAedAntialiasing(Workstation &workstation, const Gaedantialias &options)
{
    AedProtocol *protocol = dynamic_cast<AedProtocol *>(characterTerminalProtocol(workstation));
    return protocol ? protocol->setAntialiasing(options) : GERROR_ESCAPE_NOT_SUPPORTED;
}

std::unique_ptr<Workstation> openAed512(const Gconn *connection)
{
    return openAed512WithMode(connection, TerminalOpenMode::Standard);
}

std::unique_ptr<Workstation> openAed512Preserving(const Gconn *connection)
{
    return openAed512WithMode(connection, TerminalOpenMode::PreservePicture);
}

std::unique_ptr<Workstation> openAed512WithSink(
    std::unique_ptr<TerminalByteSink> sink, Gint height, std::optional<aed::TabletMapping> tablet)
{
    return openAed(std::move(sink), aed::profile512(height), tablet);
}

std::unique_ptr<Workstation> openAed512Superoam(const Gconn *connection)
{
    return openAed512WithMode(connection, TerminalOpenMode::Standard, true);
}

std::unique_ptr<Workstation> openAed512SuperoamWithSink(std::unique_ptr<TerminalByteSink> sink)
{
    return openAed(std::move(sink), aed::profile512Superoam(aed512NtscHeight), std::nullopt);
}

static std::unique_ptr<Workstation> openAed767WithMode(const Gconn *connection, TerminalOpenMode mode)
{
    if (!connection)
    {
        return nullptr;
    }
    std::string_view address(connection);
    Gipoint raster = aed767StandardRaster;
    if (consumePrefix(address, "raster=")
        && (!consumeNumber(address, 'x', raster.x) || !consumeNumber(address, ':', raster.y)
            || !valid767Raster(raster)))
    {
        return nullptr;
    }
    const bool stippleBottomUp = consumePrefix(address, "stipple=bottom-up:");
    const bool legacyDfp = consumePrefix(address, "dfp=legacy:");
    std::optional<aed::TabletMapping> tablet;
    if (!consumeTablet(address, tablet))
    {
        return nullptr;
    }
    aed::Profile profile = aed::profile767(raster, legacyDfp);
    profile.stippleBottomUp = stippleBottomUp;
    return openAed(openTerminalByteStream(address.data()), profile, tablet, mode);
}

std::unique_ptr<Workstation> openAed767(const Gconn *connection)
{
    return openAed767WithMode(connection, TerminalOpenMode::Standard);
}

std::unique_ptr<Workstation> openAed767Preserving(const Gconn *connection)
{
    return openAed767WithMode(connection, TerminalOpenMode::PreservePicture);
}

std::unique_ptr<Workstation> openAed767WithSink(
    std::unique_ptr<TerminalByteSink> sink, Gipoint raster, bool legacyDfp,
    std::optional<aed::TabletMapping> tablet)
{
    return valid767Raster(raster)
        ? openAed(std::move(sink), aed::profile767(raster, legacyDfp), tablet) : nullptr;
}

static std::unique_ptr<Workstation> openAed1024WithMode(const Gconn *connection, TerminalOpenMode mode)
{
    if (!connection)
    {
        return nullptr;
    }
    std::string_view address(connection);
    Gipoint raster = aed1024StandardRaster;
    if (consumePrefix(address, "raster=")
        && (!consumeNumber(address, 'x', raster.x) || !consumeNumber(address, ':', raster.y)
            || raster.x != aed1024StandardRaster.x))
    {
        return nullptr;
    }
    if (raster.y != aed1024StandardRaster.y && raster.y != aed1024AlternateHeight)
    {
        return nullptr;
    }
    const bool stippleBottomUp = consumePrefix(address, "stipple=bottom-up:");
    const bool legacyDfp = consumePrefix(address, "dfp=legacy:");
    const bool mouse = consumePrefix(address, "pointer=mouse:");
    std::optional<aed::TabletMapping> tablet;
    if (!consumeTablet(address, tablet))
    {
        return nullptr;
    }
    const bool multipleHits = consumePrefix(address, "hits=both:");
    if ((mouse || multipleHits) && !tablet)
    {
        return nullptr;
    }
    const aed::TabletMode tabletMode{multipleHits,
        mouse ? aed::TabletSource::Mouse : aed::TabletSource::Bitpad};
    aed::Profile profile = aed::profile1024(raster.y, legacyDfp, tabletMode);
    profile.stippleBottomUp = stippleBottomUp;
    return openAed(openTerminalByteStream(address.data()), profile, tablet, mode);
}

std::unique_ptr<Workstation> openAed1024(const Gconn *connection)
{
    return openAed1024WithMode(connection, TerminalOpenMode::Standard);
}

std::unique_ptr<Workstation> openAed1024Preserving(const Gconn *connection)
{
    return openAed1024WithMode(connection, TerminalOpenMode::PreservePicture);
}

std::unique_ptr<Workstation> openAed1024WithSink(
    std::unique_ptr<TerminalByteSink> sink, Gint height, bool legacyDfp,
    std::optional<aed::TabletMapping> tablet, aed::TabletMode mode)
{
    return height == aed1024StandardRaster.y || height == aed1024AlternateHeight
        ? openAed(std::move(sink), aed::profile1024(height, legacyDfp, mode), tablet) : nullptr;
}
} // namespace gks
