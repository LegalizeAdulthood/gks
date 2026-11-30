#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <gks/file_output.h>
#include <gks/file_samples.h>
#include <gks/polyline.h>
#include <gks/postscript.h>
#include <gks/postscript_bounds.h>
#include <gks/stroke_text.h>
#include <gks/win32_text.h>
#include <gks/wmf.h>
#include <gks/wmf_objects.h>
#include <gks/wmf_writer.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <ostream>
#include <utility>

namespace
{
constexpr Glimit canvas{0, gks::wmfExtent, 0, gks::wmfExtent};

Glimit intersect(const Glimit &left, const Glimit &right)
{
    return {std::max(left.xmin, right.xmin), std::min(left.xmax, right.xmax),
        std::max(left.ymin, right.ymin), std::min(left.ymax, right.ymax)};
}

bool nonempty(const Glimit &bounds)
{
    return bounds.xmin < bounds.xmax && bounds.ymin < bounds.ymax;
}

Gpoint mapPoint(Gpoint point, const Gtran &transform, Gfloat scale)
{
    Gpoint device = gks::mapWorkstationPoint(point, transform, scale);
    device.y = gks::wmfExtent - device.y;
    return device;
}

bool finite(Gpoint point)
{
    return std::isfinite(point.x) && std::isfinite(point.y);
}

bool fitsCoordinate(Gfloat value)
{
    return value > std::numeric_limits<std::int16_t>::min() - 0.5
        && value < std::numeric_limits<std::int16_t>::max() + 0.5;
}

bool fitsPoint(Gpoint point)
{
    return fitsCoordinate(point.x) && fitsCoordinate(point.y);
}

std::uint16_t coord(Gfloat value)
{
    return static_cast<std::uint16_t>(std::lround(value));
}

std::vector<Gpoint> mapPath(const std::vector<Gpoint> &points, const Gtran &transform)
{
    const Gfloat scale = gks::workstationScale(transform);
    std::vector<Gpoint> path;
    path.reserve(points.size());
    for (Gpoint point : points)
    {
        const Gpoint mapped = mapPoint(point, transform, scale);
        if (!finite(mapped))
        {
            return {};
        }
        path.push_back(mapped);
    }
    return path;
}

void appendPoint(std::string &payload, Gpoint point)
{
    gks::appendWmfWord(payload, coord(point.x));
    gks::appendWmfWord(payload, coord(point.y));
}

COLORREF colorRef(const Gcobundl &color)
{
    const auto sample = [](Gfloat component)
    {
        return static_cast<BYTE>(std::lround(std::clamp(component, 0.0f, 1.0f) * 255));
    };
    return RGB(sample(color.red), sample(color.green), sample(color.blue));
}

std::string dib24(Guint width, Guint height, const std::vector<COLORREF> &colors)
{
    const std::size_t rowBytes = static_cast<std::size_t>(width) * 3;
    const std::size_t padding = (4 - rowBytes % 4) % 4;
    const std::uint32_t imageBytes = static_cast<std::uint32_t>((rowBytes + padding) * height);
    std::string bytes;
    gks::appendWmfDword(bytes, 40);
    gks::appendWmfDword(bytes, width);
    gks::appendWmfDword(bytes, height);
    gks::appendWmfWord(bytes, 1);
    gks::appendWmfWord(bytes, 24);
    gks::appendWmfDword(bytes, BI_RGB);
    gks::appendWmfDword(bytes, imageBytes);
    bytes.append(16, '\0');

    for (Guint y = height; y > 0; --y)
    {
        const std::size_t row = static_cast<std::size_t>(y - 1) * width;
        for (Guint x = 0; x < width; ++x)
        {
            const COLORREF color = colors[row + x];
            bytes += static_cast<char>(GetBValue(color));
            bytes += static_cast<char>(GetGValue(color));
            bytes += static_cast<char>(GetRValue(color));
        }
        bytes.append(padding, '\0');
    }
    return bytes;
}

using RectWords = std::array<std::uint16_t, 4>;

std::optional<Glimit> clipBounds(const Gtran &transform, const Glimit *clip)
{
    const Glimit window = clip ? intersect(transform.w, *clip) : transform.w;
    if (!nonempty(window))
    {
        return std::nullopt;
    }
    const Gfloat scale = gks::workstationScale(transform);
    const Gpoint first = mapPoint({window.xmin, window.ymax}, transform, scale);
    const Gpoint last = mapPoint({window.xmax, window.ymin}, transform, scale);
    const Glimit bounds = intersect({first.x, last.x, first.y, last.y}, canvas);
    return finite(first) && finite(last) && nonempty(bounds) ? std::optional<Glimit>{bounds} : std::nullopt;
}

std::optional<RectWords> rectClip(const Glimit &area)
{
    const Gfloat left = std::ceil(area.xmin);
    const Gfloat right = std::floor(area.xmax) + 1;
    const Gfloat top = std::ceil(area.ymin);
    const Gfloat bottom = std::floor(area.ymax) + 1;
    if (!(left < right && top < bottom))
    {
        return std::nullopt;
    }
    return RectWords{coord(bottom), coord(right), coord(top), coord(left)};
}

struct PatternBasis
{
    Gpoint origin;
    Gpoint x;
    Gpoint y;

    std::optional<std::size_t> sample(double deviceX, double deviceY, Gidim size) const
    {
        const double determinant = static_cast<double>(x.x) * y.y - static_cast<double>(x.y) * y.x;
        if (determinant == 0 || !std::isfinite(determinant))
        {
            return std::nullopt;
        }
        const double dx = deviceX - origin.x;
        const double dy = deviceY - origin.y;
        const double u = (dx * y.y - dy * y.x) / determinant;
        const double v = (dy * x.x - dx * x.y) / determinant;
        if (!std::isfinite(u) || !std::isfinite(v))
        {
            return std::nullopt;
        }
        const Guint column = std::min(size.x_dim - 1, static_cast<Guint>((u - std::floor(u)) * size.x_dim));
        const Guint fromBottom = std::min(size.y_dim - 1, static_cast<Guint>((v - std::floor(v)) * size.y_dim));
        return static_cast<std::size_t>(size.y_dim - 1 - fromBottom) * size.x_dim + column;
    }
};

using PatternRuns = std::map<COLORREF, std::vector<RectWords>>;

void appendPatternRuns(PatternRuns &runs, const std::vector<Gpoint> &span, const Glimit &clip,
    const PatternBasis &basis, Gidim size, const std::vector<COLORREF> &colors)
{
    const Gfloat left = std::max(span.front().x, clip.xmin);
    const Gfloat right = std::min(span.back().x, clip.xmax);
    if (!(left < right))
    {
        return;
    }
    const int first = static_cast<int>(std::ceil(left - 0.5f));
    const int last = static_cast<int>(std::ceil(right - 0.5f));
    const std::uint16_t top = coord(span.front().y);
    int start = first;
    std::optional<COLORREF> paint;
    for (int x = first; x <= last; ++x)
    {
        const std::optional<std::size_t> sample = x < last ? basis.sample(x + 0.5, top + 0.5, size) : std::nullopt;
        const std::optional<COLORREF> next = sample ? std::optional<COLORREF>{colors[*sample]} : std::nullopt;
        if (next != paint)
        {
            if (paint)
            {
                runs[*paint].push_back({static_cast<std::uint16_t>(top + 1),
                    static_cast<std::uint16_t>(x), top, static_cast<std::uint16_t>(start)});
            }
            paint = next;
            start = x;
        }
    }
}

class MeasurementDc
{
public:
    MeasurementDc() = default;
    MeasurementDc(const MeasurementDc &) = delete;
    MeasurementDc &operator=(const MeasurementDc &) = delete;

    ~MeasurementDc()
    {
        if (dc)
        {
            DeleteDC(dc);
        }
    }

    HDC get()
    {
        if (!dc)
        {
            dc = CreateCompatibleDC(nullptr);
        }
        return dc;
    }

private:
    HDC dc = nullptr;
};

std::optional<std::string> fontRecord(const LOGFONTW &font)
{
    const LONG numbers[]{font.lfHeight, font.lfWidth, font.lfEscapement, font.lfOrientation, font.lfWeight};
    std::string record;
    for (LONG value : numbers)
    {
        if (value < std::numeric_limits<std::int16_t>::min() || value > std::numeric_limits<std::int16_t>::max())
        {
            return std::nullopt;
        }
        gks::appendWmfWord(record, static_cast<std::uint16_t>(value));
    }
    const BYTE settings[]{font.lfItalic, font.lfUnderline, font.lfStrikeOut, font.lfCharSet,
        font.lfOutPrecision, font.lfClipPrecision, font.lfQuality, font.lfPitchAndFamily};
    for (BYTE value : settings)
    {
        record += static_cast<char>(value);
    }
    for (wchar_t value : font.lfFaceName)
    {
        if (value > 127)
        {
            return std::nullopt;
        }
        record += static_cast<char>(value);
        if (value == 0)
        {
            record.resize(18 + LF_FACESIZE, '\0');
            return record;
        }
    }
    return std::nullopt;
}

std::optional<std::wstring> wmfWideText(std::string_view text)
{
    if (text.empty() || text.size() > 8192)
    {
        return std::nullopt;
    }
    std::wstring wide;
    wide.reserve(text.size());
    for (unsigned char byte : text)
    {
        // Latin-1 and Windows-1252 share the printable bytes in these ranges.
        if (byte < 32 || (byte >= 127 && byte < 160))
        {
            return std::nullopt;
        }
        wide += static_cast<wchar_t>(byte);
    }
    return wide;
}

struct NativeWmfText
{
    Gpoint position;
    Gextent extent;
    std::string font;
};

class WmfWorkstation : public gks::Workstation
{
public:
    WmfWorkstation(std::unique_ptr<gks::FileOutput> output, gks::FileFrameFactory nextFrame,
        bool grayscale)
        : output(std::move(output)), nextFrame(std::move(nextFrame)), grayscale(grayscale)
    {
        startFrame();
    }

    std::optional<Gipoint> rasterSize() const override { return gks::wmfRaster; }

    void polyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint colorIndex, Gfloat widthScale, const Glimit *clip) override
    {
        const std::vector<Gpoint> path = mapPath(points, transform);
        const std::optional<Glimit> bounds = clipBounds(transform, clip);
        if (!bounds || path.size() < 2)
        {
            return;
        }

        const Gfloat width = std::isfinite(widthScale) ? std::clamp(widthScale, 1.0f, 64.0f) : 1;
        const COLORREF color = colorRef(realizedColor(colorIndex));
        const auto draw = [&](const std::vector<Gpoint> &run)
        {
            if (gks::epsStrokeBounds(run, GLN_SOLID, width, *bounds) && selectClip(*bounds)
                && selectPen(PS_SOLID, coord(width), color))
            {
                writePolyline(run);
            }
        };
        if (std::all_of(path.begin(), path.end(), fitsPoint))
        {
            gks::forEachDashedPolyline(path, lineType, draw, width);
        }
        else
        {
            drawOversizedStroke(path, *bounds, lineType, width, draw);
        }
    }

    bool drawOrientedMarker(const Gpoint &center, const Gtran &transform, const Glimit *clip,
        Gint type, [[maybe_unused]] Gfloat size, Gint colorIndex, Gfloat deviceRadius,
        const Gpoint &markerUp) override
    {
        if (type < GMK_DOT || type > GMK_DIAGONAL_CROSS)
        {
            return false;
        }
        const Gpoint position = mapPoint(center, transform, gks::workstationScale(transform));
        const Gfloat stretch = std::hypot(markerUp.x, markerUp.y);
        if (!finite(position) || !std::isfinite(stretch) || !(stretch > 0))
        {
            return false;
        }
        const Gfloat radius = type == GMK_DOT ? 0.5f : std::min(64.0f, deviceRadius * stretch);
        const double angle = std::atan2(static_cast<double>(markerUp.x), markerUp.y);
        const std::optional<Glimit> bounds = clipBounds(transform, clip);
        if (!bounds || !gks::epsMarkerBounds(position, type, radius, angle, *bounds) || !selectClip(*bounds))
        {
            return true;
        }

        objects.save(writer);
        const COLORREF color = colorRef(realizedColor(colorIndex));
        if (type == GMK_DOT || type == GMK_CIRCLE)
        {
            drawEllipseMarker(position, radius, color, type == GMK_DOT);
        }
        else if (selectPen(PS_SOLID, 1, color))
        {
            drawMarkerAxes(position, radius, type, angle);
        }
        objects.restore(writer);
        return true;
    }

    void fillArea(const gks::FillArea &area, const Gtran &transform) override
    {
        const Glimit *clip = area.clip ? &*area.clip : nullptr;
        if (area.interior == GHATCH)
        {
            // Native hatch brushes are spaced in playback device pixels.
            gks::forEachGliHatchSpan(area.points, transform.w, clip, area.styleIndex,
                [&](const std::vector<Gpoint> &run) { polyline(run, transform, GLN_SOLID, area.colorIndex, 1, clip); });
            return;
        }
        const std::optional<Glimit> bounds = clipBounds(transform, clip);
        std::vector<Gpoint> path = mapPath(area.points, transform);
        if (!bounds || path.size() < 3)
        {
            return;
        }

        const bool hollow = area.interior == GHOLLOW;
        const bool visible = hollow ? gks::epsOutlineBounds(path, *bounds).has_value()
            : gks::epsPolygonBounds(path, *bounds).has_value();
        if (!visible || !selectClip(*bounds))
        {
            return;
        }

        const COLORREF color = colorRef(realizedColor(area.colorIndex));
        objects.save(writer);
        if (hollow && selectPen(PS_SOLID, 1, color))
        {
            path.push_back(path.front());
            if (std::all_of(path.begin(), path.end(), fitsPoint))
            {
                writePolyline(path);
            }
            else
            {
                drawOversizedStroke(path, *bounds, GLN_SOLID, 1,
                    [&](const std::vector<Gpoint> &run) { writePolyline(run); });
            }
        }
        else if (!hollow && selectPen(PS_NULL, 0, 0))
        {
            if (area.interior == GPATTERN)
            {
                drawPattern(area, transform, path, *bounds);
            }
            else if (selectBrush(BS_SOLID, color))
            {
                writePolygon(path, *bounds);
            }
        }
        objects.restore(writer);
    }

    void drawText(const gks::Text &text, const Gtran &transform) override
    {
        const Glimit *clip = text.clip ? &*text.clip : nullptr;
        const std::optional<NativeWmfText> layout = nativeText(text, transform);
        if (!layout)
        {
            const gks::Text stroke = gks::win32StrokeText(text);
            gks::forEachTextStroke(stroke, [&](const std::vector<Gpoint> &run)
            {
                polyline(run, transform, GLN_SOLID, text.colorIndex, 1, clip);
            });
            return;
        }
        const std::optional<Glimit> bounds = clipBounds(transform, clip);
        const Gextent &extent = layout->extent;
        if (!bounds || !gks::epsPolygonBounds(mapPath(
            {extent.corner_1, extent.corner_2, extent.corner_3, extent.corner_4}, transform), *bounds)
            || !selectClip(*bounds)
            || !objects.select(writer, gks::WmfObjectKind::Font, META_CREATEFONTINDIRECT, layout->font))
        {
            return;
        }

        const COLORREF color = colorRef(realizedColor(text.colorIndex));
        if (activeTextColor != color)
        {
            std::string field;
            gks::appendWmfDword(field, color);
            writer.append(META_SETTEXTCOLOR, field);
            activeTextColor = color;
        }

        std::string record;
        gks::appendWmfWord(record, coord(layout->position.y));
        gks::appendWmfWord(record, coord(layout->position.x));
        gks::appendWmfWord(record, static_cast<std::uint16_t>(text.string.size()));
        gks::appendWmfWord(record, 0);
        record += text.string;
        drawn = writer.append(META_EXTTEXTOUT, record) || drawn;
    }

    bool textExtent(const gks::Text &text, const Gtran &transform, Gextent &extent) const override
    {
        const std::optional<NativeWmfText> layout = nativeText(text, transform);
        extent = layout ? layout->extent : gks::strokeTextExtent(gks::win32StrokeText(text));
        return true;
    }

    void cellArray(const gks::CellArray &array, const Gtran &transform) override
    {
        const Glimit *clip = array.clip ? &*array.clip : nullptr;
        const std::optional<Glimit> bounds = clipBounds(transform, clip);
        const Gfloat scale = gks::workstationScale(transform);
        const Gpoint first = mapPoint(array.rectangle.ul, transform, scale);
        const Gpoint last = mapPoint(array.rectangle.lr, transform, scale);
        const Glimit destination{std::min(first.x, last.x), std::max(first.x, last.x),
            std::min(first.y, last.y), std::max(first.y, last.y)};
        if (!bounds || !finite(first) || !finite(last) || !nonempty(intersect(destination, *bounds)))
        {
            return;
        }

        const Gidim size = array.dimensions;
        constexpr unsigned maxDimension = std::numeric_limits<std::int16_t>::max();
        if (size.x_dim == 0 || size.y_dim == 0 || size.x_dim > maxDimension || size.y_dim > maxDimension
            || !fitsPoint(first) || !fitsPoint(last))
        {
            writer.fail();
            return;
        }
        const long width = std::lround(destination.xmax) - std::lround(destination.xmin);
        const long height = std::lround(destination.ymax) - std::lround(destination.ymin);
        if (width > maxDimension || height > maxDimension)
        {
            writer.fail();
            return;
        }
        if (width == 0 || height == 0 || !selectClip(*bounds))
        {
            return;
        }

        writeCellDib(array, destination, static_cast<std::uint16_t>(width),
            static_cast<std::uint16_t>(height), first.x > last.x, first.y > last.y);
    }

    void setColor(Gint index, const Gcobundl &color) override { palette[index] = color; }

    gks::ColorRead readColors(Gint first, std::size_t count, Gcobundl *colors) const override
    {
        for (std::size_t i = 0; i < count; ++i)
        {
            colors[i] = realizedColor(first + static_cast<Gint>(i));
        }
        return gks::ColorRead::Complete;
    }

    bool clear(Gclrflag flag) override
    {
        return writer.good() && (!drawn || commit());
    }

    bool clearForRegeneration() override
    {
        if (!writer.good())
        {
            return false;
        }
        startFrame();
        return true;
    }

    bool update() override
    {
        if (writer.good() && output && !output->stream().flush())
        {
            writer.fail();
        }
        return writer.good();
    }

    bool close() override
    {
        if (!writer.good())
        {
            if (output)
            {
                output->close();
                output.reset();
            }
            return false;
        }
        return (frame > 1 && !drawn) || commit();
    }

private:
    void startFrame()
    {
        writer = {};
        objects = {};
        activeClip.reset();
        backgroundStarted = false;
        drawn = false;
        writer.words(META_SETMAPMODE, {MM_ANISOTROPIC});
        writer.words(META_SETWINDOWORG, {0, 0});
        writer.words(META_SETWINDOWEXT, {gks::wmfExtent, gks::wmfExtent});
        writer.words(META_SETPOLYFILLMODE, {ALTERNATE});
        writer.words(META_SETBKMODE, {TRANSPARENT});
        writer.words(META_SETSTRETCHBLTMODE, {COLORONCOLOR});
        writer.words(META_SETTEXTALIGN, {TA_LEFT | TA_BASELINE | TA_NOUPDATECP});
        activeTextColor.reset();
    }

    std::optional<NativeWmfText> nativeText(const gks::Text &text, const Gtran &transform) const
    {
        const std::optional<std::wstring> wide = wmfWideText(text.string);
        if (!wide || text.font.prec != GP_STRING)
        {
            return std::nullopt;
        }
        HDC dc = measurement.get();
        const std::optional<gks::Win32MetafileLayout> layout = dc
            ? gks::measureWin32MetafileText(dc, text, transform, *wide) : std::nullopt;
        if (!layout)
        {
            return std::nullopt;
        }
        const Gpoint position = mapPoint(layout->baseline, transform, gks::workstationScale(transform));
        std::optional<std::string> font = fontRecord(layout->font);
        if (!font || !fitsPoint(position))
        {
            return std::nullopt;
        }
        return NativeWmfText{position, layout->extent, std::move(*font)};
    }

    void endClip()
    {
        if (activeClip)
        {
            objects.restore(writer);
            activeClip.reset();
            activeTextColor.reset();
        }
    }

    bool selectClip(const Glimit &area)
    {
        const std::optional<RectWords> clip = rectClip(area);
        if (!clip || !writer.good())
        {
            return false;
        }
        if (clip == activeClip)
        {
            return true;
        }

        endClip();
        startBackground();
        objects.save(writer);
        writer.words(META_INTERSECTCLIPRECT, {(*clip)[0], (*clip)[1], (*clip)[2], (*clip)[3]});
        activeClip = clip;
        return writer.good();
    }

    Gcobundl realizedColor(Gint index) const
    {
        return gks::fileColor(palette[index], grayscale);
    }

    void startBackground()
    {
        if (backgroundStarted)
        {
            return;
        }
        backgroundStarted = true;
        const COLORREF color = colorRef(realizedColor(0));
        if (color != RGB(255, 255, 255))
        {
            objects.save(writer);
            if (selectPen(PS_NULL, 0, 0) && selectBrush(BS_SOLID, color))
            {
                writer.words(META_RECTANGLE, {gks::wmfExtent + 1, gks::wmfExtent + 1, 0, 0});
            }
            objects.restore(writer);
        }
    }

    bool selectBrush(std::uint16_t style, COLORREF color, std::uint16_t hatch = 0)
    {
        std::string brush;
        gks::appendWmfWord(brush, style);
        gks::appendWmfDword(brush, color);
        gks::appendWmfWord(brush, hatch);
        return objects.select(writer, gks::WmfObjectKind::Brush, META_CREATEBRUSHINDIRECT, brush);
    }

    bool selectPen(std::uint16_t style, std::uint16_t width, COLORREF color)
    {
        std::string pen;
        gks::appendWmfWord(pen, style);
        gks::appendWmfWord(pen, width);
        gks::appendWmfWord(pen, 0);
        gks::appendWmfDword(pen, color);
        return objects.select(writer, gks::WmfObjectKind::Pen, META_CREATEPENINDIRECT, pen);
    }

    void drawEllipseMarker(Gpoint center, Gfloat radius, COLORREF color, bool dot)
    {
        if (selectPen(dot ? PS_NULL : PS_SOLID, dot ? 0 : 1, dot ? 0 : color)
            && selectBrush(dot ? BS_SOLID : BS_NULL, dot ? color : 0))
        {
            drawn = writer.words(META_ELLIPSE, {coord(center.y + radius), coord(center.x + radius),
                coord(center.y - radius), coord(center.x - radius)}) || drawn;
        }
    }

    void drawMarkerAxes(Gpoint center, Gfloat radius, Gint type, double angle)
    {
        const double sine = std::sin(angle);
        const double cosine = std::cos(angle);
        const auto axis = [&](Gpoint unit)
        {
            const Gfloat x = static_cast<Gfloat>(radius * (unit.x * cosine - unit.y * sine));
            const Gfloat y = static_cast<Gfloat>(radius * (unit.x * sine + unit.y * cosine));
            writePolyline({{center.x - x, center.y - y}, {center.x + x, center.y + y}});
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

    static void drawOversizedStroke(const std::vector<Gpoint> &path, const Glimit &clip,
        Gint type, Gfloat width, const gks::PolylineVisitor &draw)
    {
        const Glimit padded{clip.xmin - width, clip.xmax + width, clip.ymin - width, clip.ymax + width};
        if (gks::lineDashPattern(type).size() == 0)
        {
            gks::forEachClippedPolyline(path, padded, draw);
            return;
        }

        double cycle = 0;
        for (Gint dash : gks::lineDashPattern(type))
        {
            cycle += static_cast<double>(dash) * width;
        }
        const auto distance = [](Gpoint first, Gpoint last)
        {
            return std::hypot(static_cast<double>(last.x) - first.x, static_cast<double>(last.y) - first.y);
        };
        double phase = 0;
        for (std::size_t i = 1; i < path.size(); ++i)
        {
            const Gpoint first = path[i - 1];
            const Gpoint last = path[i];
            gks::forEachClippedPolyline({first, last}, padded, [&](const std::vector<Gpoint> &run)
            {
                const double offset = phase + std::fmod(distance(first, run.front()), cycle);
                gks::forEachDashedPolyline(run, type, draw, width, offset);
            });
            phase = std::fmod(phase + std::fmod(distance(first, last), cycle), cycle);
        }
    }

    void writeCellDib(const gks::CellArray &array, const Glimit &destination,
        std::uint16_t width, std::uint16_t height, bool reverseX, bool reverseY)
    {
        const Gidim size = array.dimensions;
        std::vector<COLORREF> colors(static_cast<std::size_t>(size.x_dim) * size.y_dim);
        for (Guint row = 0; row < size.y_dim; ++row)
        {
            const Guint directedRow = reverseY ? size.y_dim - 1 - row : row;
            gks::forEachCellColorInRow(array, row, [&](Gint index) { return realizedColor(index); },
                [&](Guint column, const Gcobundl &color)
                {
                    const Guint directedColumn = reverseX ? size.x_dim - 1 - column : column;
                    colors[static_cast<std::size_t>(directedRow) * size.x_dim + directedColumn] = colorRef(color);
                });
        }
        std::string record;
        gks::appendWmfDword(record, SRCCOPY);
        for (std::uint16_t field : {std::uint16_t{DIB_RGB_COLORS}, static_cast<std::uint16_t>(size.y_dim),
            static_cast<std::uint16_t>(size.x_dim), std::uint16_t{0}, std::uint16_t{0}, height, width,
            coord(destination.ymin), coord(destination.xmin)})
        {
            gks::appendWmfWord(record, field);
        }
        record += dib24(size.x_dim, size.y_dim, colors);
        drawn = writer.append(META_STRETCHDIB, record) || drawn;
    }

    void drawPattern(const gks::FillArea &area, const Gtran &transform,
        const std::vector<Gpoint> &path, const Glimit &bounds)
    {
        const gks::IndexedPattern &tile = area.indexedPattern ? *area.indexedPattern : gks::fileDefaultPattern();
        if (tile.colors.empty() || tile.dimensions.x_dim == 0 || tile.dimensions.y_dim == 0)
        {
            return;
        }
        std::vector<COLORREF> colors;
        colors.reserve(tile.colors.size());
        for (Gint index : tile.colors)
        {
            colors.push_back(colorRef(realizedColor(index)));
        }

        // A DIB brush tiles in playback device pixels. A uniform tile keeps
        // its color at any playback scale or brush origin.
        if (std::all_of(colors.begin(), colors.end(), [&](COLORREF color) { return color == colors.front(); }))
        {
            std::string brush;
            gks::appendWmfWord(brush, BS_DIBPATTERNPT);
            gks::appendWmfWord(brush, DIB_RGB_COLORS);
            brush += dib24(1, 1, {colors.front()});
            if (objects.select(writer, gks::WmfObjectKind::Brush, META_DIBCREATEPATTERNBRUSH, brush))
            {
                writePolygon(path, bounds);
            }
            return;
        }

        const Gfloat scale = gks::workstationScale(transform);
        const PatternBasis basis{mapPoint(area.patternReference, transform, scale),
            {area.patternWidth.x * scale, -area.patternWidth.y * scale},
            {area.patternHeight.x * scale, -area.patternHeight.y * scale}};
        std::vector<Gpoint> shifted = path;
        for (Gpoint &point : shifted)
        {
            point.y -= 0.5f;
        }
        const Glimit scan{bounds.xmin, bounds.xmax, bounds.ymin - 0.5f, bounds.ymax - 0.5f};
        const Gtran identity{canvas, canvas};
        PatternRuns runs;
        gks::forEachFillSpan(shifted, identity, &scan, [&](const std::vector<Gpoint> &span)
        {
            appendPatternRuns(runs, span, bounds, basis, tile.dimensions, colors);
        });

        for (const std::pair<const COLORREF, std::vector<RectWords>> &color : runs)
        {
            if (selectBrush(BS_SOLID, color.first))
            {
                for (const RectWords &run : color.second)
                {
                    std::string record;
                    gks::appendWmfDword(record, PATCOPY);
                    gks::appendWmfWord(record, static_cast<std::uint16_t>(run[0] - run[2]));
                    gks::appendWmfWord(record, static_cast<std::uint16_t>(run[1] - run[3]));
                    gks::appendWmfWord(record, run[2]);
                    gks::appendWmfWord(record, run[3]);
                    drawn = writer.append(META_PATBLT, record) || drawn;
                }
            }
        }
    }

    void writePolygon(std::vector<Gpoint> path, const Glimit &bounds)
    {
        if (!std::all_of(path.begin(), path.end(), fitsPoint))
        {
            path = gks::clipFillContour(path, bounds);
        }
        if (path.size() < 3)
        {
            return;
        }
        if (path.size() > std::numeric_limits<std::uint16_t>::max()
            || !std::all_of(path.begin(), path.end(), fitsPoint))
        {
            writer.fail();
            return;
        }
        std::string payload;
        payload.reserve(2 + 4 * path.size());
        gks::appendWmfWord(payload, static_cast<std::uint16_t>(path.size()));
        for (Gpoint point : path)
        {
            appendPoint(payload, point);
        }
        drawn = writer.append(META_POLYGON, payload) || drawn;
    }

    void writePolyline(const std::vector<Gpoint> &path)
    {
        if (path.size() < 2)
        {
            return;
        }
        if (!std::all_of(path.begin(), path.end(), fitsPoint))
        {
            writer.fail();
            return;
        }
        constexpr std::size_t maxPoints = std::numeric_limits<std::uint16_t>::max();
        for (std::size_t first = 0; first < path.size() - 1;)
        {
            const std::size_t count = std::min(maxPoints, path.size() - first);
            std::string payload;
            payload.reserve(2 + 4 * count);
            gks::appendWmfWord(payload, static_cast<std::uint16_t>(count));
            for (std::size_t i = first; i < first + count; ++i)
            {
                appendPoint(payload, path[i]);
            }
            drawn = writer.append(META_POLYLINE, payload) || drawn;
            first += count - 1;
        }
    }

    bool commit()
    {
        if (!output && nextFrame)
        {
            output = nextFrame(frame);
        }
        if (!output)
        {
            writer.fail();
            return false;
        }
        endClip();
        startBackground();
        const std::optional<std::string> bytes = writer.finish(objects.capacity());
        std::ostream &stream = output->stream();
        if (bytes)
        {
            const std::string placeable = gks::wmfPlaceableHeader();
            stream.write(placeable.data(), placeable.size());
            stream.write(bytes->data(), bytes->size());
        }
        const bool written = bytes && static_cast<bool>(stream.flush());
        const bool closed = output->close();
        output.reset();
        if (!written || !closed)
        {
            writer.fail();
            return false;
        }
        ++frame;
        startFrame();
        return true;
    }

    std::unique_ptr<gks::FileOutput> output;
    gks::FileFrameFactory nextFrame;
    gks::WmfWriter writer;
    gks::WmfObjects objects;
    std::optional<RectWords> activeClip;
    unsigned frame = 1;
    bool drawn = false;
    bool backgroundStarted = false;
    std::vector<Gcobundl> palette = gks::makeWorkstationColorTable(gks::postScriptColorCount,
        gks::postScriptColors.data(), static_cast<Gint>(gks::postScriptColors.size()));
    bool grayscale;
    mutable MeasurementDc measurement;
    std::optional<COLORREF> activeTextColor;
};
}

std::unique_ptr<gks::Workstation> gks::openWmf(const Gconn *connection)
{
    const std::optional<FileConnection> file = fileConnection(connection);
    if (!file)
    {
        return {};
    }
    return openWmfOutput(openBinaryFile(file->path), numberedFileFrames(file->path), file->grayscale);
}

std::unique_ptr<gks::Workstation> gks::openWmfOutput(std::unique_ptr<FileOutput> output,
    FileFrameFactory nextFrame, bool grayscale)
{
    if (!output || !output->stream())
    {
        return {};
    }
    return std::make_unique<WmfWorkstation>(std::move(output), std::move(nextFrame), grayscale);
}
