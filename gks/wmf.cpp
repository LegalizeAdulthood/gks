#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <gks/file_output.h>
#include <gks/polyline.h>
#include <gks/wmf.h>
#include <gks/wmf_objects.h>
#include <gks/wmf_writer.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <ostream>
#include <utility>

namespace
{
constexpr Glimit canvas{0, gks::wmfExtent, 0, gks::wmfExtent};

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

class WmfWorkstation : public gks::Workstation
{
public:
    WmfWorkstation(std::unique_ptr<gks::FileOutput> output, gks::FileFrameFactory nextFrame)
        : output(std::move(output)), nextFrame(std::move(nextFrame))
    {
        startFrame();
    }

    std::optional<Gipoint> rasterSize() const override { return gks::wmfRaster; }

    void polyline(const std::vector<Gpoint> &points, const Gtran &transform,
        [[maybe_unused]] Gint lineType, [[maybe_unused]] Gint colorIndex,
        [[maybe_unused]] Gfloat widthScale, [[maybe_unused]] const Glimit *clip) override
    {
        const std::vector<Gpoint> path = mapPath(points, transform);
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
        drawn = false;
        writer.words(META_SETMAPMODE, {MM_ANISOTROPIC});
        writer.words(META_SETWINDOWORG, {0, 0});
        writer.words(META_SETWINDOWEXT, {gks::wmfExtent, gks::wmfExtent});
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
        if (!selectPen(PS_SOLID, 1, RGB(0, 0, 0)))
        {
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
    unsigned frame = 1;
    bool drawn = false;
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
    return std::make_unique<WmfWorkstation>(std::move(output), numberedFileFrames(file->path));
}
