#include <gks/postscript.h>
#include <gks/polyline.h>

#include <fstream>
#include <sstream>
#include <utility>

namespace
{
void writePoint(std::ostream &out, Gpoint point)
{
    out << point.x << ' ' << point.y;
}

void writePath(std::ostream &out, const std::vector<Gpoint> &path)
{
    out << "newpath\n";
    writePoint(out, path.front());
    out << " moveto\n";
    for (std::size_t index = 1; index < path.size(); ++index)
    {
        writePoint(out, path[index]);
        out << " lineto\n";
    }
}

class PostScriptWorkstation : public gks::Workstation
{
public:
    PostScriptWorkstation(std::ofstream output, bool landscape)
        : stream(std::move(output)), landscape(landscape)
    {
        stream << "%!PS-Adobe-3.0\n%%LanguageLevel: 2\n%%Pages: (atend)\n"
            "%%EndComments\n%%BeginProlog\n%%EndProlog\n";
    }

    void polyline(const std::vector<Gpoint> &points, const Gtran &transform,
        [[maybe_unused]] Gint lineType, [[maybe_unused]] Gint colorIndex,
        [[maybe_unused]] Gfloat widthScale, [[maybe_unused]] const Glimit *clip) override
    {
        gks::forEachDevicePolyline(points, transform, [&](const std::vector<Gpoint> &path)
        {
            writePath(body, path);
            body << "stroke\n";
        });
    }

    std::optional<Gipoint> rasterSize() const override
    {
        return gks::postScriptRaster(landscape);
    }

    bool clear([[maybe_unused]] Gclrflag flag) override
    {
        return completePage();
    }

    bool update() override
    {
        stream.flush();
        return static_cast<bool>(stream);
    }

    bool close() override
    {
        completePage();
        stream << "%%Trailer\n%%Pages: " << pages << "\n%%EOF\n";
        stream.close();
        return static_cast<bool>(stream);
    }

private:
    bool completePage()
    {
        const std::string commands = body.str();
        if (commands.empty())
        {
            return static_cast<bool>(stream);
        }
        ++pages;
        const Gint width = landscape ? gks::letterHeight : gks::letterWidth;
        const Gint height = landscape ? gks::letterWidth : gks::letterHeight;
        stream << "%%Page: " << pages << ' ' << pages
            << "\n%%PageOrientation: " << (landscape ? "Landscape" : "Portrait")
            << "\n%%BeginPageSetup\n<< /PageSize [" << width << ' ' << height
            << "] >> setpagedevice\ngsave\n" << gks::postScriptMargin << ' '
            << gks::postScriptMargin << " translate\n%%EndPageSetup\n" << commands
            << "grestore\nshowpage\n";
        body.str({});
        return static_cast<bool>(stream);
    }

    std::ofstream stream;
    std::ostringstream body;
    unsigned pages = 0;
    bool landscape;
};
} // namespace

std::unique_ptr<gks::Workstation> gks::openPostScript(const Gconn *connection)
{
    if (!connection || !*connection)
    {
        return {};
    }
    constexpr std::string_view landscapeOption = "landscape:";
    std::string_view path = connection;
    const bool landscape = path.substr(0, landscapeOption.size()) == landscapeOption;
    if (landscape)
    {
        path.remove_prefix(landscapeOption.size());
    }
    std::ofstream stream(std::string(path), std::ios::binary);
    if (!stream)
    {
        return {};
    }
    return std::make_unique<PostScriptWorkstation>(std::move(stream), landscape);
}
