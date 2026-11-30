#include <gks/cgm.h>
#include <gks/polyline.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <ostream>
#include <utility>

namespace
{
class CgmWorkstation : public gks::Workstation
{
public:
    CgmWorkstation(std::unique_ptr<gks::FileOutput> output, cgm::Encoding encoding)
        : output(std::move(output)), writer(cgm::create(this->output->stream(), encoding)),
          encoding(encoding)
    {
        writer->beginMetafile("GKS");
        writer->metafileVersion(1);
        writer->metafileDescription("GKS workstation output");
        writer->vdcType(cgm::VdcType::Integer);
        writer->metafileElementListEntries({cgm::MetafileElementSet::DrawingPlusControl});
    }

    void polyline(const std::vector<Gpoint> &points, const Gtran &transform,
        [[maybe_unused]] Gint lineType, [[maybe_unused]] Gint colorIndex,
        [[maybe_unused]] Gfloat widthScale, const Glimit *clip) override
    {
        const std::optional<Glimit> bounds = drawingBounds(transform, clip);
        if (!bounds || points.size() < 2 || !std::all_of(points.begin(), points.end(), finite))
        {
            return;
        }
        const Gfloat scale = gks::workstationScale(transform);
        gks::forEachClippedPolyline(points, *bounds, [&](const std::vector<Gpoint> &path)
        {
            beginPicture();
            selectClip(*bounds, transform, scale);
            writer->polyline(devicePath(path, transform, scale));
        });
    }

    bool clear([[maybe_unused]] Gclrflag flag) override
    {
        if (pictureOpen)
        {
            writer->endPicture();
            pictureOpen = false;
            activeClip.reset();
        }
        return update();
    }

    bool update() override { return static_cast<bool>(output->stream()); }

    bool close() override
    {
        const bool pictureClosed = clear(GALWAYS);
        writer->endMetafile();
        writer.reset();
        const bool written = static_cast<bool>(output->stream());
        return output->close() && pictureClosed && written;
    }

private:
    static bool finite(const Gpoint &point)
    {
        return std::isfinite(point.x) && std::isfinite(point.y);
    }

    static std::optional<Glimit> drawingBounds(const Gtran &transform, const Glimit *clip)
    {
        const Gfloat scale = gks::workstationScale(transform);
        if (!(scale > 0) || !std::isfinite(scale))
        {
            return std::nullopt;
        }
        const Glimit &window = transform.w;
        if (!clip)
        {
            return window;
        }
        const Glimit combined{std::max(window.xmin, clip->xmin), std::min(window.xmax, clip->xmax),
            std::max(window.ymin, clip->ymin), std::min(window.ymax, clip->ymax)};
        return combined.xmin <= combined.xmax && combined.ymin <= combined.ymax
            ? std::optional<Glimit>(combined) : std::nullopt;
    }

    static cgm::Point<int> devicePoint(Gpoint point, const Gtran &transform, Gfloat scale)
    {
        const Gpoint mapped = gks::mapWorkstationPoint(point, transform, scale);
        return {quantize(mapped.x), quantize(mapped.y)};
    }

    static std::vector<cgm::Point<int>> devicePath(const std::vector<Gpoint> &path,
        const Gtran &transform, Gfloat scale)
    {
        std::vector<cgm::Point<int>> converted;
        converted.reserve(path.size());
        for (const Gpoint &point : path)
        {
            converted.push_back(devicePoint(point, transform, scale));
        }
        return converted;
    }

    void selectClip(const Glimit &bounds, const Gtran &transform, Gfloat scale)
    {
        const cgm::Point<int> lo = devicePoint({bounds.xmin, bounds.ymin}, transform, scale);
        const cgm::Point<int> hi = devicePoint({bounds.xmax, bounds.ymax}, transform, scale);
        const std::array<int, 4> next{lo.x, lo.y, hi.x, hi.y};
        if (activeClip != next)
        {
            writer->clipRectangle(lo.x, lo.y, hi.x, hi.y);
            activeClip = next;
        }
    }

    static int quantize(Gfloat value)
    {
        return std::isfinite(value)
            ? static_cast<int>(std::lround(std::clamp(value, 0.0f, static_cast<Gfloat>(gks::cgmExtent))))
            : 0;
    }

    void beginPicture()
    {
        if (!pictureOpen)
        {
            writer->beginPicture("Picture " + std::to_string(++pictureNumber));
            writer->vdcExtent(0, 0, gks::cgmExtent, gks::cgmExtent);
            writer->beginPictureBody();
            if (encoding == cgm::Encoding::Binary)
            {
                writer->vdcIntegerPrecisionBinary(16);
            }
            else
            {
                writer->vdcIntegerPrecisionClearText(-gks::cgmExtent, gks::cgmExtent);
            }
            writer->clipIndicator(true);
            pictureOpen = true;
        }
    }

    std::unique_ptr<gks::FileOutput> output;
    std::unique_ptr<cgm::MetafileWriter> writer;
    const cgm::Encoding encoding;
    std::optional<std::array<int, 4>> activeClip;
    unsigned pictureNumber = 0;
    bool pictureOpen = false;
};

std::unique_ptr<gks::Workstation> openCgm(const Gconn *connection, cgm::Encoding encoding)
{
    return connection && *connection
        ? gks::openCgmOutput(gks::openBinaryFile(connection), encoding) : nullptr;
}
} // namespace

std::unique_ptr<gks::Workstation> gks::openCgmOutput(std::unique_ptr<FileOutput> output,
    cgm::Encoding encoding)
{
    return output && output->stream()
        ? std::make_unique<CgmWorkstation>(std::move(output), encoding) : nullptr;
}

std::unique_ptr<gks::Workstation> gks::openCgmBinary(const Gconn *connection)
{
    return openCgm(connection, cgm::Encoding::Binary);
}

std::unique_ptr<gks::Workstation> gks::openCgmClearText(const Gconn *connection)
{
    return openCgm(connection, cgm::Encoding::ClearText);
}
