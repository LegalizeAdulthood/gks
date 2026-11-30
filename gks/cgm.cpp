#include <gks/cgm.h>
#include <gks/polyline.h>

#include <algorithm>
#include <cmath>

#include <ostream>
#include <utility>

namespace
{
class CgmWorkstation : public gks::Workstation
{
public:
    CgmWorkstation(std::unique_ptr<gks::FileOutput> output, cgm::Encoding encoding)
        : output(std::move(output)), writer(cgm::create(this->output->stream(), encoding))
    {
        writer->beginMetafile("GKS");
        writer->metafileVersion(1);
        writer->metafileDescription("GKS workstation output");
        writer->vdcType(cgm::VdcType::Integer);
        writer->metafileElementListEntries({cgm::MetafileElementSet::DrawingPlusControl});
    }

    void polyline(const std::vector<Gpoint> &points, const Gtran &transform,
        [[maybe_unused]] Gint lineType, [[maybe_unused]] Gint colorIndex,
        [[maybe_unused]] Gfloat widthScale, [[maybe_unused]] const Glimit *clip) override
    {
        if (points.size() < 2)
        {
            return;
        }
        std::vector<cgm::Point<int>> path;
        const Gfloat scale = gks::workstationScale(transform);
        for (const Gpoint &point : points)
        {
            const Gpoint mapped = gks::mapWorkstationPoint(point, transform, scale);
            path.push_back({quantize(mapped.x), quantize(mapped.y)});
        }
        beginPicture();
        writer->polyline(path);
    }

    bool clear([[maybe_unused]] Gclrflag flag) override
    {
        if (pictureOpen)
        {
            writer->endPicture();
            pictureOpen = false;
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
            writer->beginPictureBody();
            pictureOpen = true;
        }
    }

    std::unique_ptr<gks::FileOutput> output;
    std::unique_ptr<cgm::MetafileWriter> writer;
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
