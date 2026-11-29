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
constexpr const char *markerProcedures = R"PS(
/gksDot { newpath 0 0 3 -1 roll 0 360 arc fill } bind def
/gksCircle { newpath 0 0 3 -1 roll 0 360 arc stroke } bind def
/gksPlusPath {
    dup neg 0 moveto dup 0 lineto
    0 1 index neg moveto 0 exch lineto
} bind def
/gksCrossPath {
    dup neg dup moveto dup dup lineto
    dup neg 1 index moveto dup neg lineto
} bind def
/gksPlus { newpath gksPlusPath stroke } bind def
/gksCross { newpath gksCrossPath stroke } bind def
/gksStar { newpath dup gksPlusPath gksCrossPath stroke } bind def
)PS";

const char *markerProcedure(Gint type)
{
    switch (type)
    {
    case GMK_DOT: return "gksDot";
    case GMK_PLUS: return "gksPlus";
    case GMK_DIAGONAL_CROSS: return "gksCross";
    case GMK_STAR: return "gksStar";
    case GMK_CIRCLE: return "gksCircle";
    default: return nullptr;
    }
}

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
    PostScriptWorkstation(std::ofstream output, bool landscape, bool grayscale)
        : stream(std::move(output)),
          palette(gks::makeWorkstationColorTable(gks::postScriptColorCount,
              gks::postScriptColors.data(), static_cast<Gint>(gks::postScriptColors.size()))),
          landscape(landscape), grayscale(grayscale)
    {
        stream.imbue(std::locale::classic());
        body.imbue(std::locale::classic());
        body << std::setprecision(std::numeric_limits<Gfloat>::max_digits10);
        stream << "%!PS-Adobe-3.0\n%%LanguageLevel: 2\n%%Pages: (atend)\n"
            "%%EndComments\n%%BeginProlog\n" << markerProcedures << "%%EndProlog\n";
    }

    void polyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint colorIndex, Gfloat widthScale, const Glimit *clip) override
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
            selectColor(colorIndex);
            selectStroke(lineType, widthScale);
            writePath(body, path);
            body << "stroke\n";
        }
    }

    bool drawOrientedMarker(const Gpoint &center, const Gtran &transform,
        const Glimit *clip, Gint type, [[maybe_unused]] Gfloat size, Gint colorIndex,
        Gfloat deviceRadius, const Gpoint &markerUp) override
    {
        const char *procedure = markerProcedure(type);
        const Gfloat scale = gks::workstationScale(transform);
        const Gpoint position = gks::mapWorkstationPoint(center, transform, scale);
        const Gfloat factor = std::hypot(markerUp.x, markerUp.y);
        if (!procedure || !finitePoint(position) || !(factor > 0) || !std::isfinite(factor))
        {
            return false;
        }
        if (!selectClip(transform, clip))
        {
            return true;
        }

        selectColor(colorIndex);
        body << "gsave\n";
        writePoint(body, position);
        body << " translate\n";
        if (markerUp.x != 0 || markerUp.y < 0)
        {
            constexpr double degreesPerRadian = 57.29577951308232;
            const double radians = std::atan2(-static_cast<double>(markerUp.x),
                static_cast<double>(markerUp.y));
            body << radians * degreesPerRadian << " rotate\n";
        }
        const Gfloat radius = type == GMK_DOT ? 0.5f : std::min(64.0f, deviceRadius * factor);
        body << "1 setlinewidth\n[] 0 setdash\n" << radius << ' ' << procedure << "\ngrestore\n";
        return true;
    }

    void setColor(Gint index, const Gcobundl &color) override
    {
        palette[index] = color;
    }

    gks::ColorRead readColors(Gint first, std::size_t count, Gcobundl *colors) const override
    {
        for (std::size_t index = 0; index < count; ++index)
        {
            colors[index] = realizedColor(first + static_cast<Gint>(index));
        }
        return gks::ColorRead::Complete;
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
    void selectStroke(Gint lineType, Gfloat width)
    {
        width = std::isfinite(width) ? std::clamp(width, 1.0f, 64.0f) : 1.0f;
        if (activeWidth != width)
        {
            body << width << " setlinewidth\n";
        }
        if (activeLine != lineType || (lineType != GLN_SOLID && activeWidth != width))
        {
            body << '[';
            const char *spacing = "";
            for (Gint segment : gks::lineDashPattern(lineType))
            {
                body << spacing << segment * width;
                spacing = " ";
            }
            body << "] 0 setdash\n";
        }
        activeWidth = width;
        activeLine = lineType;
    }

    Gcobundl realizedColor(Gint index) const
    {
        const Gcobundl color = palette[index];
        if (grayscale)
        {
            const Gfloat gray = 0.30f * color.red + 0.59f * color.green + 0.11f * color.blue;
            return {gray, gray, gray};
        }
        return color;
    }

    void selectColor(Gint index)
    {
        const Gcobundl color = realizedColor(index);
        if (activeColor && activeColor->red == color.red && activeColor->green == color.green
            && activeColor->blue == color.blue)
        {
            return;
        }
        activeColor = color;
        body << color.red;
        if (grayscale)
        {
            body << " setgray\n";
        }
        else
        {
            body << ' ' << color.green << ' ' << color.blue << " setrgbcolor\n";
        }
    }

    void paintBackground()
    {
        const Gcobundl color = realizedColor(0);
        if (color.red != 1 || color.green != 1 || color.blue != 1)
        {
            const Gipoint canvas = gks::postScriptRaster(landscape);
            selectColor(0);
            body << "0 0 " << canvas.x - 1 << ' ' << canvas.y - 1 << " rectfill\n";
        }
    }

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
        else
        {
            paintBackground();
        }
        activeColor.reset();
        activeWidth.reset();
        activeLine.reset();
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
            << gks::postScriptMargin << " translate\n0 setlinecap\n1 setlinejoin\n%%EndPageSetup\n" << commands;
        if (activeClip)
        {
            stream << "grestore\n";
        }
        stream << "grestore\nshowpage\n";
        body.str({});
        activeClip.reset();
        activeColor.reset();
        activeWidth.reset();
        activeLine.reset();
        return static_cast<bool>(stream);
    }

    std::ofstream stream;
    std::ostringstream body;
    std::optional<Glimit> activeClip;
    std::optional<Gcobundl> activeColor;
    std::optional<Gfloat> activeWidth;
    std::optional<Gint> activeLine;
    std::vector<Gcobundl> palette;
    unsigned pages = 0;
    bool landscape;
    bool grayscale;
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
    constexpr std::string_view grayscaleOption = "gray:";
    const bool grayscale = path.substr(0, grayscaleOption.size()) == grayscaleOption;
    if (grayscale)
    {
        path.remove_prefix(grayscaleOption.size());
    }
    std::ofstream stream(std::string(path), std::ios::binary);
    if (!stream)
    {
        return {};
    }
    return std::make_unique<PostScriptWorkstation>(std::move(stream), landscape, grayscale);
}
