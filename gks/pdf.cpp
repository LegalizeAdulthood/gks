#include <gks/courier_layout.h>
#include <gks/file_samples.h>
#include <gks/file_page_geometry.h>
#include <gks/pdf.h>
#include <gks/pdf_writer.h>
#include <gks/polyline.h>
#include <gks/postscript.h>
#include <gks/postscript_bounds.h>
#include <gks/stroke_text.h>
#include <gks/outline_path.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <iterator>
#include <ostream>
#include <sstream>
#include <string>
#include <utility>

namespace
{
void writeNumber(std::ostream &out, double value)
{
    char decimal[384];
    const std::to_chars_result result = std::to_chars(std::begin(decimal), std::end(decimal),
        value == 0 ? 0 : value, std::chars_format::fixed, 7);
    if (result.ec == std::errc{} && std::isfinite(value))
    {
        const char *end = result.ptr;
        while (end > decimal && end[-1] == '0')
        {
            --end;
        }
        if (end > decimal && end[-1] == '.')
        {
            --end;
        }
        out.write(decimal, end - decimal);
    }
    else
    {
        out.setstate(std::ios::failbit);
    }
}

bool finitePoint(Gpoint point)
{
    return std::isfinite(point.x) && std::isfinite(point.y);
}

bool usable(const Glimit &limits)
{
    return limits.xmin < limits.xmax && limits.ymin < limits.ymax
        && finitePoint({limits.xmin, limits.ymin}) && finitePoint({limits.xmax, limits.ymax});
}

Glimit intersect(const Glimit &left, const Glimit &right)
{
    return {std::max(left.xmin, right.xmin), std::min(left.xmax, right.xmax),
        std::max(left.ymin, right.ymin), std::min(left.ymax, right.ymax)};
}

bool sameLimits(const Glimit &left, const Glimit &right)
{
    return left.xmin == right.xmin && left.xmax == right.xmax
        && left.ymin == right.ymin && left.ymax == right.ymax;
}

std::vector<Gpoint> mapPath(const std::vector<Gpoint> &points, const Gtran &transform)
{
    const Gfloat scale = gks::workstationScale(transform);
    std::vector<Gpoint> path;
    path.reserve(points.size());
    for (Gpoint point : points)
    {
        const Gpoint mapped = gks::mapWorkstationPoint(point, transform, scale);
        if (!finitePoint(mapped))
        {
            return {};
        }
        path.push_back(mapped);
    }
    return path;
}

void writePoint(std::ostream &out, Gpoint point)
{
    writeNumber(out, static_cast<double>(point.x));
    out << ' ';
    writeNumber(out, static_cast<double>(point.y));
}

void writePath(std::ostream &out, const std::vector<Gpoint> &path)
{
    writePoint(out, path.front());
    out << " m\n";
    for (std::size_t index = 1; index < path.size(); ++index)
    {
        writePoint(out, path[index]);
        out << " l\n";
    }
}

void writeRectangle(std::ostream &out, const Glimit &bounds)
{
    writePoint(out, {bounds.xmin, bounds.ymin});
    out << ' ';
    writePoint(out, {bounds.xmax - bounds.xmin, bounds.ymax - bounds.ymin});
    out << " re";
}

void writeMatrix(std::ostream &out, const std::array<double, 6> &matrix, std::string_view operation)
{
    for (double value : matrix)
    {
        writeNumber(out, value);
        out << ' ';
    }
    out << operation << '\n';
}

void writeCircle(std::ostream &out, Gfloat radius)
{
    constexpr Gfloat kappa = 0.5522847498f;
    const Gfloat tangent = radius * kappa;
    const std::array<std::array<Gpoint, 3>, 4> quarters{{
        {{{radius, tangent}, {tangent, radius}, {0, radius}}},
        {{{-tangent, radius}, {-radius, tangent}, {-radius, 0}}},
        {{{-radius, -tangent}, {-tangent, -radius}, {0, -radius}}},
        {{{tangent, -radius}, {radius, -tangent}, {radius, 0}}}
    }};
    writePoint(out, {radius, 0});
    out << " m\n";
    for (const std::array<Gpoint, 3> &quarter : quarters)
    {
        for (Gpoint point : quarter)
        {
            writePoint(out, point);
            out << ' ';
        }
        out << "c\n";
    }
    out << "h\n";
}

void writeMarkerStrokes(std::ostream &out, Gint type, Gfloat radius)
{
    const auto axis = [&](Gpoint direction)
    {
        const Gpoint end{radius * direction.x, radius * direction.y};
        writePath(out, {{-end.x, -end.y}, end});
    };
    if (type == GMK_PLUS || type == GMK_STAR)
    {
        axis({1, 0});
        axis({0, 1});
    }
    if (type == GMK_DIAGONAL_CROSS || type == GMK_STAR)
    {
        axis({1, 1});
        axis({1, -1});
    }
}

constexpr std::string_view latin1CMap = R"PDF(/CIDInit /ProcSet findresource begin
12 dict begin
begincmap
/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 >> def
/CMapName /GksLatin1 def
/CMapType 2 def
1 begincodespacerange
<00> <FF>
endcodespacerange
2 beginbfrange
<20> <7E> <0020>
<A0> <FF> <00A0>
endbfrange
endcmap
CMapName currentdict /CMap defineresource pop
end
end
)PDF";

std::optional<gks::NativeText> nativeLayout(const gks::Text &text)
{
    return text.string.size() <= 32767 ? gks::courierLayout(text) : std::nullopt;
}

struct StreamResource
{
    std::string entries;
    std::string bytes;
};

class PdfWorkstation : public gks::Workstation, public gks::OutlineOutput
{
public:
    PdfWorkstation(std::unique_ptr<gks::FileOutput> output, bool landscape, bool grayscale,
        bool compression)
        : output(std::move(output)), writer(this->output->stream(), compression),
          palette(gks::makeWorkstationColorTable(gks::postScriptColorCount,
              gks::postScriptColors.data(), static_cast<Gint>(gks::postScriptColors.size()))),
          geometry{{gks::letterWidth, gks::letterHeight}, landscape, gks::postScriptMargin},
          grayscale(grayscale) {}

    bool ready() const { return writer.good(); }

    std::optional<Glimit> setPageSize(const Gpagesize &size, const Glimit *viewport)
    {
        gks::FilePageGeometry changed = geometry;
        changed.media = size;
        return applyGeometry(changed, viewport);
    }

    std::optional<Glimit> setOrientation(Gpageorientation orientation, const Glimit *viewport)
    {
        if (orientation != GPAGE_PORTRAIT && orientation != GPAGE_LANDSCAPE)
        {
            return std::nullopt;
        }
        gks::FilePageGeometry changed = geometry;
        changed.landscape = orientation == GPAGE_LANDSCAPE;
        return applyGeometry(changed, viewport);
    }

    std::optional<Glimit> setPlacement(const Gpageplacement &placement, const Glimit *viewport)
    {
        gks::FilePageGeometry changed = geometry;
        changed.placement = placement;
        return applyGeometry(changed, viewport);
    }

    bool setBackground(Gpagebackground background)
    {
        if (activeClip || !writer.good())
        {
            return false;
        }
        backgroundPolicy = background;
        return true;
    }

    std::optional<Glimit> applyGeometry(const gks::FilePageGeometry &changed, const Glimit *viewport)
    {
        if (activeClip || !writer.good() || !changed.valid(viewport))
        {
            return std::nullopt;
        }

        geometry = changed;
        return geometry.drawable();
    }

    std::optional<Gipoint> rasterSize() const override { return geometry.rasterSize(); }

    void setStrokeStyle(const gks::FileStrokeStyle &style) { strokeStyle = style; }

    void polyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint colorIndex, Gfloat widthScale, const Glimit *clip) override
    {
        const std::optional<Glimit> bounds = clipBounds(transform, clip);
        const std::vector<Gpoint> path = mapPath(points, transform);
        const Gfloat width = std::isfinite(widthScale) ? std::clamp(widthScale, 1.0f, 64.0f) : 1.0f;
        if (bounds && path.size() > 1 && gks::epsStrokeBounds(path, lineType, width, *bounds, strokeStyle))
        {
            selectClip(*bounds);
            selectColor(colorIndex, true);
            selectStroke(lineType, width);
            writePath(content, path);
            content << "S\n";
        }
    }

    bool drawOrientedMarker(const Gpoint &center, const Gtran &transform, const Glimit *clip,
        Gint type, [[maybe_unused]] Gfloat size, Gint colorIndex, Gfloat deviceRadius,
        const Gpoint &markerUp) override
    {
        const Gfloat scale = gks::workstationScale(transform);
        const Gpoint position = gks::mapWorkstationPoint(center, transform, scale);
        const Gfloat factor = std::hypot(markerUp.x, markerUp.y);
        if (!finitePoint(position) || !(factor > 0) || !std::isfinite(factor)
            || type < GMK_DOT || type > GMK_DIAGONAL_CROSS)
        {
            return false;
        }
        const std::optional<Glimit> bounds = clipBounds(transform, clip);
        const Gfloat radius = type == GMK_DOT ? 0.5f : std::min(64.0f, deviceRadius * factor);
        const double angle = std::atan2(-static_cast<double>(markerUp.x), markerUp.y);
        if (!bounds || !gks::epsMarkerBounds(position, type, radius, angle, *bounds))
        {
            return true;
        }
        selectClip(*bounds);
        const bool dot = type == GMK_DOT;
        selectColor(colorIndex, !dot);
        content << "q\n";
        const double cosine = std::cos(angle);
        const double sine = std::sin(angle);
        writeMatrix(content, {cosine, sine, -sine, cosine, position.x, position.y}, "cm");
        if (!dot)
        {
            localSolidStroke();
        }
        if (dot || type == GMK_CIRCLE)
        {
            writeCircle(content, radius);
        }
        else
        {
            writeMarkerStrokes(content, type, radius);
        }
        content << (dot ? "f\n" : "S\n") << "Q\n";
        return true;
    }

    void drawText(const gks::Text &text, const Gtran &transform) override
    {
        const Glimit *clip = text.clip ? &*text.clip : nullptr;
        const std::optional<gks::NativeText> layout = nativeLayout(text);
        if (!layout)
        {
            gks::forEachTextStroke(text, [&](const std::vector<Gpoint> &path)
            {
                polyline(path, transform, GLN_SOLID, text.colorIndex, 1, clip);
            });
            return;
        }
        const std::optional<Glimit> area = clipBounds(transform, clip);
        if (!area || text.string.empty())
        {
            return;
        }
        bool visible = false;
        gks::visitCourierInk(*layout, text.string, [&](const std::array<Gpoint, 4> &glyph)
        {
            const std::vector<Gpoint> ink = mapPath(std::vector<Gpoint>(glyph.begin(), glyph.end()), transform);
            visible = gks::epsPolygonBounds(ink, *area).has_value();
            return !visible;
        });
        if (!visible)
        {
            return;
        }
        const Gfloat scale = gks::workstationScale(transform);
        const Gpoint origin = gks::mapWorkstationPoint(layout->origin, transform, scale);
        const Gpoint x{layout->x.x * scale, layout->x.y * scale};
        const Gpoint y{layout->y.x * scale, layout->y.y * scale};
        if (!finitePoint(origin) || !finitePoint(x) || !finitePoint(y))
        {
            return;
        }
        selectClip(*area);
        selectColor(text.colorIndex, false);
        usesCourier = true;
        content << "BT\n";
        if (!activeFont)
        {
            content << "/F1 1 Tf\n";
            activeFont = true;
        }
        writeMatrix(content, {x.x, x.y, y.x, y.y, origin.x, origin.y}, "Tm");
        gks::writeLiteral(content, text.string);
        content << " Tj\nET\n";
    }

    bool textExtent(const gks::Text &text, [[maybe_unused]] const Gtran &transform,
        Gextent &extent) const override
    {
        const std::optional<gks::NativeText> layout = nativeLayout(text);
        extent = layout ? layout->extent() : gks::strokeTextExtent(text);
        return true;
    }

    bool fillOutline(const gks::OutlineShape &shape, const Gtran &transform,
        Gint colorIndex, const Glimit *clip) override
    {
        const std::optional<Glimit> clipArea = clipBounds(transform, clip);
        if (!clipArea)
        {
            return true;
        }
        gks::OutlineShape device = shape;
        const Gfloat scale = gks::workstationScale(transform);
        gks::mapOutline(device, [&](Gpoint point) { return gks::mapWorkstationPoint(point, transform, scale); });
        const std::optional<Glimit> bounds = gks::outlineControlBounds(device);
        if (!bounds || !usable(intersect(*bounds, *clipArea)))
        {
            return true;
        }
        selectClip(*clipArea);
        selectColor(colorIndex, false);
        gks::writeOutline(content, device, {"m", "l", "c", "h", false});
        content << (shape.evenOdd ? "\nf*\n" : "\nf\n");
        return true;
    }

    void fillArea(const gks::FillArea &area, const Gtran &transform) override
    {
        const Glimit *requestedClip = area.clip ? &*area.clip : nullptr;
        if (area.interior == GHATCH)
        {
            gks::forEachGliHatchSpan(area.points, transform.w, requestedClip, area.styleIndex,
                [&](const std::vector<Gpoint> &span)
                {
                    polyline(span, transform, GLN_SOLID, area.colorIndex, 1, requestedClip);
                });
            return;
        }
        const bool hollow = area.interior == GHOLLOW;
        const std::optional<Glimit> clip = clipBounds(transform, requestedClip);
        const std::vector<Gpoint> path = mapPath(area.points, transform);
        if (!clip || path.size() < 3)
        {
            return;
        }
        const std::optional<Glimit> ink = hollow
            ? gks::epsOutlineBounds(path, *clip) : gks::epsPolygonBounds(path, *clip);
        if (!ink)
        {
            return;
        }

        selectClip(*clip);
        if (area.interior == GPATTERN && fillPattern(area, transform, path))
        {
            return;
        }
        selectColor(area.colorIndex, hollow);
        if (hollow)
        {
            content << "q\n";
            localSolidStroke();
        }
        writePath(content, path);
        content << (hollow ? "h\nS\nQ\n" : "h\nf*\n");
    }

    void cellArray(const gks::CellArray &array, const Gtran &transform) override
    {
        const std::optional<Glimit> clip = clipBounds(transform, array.clip ? &*array.clip : nullptr);
        const Gfloat scale = gks::workstationScale(transform);
        const Gpoint first = gks::mapWorkstationPoint(array.rectangle.ul, transform, scale);
        const Gpoint last = gks::mapWorkstationPoint(array.rectangle.lr, transform, scale);
        if (!clip || !finitePoint(first) || !finitePoint(last)
            || !usable(intersect({std::min(first.x, last.x), std::max(first.x, last.x),
                std::min(first.y, last.y), std::max(first.y, last.y)}, *clip)))
        {
            return;
        }

        const Guint width = array.dimensions.x_dim;
        const Guint height = array.dimensions.y_dim;
        const std::size_t channels = grayscale ? 1 : 3;
        StreamResource image;
        if (width == 0 || height == 0 || image.bytes.max_size() / channels / width < height)
        {
            return;
        }
        image.entries = "/Type /XObject /Subtype /Image /Width " + std::to_string(width)
            + " /Height " + std::to_string(height) + " /BitsPerComponent 8 /ColorSpace /"
            + (grayscale ? "DeviceGray " : "DeviceRGB ");
        image.bytes.reserve(static_cast<std::size_t>(width) * height * channels);
        gks::forEachCellSample(array, grayscale, [&](Gint index) { return realizedColor(index); },
            [&](unsigned char sample) { image.bytes.push_back(static_cast<char>(sample)); });
        images.push_back(std::move(image));

        selectClip(*clip);
        content << "q\n";
        writeMatrix(content, {last.x - first.x, 0, 0, first.y - last.y, first.x, last.y}, "cm");
        content << "/I" << images.size() << " Do\nQ\n";
    }

    void setColor(Gint index, const Gcobundl &color) override { palette[index] = color; }

    gks::ColorRead readColors(Gint first, std::size_t count, Gcobundl *colors) const override
    {
        for (std::size_t index = 0; index < count; ++index)
        {
            colors[index] = realizedColor(first + static_cast<Gint>(index));
        }
        return gks::ColorRead::Complete;
    }

    bool clear([[maybe_unused]] Gclrflag flag) override { return commitPage(false); }
    bool clearForRegeneration() override
    {
        if (!writer.good())
        {
            return false;
        }
        resetPage();
        return true;
    }

    bool update() override { return content && writer.flush(); }

    bool close() override
    {
        const bool complete = commitPage(pages.empty()) && finishDocument();
        const bool closed = output->close();
        return complete && closed;
    }

private:
    static std::string reference(gks::PdfObject object)
    {
        return std::to_string(object) + " 0 R";
    }

    Glimit canvasBounds() const { return geometry.drawable(); }

    std::optional<Glimit> clipBounds(const Gtran &transform, const Glimit *clip) const
    {
        if (!writer.good())
        {
            return std::nullopt;
        }
        const Glimit window = clip ? intersect(*clip, transform.w) : transform.w;
        if (!usable(window))
        {
            return std::nullopt;
        }
        const Gfloat scale = gks::workstationScale(transform);
        const Gpoint first = gks::mapWorkstationPoint({window.xmin, window.ymin}, transform, scale);
        const Gpoint last = gks::mapWorkstationPoint({window.xmax, window.ymax}, transform, scale);
        const Glimit area = intersect({first.x, last.x, first.y, last.y}, canvasBounds());
        return usable(area) ? std::optional<Glimit>{area} : std::nullopt;
    }

    Gcobundl realizedColor(Gint index) const
    {
        return gks::fileColor(palette[index], grayscale);
    }

    void selectColor(Gint index, bool stroke)
    {
        std::optional<Gcobundl> &active = stroke ? strokeColor : fillColor;
        const Gcobundl desired = realizedColor(index);
        if (active && active->red == desired.red && active->green == desired.green
            && active->blue == desired.blue)
        {
            return;
        }
        active = desired;
        emitColor(content, desired, stroke);
    }

    void emitColor(std::ostream &out, const Gcobundl &color, bool stroke) const
    {
        writeNumber(out, color.red);
        if (grayscale)
        {
            out << (stroke ? " G\n" : " g\n");
        }
        else
        {
            out << ' ';
            writeNumber(out, color.green);
            out << ' ';
            writeNumber(out, color.blue);
            out << (stroke ? " RG\n" : " rg\n");
        }
    }

    void localSolidStroke()
    {
        if (activeStroke.cap != GFILE_CAP_FLAT)
        {
            content << "0 J\n";
        }
        if (activeStroke.join != GFILE_JOIN_ROUND)
        {
            content << "1 j\n";
        }
        if (activeWidth != 1)
        {
            content << "1 w\n";
        }
        if (activeLine && *activeLine != GLN_SOLID)
        {
            content << "[] 0 d\n";
        }
    }

    void selectStrokeStyle()
    {
        if (activeStroke.cap != strokeStyle.cap)
        {
            content << strokeStyle.cap << " J\n";
            activeStroke.cap = strokeStyle.cap;
        }
        if (activeStroke.join != strokeStyle.join)
        {
            content << strokeStyle.join << " j\n";
            activeStroke.join = strokeStyle.join;
        }
        if (strokeStyle.join == GFILE_JOIN_MITER && activeStroke.miterLimit != strokeStyle.miterLimit)
        {
            writeNumber(content, strokeStyle.miterLimit);
            content << " M\n";
            activeStroke.miterLimit = strokeStyle.miterLimit;
        }
    }

    void selectStroke(Gint lineType, Gfloat width)
    {
        selectStrokeStyle();
        if (activeWidth != width)
        {
            writeNumber(content, width);
            content << " w\n";
        }
        if (activeLine != lineType || (lineType != GLN_SOLID && activeWidth != width))
        {
            content << '[';
            const char *space = "";
            for (Gint segment : gks::lineDashPattern(lineType))
            {
                content << space;
                writeNumber(content, segment * width);
                space = " ";
            }
            content << "] 0 d\n";
        }
        activeWidth = width;
        activeLine = lineType;
    }

    void resetAttributes()
    {
        activeFont = false;
        strokeColor.reset();
        fillColor.reset();
        activeWidth.reset();
        activeLine.reset();
        activeStroke = {};
    }

    void selectClip(const Glimit &bounds)
    {
        if (activeClip && sameLimits(*activeClip, bounds))
        {
            return;
        }
        if (activeClip)
        {
            content << "Q\n";
        }
        else
        {
            const Gcobundl background = realizedColor(0);
            if (const std::optional<Glimit> area = geometry.backgroundBounds(backgroundPolicy, background))
            {
                emitColor(content, background, false);
                writeRectangle(content, *area);
                content << " f\n";
            }
        }
        resetAttributes();
        activeClip = bounds;
        content << "q\n";
        writeRectangle(content, bounds);
        content << " W n\n";
    }

    bool fillPattern(const gks::FillArea &area, const Gtran &transform,
        const std::vector<Gpoint> &path)
    {
        const Gfloat scale = gks::workstationScale(transform);
        const Gpoint origin = gks::mapWorkstationPoint(area.patternReference, transform, scale);
        const Gpoint x{area.patternWidth.x * scale, area.patternWidth.y * scale};
        const Gpoint y{area.patternHeight.x * scale, area.patternHeight.y * scale};
        if (!finitePoint(origin) || !finitePoint(x) || !finitePoint(y)
            || x.x * y.y == x.y * y.x)
        {
            return false;
        }

        const gks::IndexedPattern &tile = area.indexedPattern
            ? *area.indexedPattern : gks::fileDefaultPattern();
        StreamResource desired = patternResource(tile, x, y, origin);
        const auto duplicate = std::find_if(patterns.begin(), patterns.end(),
            [&](const StreamResource &other)
            {
                return other.entries == desired.entries && other.bytes == desired.bytes;
            });
        std::size_t index = static_cast<std::size_t>(duplicate - patterns.begin()) + 1;
        if (duplicate == patterns.end())
        {
            patterns.push_back(std::move(desired));
        }
        content << "q\n/Pattern cs /P" << index << " scn\n";
        writePath(content, path);
        content << "h\nf*\nQ\n";
        return true;
    }

    StreamResource patternResource(const gks::IndexedPattern &tile, Gpoint x, Gpoint y,
        Gpoint origin) const
    {
        std::ostringstream entries;
        entries << "/Type /Pattern /PatternType 1 /PaintType 1 /TilingType 1 "
            "/BBox [0 0 1 1] /XStep 1 /YStep 1 /Resources << >> /Matrix [";
        writePoint(entries, x);
        entries << ' ';
        writePoint(entries, y);
        entries << ' ';
        writePoint(entries, {origin.x + gks::postScriptMargin, origin.y + gks::postScriptMargin});
        entries << "] ";

        const Gfloat width = 1.0f / tile.dimensions.x_dim;
        const Gfloat height = 1.0f / tile.dimensions.y_dim;
        std::ostringstream paint;
        for (Guint row = 0; row < tile.dimensions.y_dim; ++row)
        {
            for (Guint column = 0; column < tile.dimensions.x_dim; ++column)
            {
                const std::size_t index = static_cast<std::size_t>(row) * tile.dimensions.x_dim + column;
                emitColor(paint, realizedColor(tile.colors[index]), false);
                const Gfloat bottom = 1 - (row + 1) * height;
                writeRectangle(paint, {column * width, (column + 1) * width, bottom, bottom + height});
                paint << " f\n";
            }
        }
        return {entries.str(), paint.str()};
    }

    std::string fontResources()
    {
        if (!usesCourier)
        {
            return {};
        }
        if (!courierFont)
        {
            const gks::PdfObject unicode = writer.reserveObject();
            courierFont = writer.reserveObject();
            writer.streamObject(unicode, {}, latin1CMap);
            writer.object(courierFont,
                "<< /Type /Font /Subtype /Type1 /BaseFont /Courier "
                "/Encoding << /Type /Encoding /BaseEncoding /WinAnsiEncoding "
                "/Differences [39 /quoteright 45 /minus 96 /quoteleft 160 /space] >> /ToUnicode "
                + reference(unicode) + " >>");
        }
        return "/Font << /F1 " + reference(courierFont) + " >> ";
    }

    std::string streamResources(std::string_view kind, char prefix,
        const std::vector<StreamResource> &streams)
    {
        if (streams.empty())
        {
            return {};
        }
        std::string entries = "/" + std::string(kind) + " << ";
        for (std::size_t index = 0; index < streams.size(); ++index)
        {
            const gks::PdfObject object = writer.reserveObject();
            writer.streamObject(object, streams[index].entries, streams[index].bytes);
            entries += '/';
            entries += prefix;
            entries += std::to_string(index + 1) + ' ' + reference(object) + ' ';
        }
        return entries + ">> ";
    }

    std::string resources()
    {
        std::string entries = "<< ";
        entries += fontResources();
        entries += streamResources("Pattern", 'P', patterns);
        entries += streamResources("XObject", 'I', images);
        return entries + ">>";
    }

    bool commitPage(bool allowBlank)
    {
        if (!writer.good() || !content)
        {
            return false;
        }
        std::string commands = content.str();
        if (commands.empty() && !allowBlank)
        {
            return true;
        }
        const Gpagesize size = geometry.orientedMedia();
        std::ostringstream mediaBox;
        writeNumber(mediaBox, size.width);
        mediaBox << ' ';
        writeNumber(mediaBox, size.height);
        if (!commands.empty())
        {
            const Gpoint origin = geometry.origin();
            std::ostringstream setup;
            setup << "q\n1 0 0 1 ";
            writeNumber(setup, origin.x);
            setup << ' ';
            writeNumber(setup, origin.y);
            setup << " cm\n0 J\n1 j\n";
            commands = setup.str() + commands + (activeClip ? "Q\nQ\n" : "Q\n");
        }
        const gks::PdfObject page = writer.reserveObject();
        const gks::PdfObject stream = writer.reserveObject();
        if (!writer.streamObject(stream, {}, commands)
            || !writer.object(page, "<< /Type /Page /Parent " + reference(pagesObject)
                + " /MediaBox [0 0 " + mediaBox.str()
                + "] /Resources " + resources() + " /Contents " + reference(stream) + " >>"))
        {
            return false;
        }
        pages.push_back(page);
        resetPage();
        return writer.flush();
    }

    void resetPage()
    {
        content.str({});
        activeClip.reset();
        usesCourier = false;
        patterns.clear();
        images.clear();
        resetAttributes();
    }

    bool finishDocument()
    {
        std::string kids;
        for (gks::PdfObject page : pages)
        {
            kids += reference(page) + ' ';
        }
        return writer.object(pagesObject, "<< /Type /Pages /Count " + std::to_string(pages.size())
                + " /Kids [" + kids + "] >>")
            && writer.object(rootObject, "<< /Type /Catalog /Pages " + reference(pagesObject) + " >>")
            && writer.finish(rootObject) && writer.flush();
    }

    std::unique_ptr<gks::FileOutput> output;
    gks::PdfWriter writer;
    const gks::PdfObject rootObject = writer.reserveObject();
    const gks::PdfObject pagesObject = writer.reserveObject();
    std::vector<gks::PdfObject> pages;
    std::ostringstream content;
    std::optional<Glimit> activeClip;
    std::optional<Gfloat> activeWidth;
    std::optional<Gint> activeLine;
    gks::FileStrokeStyle activeStroke;
    gks::FileStrokeStyle strokeStyle;
    std::optional<Gcobundl> strokeColor;
    std::optional<Gcobundl> fillColor;
    std::vector<Gcobundl> palette;
    gks::FilePageGeometry geometry;
    Gpagebackground backgroundPolicy = GPAGE_BACKGROUND_AUTO;
    bool grayscale;
    bool usesCourier = false;
    bool activeFont = false;
    gks::PdfObject courierFont = 0;
    std::vector<StreamResource> patterns;
    std::vector<StreamResource> images;
};
} // namespace

std::optional<Glimit> gks::setPdfPageSize(
    Workstation &workstation, const Gpagesize &size, const Glimit *viewport)
{
    PdfWorkstation *target = dynamic_cast<PdfWorkstation *>(&workstation);
    return target ? target->setPageSize(size, viewport) : std::nullopt;
}

std::optional<Glimit> gks::setPdfOrientation(
    Workstation &workstation, const Gpageorientation &orientation, const Glimit *viewport)
{
    PdfWorkstation *target = dynamic_cast<PdfWorkstation *>(&workstation);
    return target ? target->setOrientation(orientation, viewport) : std::nullopt;
}

std::optional<Glimit> gks::setPdfPlacement(
    Workstation &workstation, const Gpageplacement &placement, const Glimit *viewport)
{
    PdfWorkstation *target = dynamic_cast<PdfWorkstation *>(&workstation);
    return target ? target->setPlacement(placement, viewport) : std::nullopt;
}

void gks::selectPdfStrokeStyle(Workstation &workstation, const FileStrokeStyle &style)
{
    if (PdfWorkstation *target = dynamic_cast<PdfWorkstation *>(&workstation))
    {
        target->setStrokeStyle(style);
    }
}

bool gks::setPdfBackground(Workstation &workstation, Gpagebackground background)
{
    PdfWorkstation *target = dynamic_cast<PdfWorkstation *>(&workstation);
    return target && target->setBackground(background);
}

std::unique_ptr<gks::Workstation> gks::openPdf(const Gconn *connection)
{
    const std::optional<FileConnection> file = fileConnection(connection);
    if (!file)
    {
        return {};
    }
    std::string_view path = file->path;
    constexpr std::string_view flate = "flate:";
    const bool compression = path.substr(0, flate.size()) == flate;
    if (compression)
    {
        path.remove_prefix(flate.size());
    }
    if (path.empty() || (compression && !pdfSupportsFlate()))
    {
        return {};
    }

    return openPdfOutput(openBinaryFile(std::string(path)), file->landscape, file->grayscale, compression);
}

std::unique_ptr<gks::Workstation> gks::openPdfOutput(std::unique_ptr<FileOutput> output,
    bool landscape, bool grayscale, bool compression)
{
    if (!output || !output->stream() || (compression && !pdfSupportsFlate()))
    {
        return {};
    }
    std::unique_ptr<PdfWorkstation> workstation = std::make_unique<PdfWorkstation>(
        std::move(output), landscape, grayscale, compression);
    if (!workstation->ready())
    {
        return {};
    }
    return workstation;
}
