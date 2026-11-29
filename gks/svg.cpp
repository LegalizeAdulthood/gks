#include <gks/file_output.h>
#include <gks/polyline.h>
#include <gks/svg.h>

#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <ostream>
#include <sstream>
#include <utility>

namespace
{
constexpr std::string_view documentStart =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"500\" height=\"500\""
    " viewBox=\"0 0 500 500\">\n";

bool finite(Gpoint point)
{
    return std::isfinite(point.x) && std::isfinite(point.y);
}

Gpoint svgPoint(Gpoint point, const Gtran &transform, Gfloat scale)
{
    Gpoint device = gks::mapWorkstationPoint(point, transform, scale);
    device.y = gks::svgCanvasSize - device.y;
    return device;
}

std::vector<Gpoint> mapPath(const std::vector<Gpoint> &points, const Gtran &transform)
{
    const Gfloat scale = gks::workstationScale(transform);
    std::vector<Gpoint> path;
    path.reserve(points.size());
    for (Gpoint point : points)
    {
        const Gpoint mapped = svgPoint(point, transform, scale);
        if (!finite(mapped))
        {
            return {};
        }
        path.push_back(mapped);
    }
    return path;
}

void writePath(std::ostream &out, const std::vector<Gpoint> &path)
{
    const char *command = "M";
    for (Gpoint point : path)
    {
        out << command << point.x << ' ' << point.y;
        command = " L";
    }
}

void svgNumbers(std::ostream &out)
{
    out.imbue(std::locale::classic());
    out << std::setprecision(std::numeric_limits<Gfloat>::max_digits10);
}

class SvgWorkstation : public gks::Workstation
{
public:
    SvgWorkstation(std::unique_ptr<gks::FileOutput> output, gks::FileFrameFactory nextFrame)
        : output(std::move(output)), nextFrame(std::move(nextFrame))
    {
        svgNumbers(body);
    }

    std::optional<Gipoint> rasterSize() const override { return gks::svgRaster; }

    void polyline(const std::vector<Gpoint> &points, const Gtran &transform,
        [[maybe_unused]] Gint lineType, [[maybe_unused]] Gint colorIndex,
        [[maybe_unused]] Gfloat widthScale, [[maybe_unused]] const Glimit *clip) override
    {
        const std::vector<Gpoint> path = mapPath(points, transform);
        if (path.size() < 2)
        {
            return;
        }
        body << "<path fill=\"none\" stroke=\"#000000\" d=\"";
        writePath(body, path);
        body << "\"/>\n";
    }

    bool clear([[maybe_unused]] Gclrflag flag) override
    {
        return body.str().empty() || commit();
    }

    bool close() override
    {
        return (frame > 1 && body.str().empty()) || commit();
    }

private:
    bool commit()
    {
        if (!output)
        {
            output = nextFrame(frame);
        }
        if (!output || !output->stream())
        {
            return false;
        }
        std::ostream &file = output->stream();
        file << documentStart << body.str() << "</svg>\n";
        const bool written = static_cast<bool>(file);
        const bool closed = output->close();
        output.reset();
        if (!written || !closed)
        {
            return false;
        }
        ++frame;
        body.str({});
        return true;
    }

    std::unique_ptr<gks::FileOutput> output;
    gks::FileFrameFactory nextFrame;
    std::ostringstream body;
    unsigned frame = 1;
};
} // namespace

std::unique_ptr<gks::Workstation> gks::openSvg(const Gconn *connection)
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
    return std::make_unique<SvgWorkstation>(std::move(output), numberedFileFrames(file->path));
}
