#include <gks/file_output.h>
#include <gks/wmf.h>
#include <gks/wmf_writer.h>

#include <cmath>
#include <ostream>
#include <utility>

namespace
{
class WmfWorkstation : public gks::Workstation
{
public:
    WmfWorkstation(std::unique_ptr<gks::FileOutput> output, gks::FileFrameFactory nextFrame)
        : output(std::move(output)), nextFrame(std::move(nextFrame)) {}

    void polyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint colorIndex, Gfloat widthScale, const Glimit *clip) override
    {
        if (points.size() < 2 || points.size() > 65535)
        {
            return;
        }
        std::string payload;
        gks::appendWmfWord(payload, static_cast<std::uint16_t>(points.size()));
        for (Gpoint point : points)
        {
            if (!(point.x >= -65 && point.x <= 65 && point.y >= -65 && point.y <= 65))
            {
                writer.fail();
                return;
            }
            gks::appendWmfWord(payload, static_cast<std::uint16_t>(std::lround(point.x * gks::wmfExtent)));
            gks::appendWmfWord(payload, static_cast<std::uint16_t>(std::lround(point.y * gks::wmfExtent)));
        }
        drawn = writer.append(0x0325, payload) || drawn;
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
        const std::optional<std::string> bytes = writer.finish();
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
        writer = {};
        drawn = false;
        return true;
    }

    std::unique_ptr<gks::FileOutput> output;
    gks::FileFrameFactory nextFrame;
    gks::WmfWriter writer;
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
