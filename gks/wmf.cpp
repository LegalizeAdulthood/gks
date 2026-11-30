#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <gks/file_output.h>
#include <gks/polyline.h>
#include <gks/postscript.h>
#include <gks/postscript_bounds.h>
#include <gks/wmf.h>
#include <gks/wmf_objects.h>
#include <gks/wmf_writer.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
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

COLORREF colorRef(const Gcobundl &color)
{
    const auto sample = [](Gfloat component)
    {
        return static_cast<BYTE>(std::lround(std::clamp(component, 0.0f, 1.0f) * 255));
    };
    return RGB(sample(color.red), sample(color.green), sample(color.blue));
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
        [[maybe_unused]] Gint lineType, Gint colorIndex,
        [[maybe_unused]] Gfloat widthScale, const Glimit *clip) override
    {
        const std::vector<Gpoint> path = mapPath(points, transform);
        const std::optional<Glimit> bounds = clipBounds(transform, clip);
        if (!bounds || path.size() < 2 || !gks::epsStrokeBounds(path, GLN_SOLID, 1, *bounds)
            || !selectClip(*bounds) || !selectPen(PS_SOLID, 1, colorRef(realizedColor(colorIndex))))
        {
            return;
        }
        if (std::all_of(path.begin(), path.end(), fitsPoint))
        {
            writePolyline(path);
        }
        else
        {
            gks::forEachClippedPolyline(path, canvas, [&](const std::vector<Gpoint> &run)
            {
                writePolyline(run);
            });
        }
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

    bool close() override
    {
        return (frame > 1 && !drawn && writer.good()) || commit();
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
    }

    void endClip()
    {
        if (activeClip)
        {
            objects.restore(writer);
            activeClip.reset();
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

    void writePolyline(const std::vector<Gpoint> &path)
    {
        if (path.size() < 2)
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
        gks::appendWmfWord(payload, static_cast<std::uint16_t>(path.size()));
        for (Gpoint point : path)
        {
            gks::appendWmfWord(payload, coord(point.x));
            gks::appendWmfWord(payload, coord(point.y));
        }
        drawn = writer.append(META_POLYLINE, payload) || drawn;
    }

    bool commit()
    {
        if (!output)
        {
            output = nextFrame(frame);
        }
        if (!output)
        {
            return false;
        }
        endClip();
        const std::optional<std::string> bytes = writer.finish(objects.capacity());
        std::ostream &stream = output->stream();
        if (bytes)
        {
            const std::string placeable = gks::wmfPlaceableHeader();
            stream.write(placeable.data(), placeable.size());
            stream.write(bytes->data(), bytes->size());
        }
        const bool written = bytes && stream.good();
        const bool closed = output->close();
        output.reset();
        if (!written || !closed)
        {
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
};
}

std::unique_ptr<gks::Workstation> gks::openWmf(const Gconn *connection)
{
    const std::optional<FileConnection> file = fileConnection(connection);
    if (!file)
    {
        return {};
    }
    std::unique_ptr<FileOutput> output = openBinaryFile(file->path);
    if (!output->stream())
    {
        return {};
    }
    return std::make_unique<WmfWorkstation>(std::move(output), numberedFileFrames(file->path), file->grayscale);
}
