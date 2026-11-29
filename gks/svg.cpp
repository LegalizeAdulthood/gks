#include <gks/file_output.h>
#include <gks/svg.h>

#include <locale>
#include <ostream>
#include <sstream>
#include <utility>

namespace
{
constexpr Gfloat canvasSize = 500;
constexpr std::string_view documentStart =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"500\" height=\"500\""
    " viewBox=\"0 0 500 500\">\n";

class SvgWorkstation : public gks::Workstation
{
public:
    SvgWorkstation(std::unique_ptr<gks::FileOutput> output, gks::FileFrameFactory nextFrame)
        : output(std::move(output)), nextFrame(std::move(nextFrame))
    {
        body.imbue(std::locale::classic());
    }

    void polyline(const std::vector<Gpoint> &points, [[maybe_unused]] const Gtran &transform,
        [[maybe_unused]] Gint lineType, [[maybe_unused]] Gint colorIndex,
        [[maybe_unused]] Gfloat widthScale, [[maybe_unused]] const Glimit *clip) override
    {
        if (points.size() < 2)
        {
            return;
        }
        const char *command = "M";
        body << "<path fill=\"none\" stroke=\"#000000\" d=\"";
        for (Gpoint point : points)
        {
            body << command << point.x * canvasSize << ' ' << point.y * canvasSize;
            command = " L";
        }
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
