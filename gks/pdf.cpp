#include <gks/pdf.h>
#include <gks/pdf_writer.h>
#include <gks/polyline.h>
#include <gks/postscript.h>
#include <gks/postscript_bounds.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <iterator>
#include <ostream>
#include <sstream>
#include <string>
#include <utility>

namespace
{
void writeNumber(std::ostream &out, double value)
{
    char decimal[384];
    const std::to_chars_result result = std::to_chars(std::begin(decimal), std::end(decimal),
        value == 0 ? 0 : value, std::chars_format::fixed, 7);
    if (result.ec == std::errc{} && std::isfinite(value))
    {
        const char *end = result.ptr;
        while (end > decimal && end[-1] == '0')
        {
            --end;
        }
        if (end > decimal && end[-1] == '.')
        {
            --end;
        }
        out.write(decimal, end - decimal);
    }
    else
    {
        out.setstate(std::ios::failbit);
    }
}

bool finitePoint(Gpoint point)
{
    return std::isfinite(point.x) && std::isfinite(point.y);
}

bool usable(const Glimit &limits)
{
    return limits.xmin < limits.xmax && limits.ymin < limits.ymax
        && finitePoint({limits.xmin, limits.ymin}) && finitePoint({limits.xmax, limits.ymax});
}

Glimit intersect(const Glimit &left, const Glimit &right)
{
    return {std::max(left.xmin, right.xmin), std::min(left.xmax, right.xmax),
        std::max(left.ymin, right.ymin), std::min(left.ymax, right.ymax)};
}

bool sameLimits(const Glimit &left, const Glimit &right)
{
    return left.xmin == right.xmin && left.xmax == right.xmax
        && left.ymin == right.ymin && left.ymax == right.ymax;
}

std::vector<Gpoint> mapPath(const std::vector<Gpoint> &points, const Gtran &transform)
{
    const Gfloat scale = gks::workstationScale(transform);
    std::vector<Gpoint> path;
    path.reserve(points.size());
    for (Gpoint point : points)
    {
        const Gpoint mapped = gks::mapWorkstationPoint(point, transform, scale);
        if (!finitePoint(mapped))
        {
            return {};
        }
        path.push_back(mapped);
    }
    return path;
}

void writePoint(std::ostream &out, Gpoint point)
{
    writeNumber(out, static_cast<double>(point.x));
    out << ' ';
    writeNumber(out, static_cast<double>(point.y));
}

void writePath(std::ostream &out, const std::vector<Gpoint> &path)
{
    writePoint(out, path.front());
    out << " m\n";
    for (std::size_t index = 1; index < path.size(); ++index)
    {
        writePoint(out, path[index]);
        out << " l\n";
    }
}

void writeRectangle(std::ostream &out, const Glimit &bounds)
{
    writePoint(out, {bounds.xmin, bounds.ymin});
    out << ' ';
    writePoint(out, {bounds.xmax - bounds.xmin, bounds.ymax - bounds.ymin});
    out << " re";
}

void writeMatrix(std::ostream &out, const std::array<double, 6> &matrix, std::string_view operation)
{
    for (double value : matrix)
    {
        writeNumber(out, value);
        out << ' ';
    }
    out << operation << '\n';
}

void writeCircle(std::ostream &out, Gfloat radius)
{
    constexpr Gfloat kappa = 0.5522847498f;
    const Gfloat tangent = radius * kappa;
    const std::array<std::array<Gpoint, 3>, 4> quarters{{
        {{{radius, tangent}, {tangent, radius}, {0, radius}}},
        {{{-tangent, radius}, {-radius, tangent}, {-radius, 0}}},
        {{{-radius, -tangent}, {-tangent, -radius}, {0, -radius}}},
        {{{tangent, -radius}, {radius, -tangent}, {radius, 0}}}
    }};
    writePoint(out, {radius, 0});
    out << " m\n";
    for (const std::array<Gpoint, 3> &quarter : quarters)
    {
        for (Gpoint point : quarter)
        {
            writePoint(out, point);
            out << ' ';
        }
        out << "c\n";
    }
    out << "h\n";
}

void writeMarkerStrokes(std::ostream &out, Gint type, Gfloat radius)
{
    const auto axis = [&](Gpoint direction)
    {
        const Gpoint end{radius * direction.x, radius * direction.y};
        writePath(out, {{-end.x, -end.y}, end});
    };
    if (type == GMK_PLUS || type == GMK_STAR)
    {
        axis({1, 0});
        axis({0, 1});
    }
    if (type == GMK_DIAGONAL_CROSS || type == GMK_STAR)
    {
        axis({1, 1});
        axis({1, -1});
    }
}

class PdfWorkstation : public gks::Workstation
{
public:
    PdfWorkstation(std::unique_ptr<gks::FileOutput> output, bool landscape, bool grayscale)
        : output(std::move(output)), writer(this->output->stream()),
          palette(gks::makeWorkstationColorTable(gks::postScriptColorCount,
              gks::postScriptColors.data(), static_cast<Gint>(gks::postScriptColors.size()))),
          landscape(landscape), grayscale(grayscale) {}

    bool ready() const { return writer.good(); }

    std::optional<Gipoint> rasterSize() const override { return gks::postScriptRaster(landscape); }

    void polyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint colorIndex, Gfloat widthScale, const Glimit *clip) override
    {
        const std::optional<Glimit> bounds = clipBounds(transform, clip);
        const std::vector<Gpoint> path = mapPath(points, transform);
        const Gfloat width = std::isfinite(widthScale) ? std::clamp(widthScale, 1.0f, 64.0f) : 1.0f;
        if (bounds && path.size() > 1 && gks::epsStrokeBounds(path, lineType, width, *bounds))
        {
            selectClip(*bounds);
            selectColor(colorIndex, true);
            selectStroke(lineType, width);
            writePath(content, path);
            content << "S\n";
        }
    }

    bool drawOrientedMarker(const Gpoint &center, const Gtran &transform, const Glimit *clip,
        Gint type, [[maybe_unused]] Gfloat size, Gint colorIndex, Gfloat deviceRadius,
        const Gpoint &markerUp) override
    {
        const Gfloat scale = gks::workstationScale(transform);
        const Gpoint position = gks::mapWorkstationPoint(center, transform, scale);
        const Gfloat factor = std::hypot(markerUp.x, markerUp.y);
        if (!finitePoint(position) || !(factor > 0) || !std::isfinite(factor)
            || type < GMK_DOT || type > GMK_DIAGONAL_CROSS)
        {
            return false;
        }
        const std::optional<Glimit> bounds = clipBounds(transform, clip);
        const Gfloat radius = type == GMK_DOT ? 0.5f : std::min(64.0f, deviceRadius * factor);
        const double angle = std::atan2(-static_cast<double>(markerUp.x), markerUp.y);
        if (!bounds || !gks::epsMarkerBounds(position, type, radius, angle, *bounds))
        {
            return true;
        }
        selectClip(*bounds);
        const bool dot = type == GMK_DOT;
        selectColor(colorIndex, !dot);
        content << "q\n";
        const double cosine = std::cos(angle);
        const double sine = std::sin(angle);
        writeMatrix(content, {cosine, sine, -sine, cosine, position.x, position.y}, "cm");
        if (!dot)
        {
            if (activeWidth != 1)
            {
                content << "1 w\n";
            }
            if (activeLine && *activeLine != GLN_SOLID)
            {
                content << "[] 0 d\n";
            }
        }
        if (dot || type == GMK_CIRCLE)
        {
            writeCircle(content, radius);
        }
        else
        {
            writeMarkerStrokes(content, type, radius);
        }
        content << (dot ? "f\n" : "S\n") << "Q\n";
        return true;
    }

    void setColor(Gint index, const Gcobundl &color) override { palette[index] = color; }

    gks::ColorRead readColors(Gint first, std::size_t count, Gcobundl *colors) const override
    {
        for (std::size_t index = 0; index < count; ++index)
        {
            colors[index] = realizedColor(first + static_cast<Gint>(index));
        }
        return gks::ColorRead::Complete;
    }

    bool clear([[maybe_unused]] Gclrflag flag) override { return commitPage(false); }
    bool update() override { return writer.flush(); }

    bool close() override
    {
        const bool complete = commitPage(pages.empty()) && finishDocument();
        const bool closed = output->close();
        return complete && closed;
    }

private:
    static std::string reference(gks::PdfObject object)
    {
        return std::to_string(object) + " 0 R";
    }

    Glimit canvasBounds() const
    {
        const Gipoint canvas = gks::postScriptRaster(landscape);
        return {0, static_cast<Gfloat>(canvas.x - 1), 0, static_cast<Gfloat>(canvas.y - 1)};
    }

    std::optional<Glimit> clipBounds(const Gtran &transform, const Glimit *clip) const
    {
        if (!writer.good())
        {
            return std::nullopt;
        }
        const Glimit window = clip ? intersect(*clip, transform.w) : transform.w;
        if (!usable(window))
        {
            return std::nullopt;
        }
        const Gfloat scale = gks::workstationScale(transform);
        const Gpoint first = gks::mapWorkstationPoint({window.xmin, window.ymin}, transform, scale);
        const Gpoint last = gks::mapWorkstationPoint({window.xmax, window.ymax}, transform, scale);
        const Glimit area = intersect({first.x, last.x, first.y, last.y}, canvasBounds());
        return usable(area) ? std::optional<Glimit>{area} : std::nullopt;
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

    void selectColor(Gint index, bool stroke)
    {
        std::optional<Gcobundl> &active = stroke ? strokeColor : fillColor;
        const Gcobundl desired = realizedColor(index);
        if (active && active->red == desired.red && active->green == desired.green
            && active->blue == desired.blue)
        {
            return;
        }
        active = desired;
        emitColor(content, desired, stroke);
    }

    void emitColor(std::ostream &out, const Gcobundl &color, bool stroke) const
    {
        writeNumber(out, color.red);
        if (grayscale)
        {
            out << (stroke ? " G\n" : " g\n");
        }
        else
        {
            out << ' ';
            writeNumber(out, color.green);
            out << ' ';
            writeNumber(out, color.blue);
            out << (stroke ? " RG\n" : " rg\n");
        }
    }

    void selectStroke(Gint lineType, Gfloat width)
    {
        if (activeWidth != width)
        {
            writeNumber(content, width);
            content << " w\n";
        }
        if (activeLine != lineType || (lineType != GLN_SOLID && activeWidth != width))
        {
            content << '[';
            const char *space = "";
            for (Gint segment : gks::lineDashPattern(lineType))
            {
                content << space;
                writeNumber(content, segment * width);
                space = " ";
            }
            content << "] 0 d\n";
        }
        activeWidth = width;
        activeLine = lineType;
    }

    void resetAttributes()
    {
        strokeColor.reset();
        fillColor.reset();
        activeWidth.reset();
        activeLine.reset();
    }

    void selectClip(const Glimit &bounds)
    {
        if (activeClip && sameLimits(*activeClip, bounds))
        {
            return;
        }
        if (activeClip)
        {
            content << "Q\n";
        }
        else
        {
            const Gcobundl background = realizedColor(0);
            if (background.red != 1 || background.green != 1 || background.blue != 1)
            {
                emitColor(content, background, false);
                writeRectangle(content, canvasBounds());
                content << " f\n";
            }
        }
        resetAttributes();
        activeClip = bounds;
        content << "q\n";
        writeRectangle(content, bounds);
        content << " W n\n";
    }

    bool commitPage(bool allowBlank)
    {
        if (!writer.good())
        {
            return false;
        }
        std::string commands = content.str();
        if (commands.empty() && !allowBlank)
        {
            return true;
        }
        const Gint width = landscape ? gks::letterHeight : gks::letterWidth;
        const Gint height = landscape ? gks::letterWidth : gks::letterHeight;
        if (!commands.empty())
        {
            const std::string margin = std::to_string(gks::postScriptMargin);
            commands = "q\n1 0 0 1 " + margin + ' ' + margin + " cm\n0 J\n1 j\n" + commands
                + (activeClip ? "Q\nQ\n" : "Q\n");
        }
        const gks::PdfObject page = writer.reserveObject();
        const gks::PdfObject stream = writer.reserveObject();
        if (!writer.streamObject(stream, {}, commands)
            || !writer.object(page, "<< /Type /Page /Parent " + reference(pagesObject)
                + " /MediaBox [0 0 " + std::to_string(width) + ' ' + std::to_string(height)
                + "] /Resources << >> /Contents " + reference(stream) + " >>"))
        {
            return false;
        }
        pages.push_back(page);
        content.str({});
        activeClip.reset();
        resetAttributes();
        return writer.flush();
    }

    bool finishDocument()
    {
        std::string kids;
        for (gks::PdfObject page : pages)
        {
            kids += reference(page) + ' ';
        }
        return writer.object(pagesObject, "<< /Type /Pages /Count " + std::to_string(pages.size())
                + " /Kids [" + kids + "] >>")
            && writer.object(rootObject, "<< /Type /Catalog /Pages " + reference(pagesObject) + " >>")
            && writer.finish(rootObject) && writer.flush();
    }

    std::unique_ptr<gks::FileOutput> output;
    gks::PdfWriter writer;
    const gks::PdfObject rootObject = writer.reserveObject();
    const gks::PdfObject pagesObject = writer.reserveObject();
    std::vector<gks::PdfObject> pages;
    std::ostringstream content;
    std::optional<Glimit> activeClip;
    std::optional<Gfloat> activeWidth;
    std::optional<Gint> activeLine;
    std::optional<Gcobundl> strokeColor;
    std::optional<Gcobundl> fillColor;
    std::vector<Gcobundl> palette;
    bool landscape;
    bool grayscale;
};
} // namespace

std::unique_ptr<gks::Workstation> gks::openPdf(const Gconn *connection)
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
    std::unique_ptr<PdfWorkstation> workstation = std::make_unique<PdfWorkstation>(std::move(output), file->landscape, file->grayscale);
    if (!workstation->ready())
    {
        return {};
    }
    return workstation;
}
