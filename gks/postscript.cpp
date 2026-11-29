#include <gks/postscript.h>
#include <gks/polyline.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <utility>

namespace
{
bool finitePoint(Gpoint point)
{
    return std::isfinite(point.x) && std::isfinite(point.y);
}

bool equalLimits(const Glimit &first, const Glimit &second)
{
    return first.xmin == second.xmin && first.xmax == second.xmax
        && first.ymin == second.ymin && first.ymax == second.ymax;
}

Glimit intersect(const Glimit &first, const Glimit &second)
{
    return {std::max(first.xmin, second.xmin), std::min(first.xmax, second.xmax),
        std::max(first.ymin, second.ymin), std::min(first.ymax, second.ymax)};
}

bool nonempty(const Glimit &bounds)
{
    return bounds.xmin < bounds.xmax && bounds.ymin < bounds.ymax
        && finitePoint({bounds.xmin, bounds.ymin}) && finitePoint({bounds.xmax, bounds.ymax});
}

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
        stream.imbue(std::locale::classic());
        body.imbue(std::locale::classic());
        body << std::setprecision(std::numeric_limits<Gfloat>::max_digits10);
        stream << "%!PS-Adobe-3.0\n%%LanguageLevel: 2\n%%Pages: (atend)\n"
            "%%EndComments\n%%BeginProlog\n%%EndProlog\n";
    }

    void polyline(const std::vector<Gpoint> &points, const Gtran &transform,
        [[maybe_unused]] Gint lineType, [[maybe_unused]] Gint colorIndex,
        [[maybe_unused]] Gfloat widthScale, const Glimit *clip) override
    {
        if (points.size() < 2)
        {
            return;
        }
        const Gfloat scale = gks::workstationScale(transform);
        std::vector<Gpoint> path;
        path.reserve(points.size());
        for (Gpoint point : points)
        {
            const Gpoint mapped = gks::mapWorkstationPoint(point, transform, scale);
            if (!finitePoint(mapped))
            {
                return;
            }
            path.push_back(mapped);
        }
        if (selectClip(transform, clip))
        {
            writePath(body, path);
            body << "stroke\n";
        }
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
    bool selectClip(const Gtran &transform, const Glimit *clip)
    {
        const Glimit window = clip ? intersect(*clip, transform.w) : transform.w;
        if (!nonempty(window))
        {
            return false;
        }
        const Gfloat scale = gks::workstationScale(transform);
        const Gpoint lower = gks::mapWorkstationPoint({window.xmin, window.ymin}, transform, scale);
        const Gpoint upper = gks::mapWorkstationPoint({window.xmax, window.ymax}, transform, scale);
        const Glimit bounds{lower.x, upper.x, lower.y, upper.y};
        if (!nonempty(bounds))
        {
            return false;
        }
        if (activeClip && equalLimits(*activeClip, bounds))
        {
            return true;
        }
        if (activeClip)
        {
            body << "grestore\n";
        }
        activeClip = bounds;
        body << "gsave\n" << bounds.xmin << ' ' << bounds.ymin << ' '
            << bounds.xmax - bounds.xmin << ' ' << bounds.ymax - bounds.ymin << " rectclip\n";
        return true;
    }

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
            << gks::postScriptMargin << " translate\n%%EndPageSetup\n" << commands;
        if (activeClip)
        {
            stream << "grestore\n";
        }
        stream << "grestore\nshowpage\n";
        body.str({});
        activeClip.reset();
        return static_cast<bool>(stream);
    }

    std::ofstream stream;
    std::ostringstream body;
    std::optional<Glimit> activeClip;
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
