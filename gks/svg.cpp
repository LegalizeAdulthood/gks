#include <gks/courier_layout.h>
#include <gks/file_output.h>
#include <gks/file_samples.h>
#include <gks/polyline.h>
#include <gks/postscript.h>
#include <gks/postscript_bounds.h>
#include <gks/stroke_text.h>
#include <gks/outline_path.h>
#include <gks/svg.h>

#include <algorithm>
#include <array>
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

Glimit intersect(const Glimit &left, const Glimit &right)
{
    return {std::max(left.xmin, right.xmin), std::min(left.xmax, right.xmax),
        std::max(left.ymin, right.ymin), std::min(left.ymax, right.ymax)};
}

Glimit boundsOf(Gpoint first, Gpoint last)
{
    return {std::min(first.x, last.x), std::max(first.x, last.x),
        std::min(first.y, last.y), std::max(first.y, last.y)};
}

bool usable(const Glimit &bounds)
{
    return bounds.xmin < bounds.xmax && bounds.ymin < bounds.ymax
        && finite({bounds.xmin, bounds.ymin}) && finite({bounds.xmax, bounds.ymax});
}

bool equalBounds(const Glimit &left, const Glimit &right)
{
    return left.xmin == right.xmin && left.xmax == right.xmax
        && left.ymin == right.ymin && left.ymax == right.ymax;
}

constexpr Glimit canvas{0, gks::svgCanvasSize, 0, gks::svgCanvasSize};

void writeRect(std::ostream &out, const Glimit &bounds, std::string_view attributes = {})
{
    out << "<rect x=\"" << bounds.xmin << "\" y=\"" << bounds.ymin
        << "\" width=\"" << bounds.xmax - bounds.xmin << "\" height=\""
        << bounds.ymax - bounds.ymin << '"' << attributes << "/>\n";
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

std::string colorHex(const Gcobundl &color)
{
    constexpr std::string_view digits = "0123456789abcdef";
    std::string hex = "#";
    for (Gfloat component : {color.red, color.green, color.blue})
    {
        const unsigned sample = static_cast<unsigned>(std::lround(std::clamp(component, 0.0f, 1.0f) * 255));
        hex += digits[sample >> 4];
        hex += digits[sample & 15];
    }
    return hex;
}

void writeMarkerAxes(std::ostream &out, Gint type, Gfloat radius)
{
    if (type == GMK_PLUS || type == GMK_STAR)
    {
        out << 'M' << -radius << " 0 L" << radius << " 0 M0 " << -radius << " L0 " << radius;
    }
    if (type == GMK_DIAGONAL_CROSS || type == GMK_STAR)
    {
        out << 'M' << -radius << ' ' << -radius << " L" << radius << ' ' << radius
            << " M" << -radius << ' ' << radius << " L" << radius << ' ' << -radius;
    }
}

void writeXmlText(std::ostream &out, std::string_view text)
{
    for (unsigned char byte : text)
    {
        switch (byte)
        {
        case '&': out << "&amp;"; break;
        case '<': out << "&lt;"; break;
        case '>': out << "&gt;"; break;
        case '"': out << "&quot;"; break;
        case '\'': out << "&apos;"; break;
        default:
            if (byte >= 160)
            {
                out << static_cast<char>(0xc0 | (byte >> 6))
                    << static_cast<char>(0x80 | (byte & 0x3f));
            }
            else
            {
                out << static_cast<char>(byte);
            }
            break;
        }
    }
}

bool visibleText(const gks::NativeText &layout, std::string_view text,
    const Gtran &transform, const Glimit &clip)
{
    bool visible = false;
    gks::visitCourierInk(layout, text, [&](const std::array<Gpoint, 4> &glyph)
    {
        const std::vector<Gpoint> ink = mapPath(std::vector<Gpoint>(glyph.begin(), glyph.end()), transform);
        visible = gks::epsPolygonBounds(ink, clip).has_value();
        return !visible;
    });
    return visible;
}

void writeBase64(std::ostream &out, std::string_view bytes)
{
    constexpr std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (std::size_t index = 0; index < bytes.size();)
    {
        const unsigned first = static_cast<unsigned char>(bytes[index++]);
        const bool secondPresent = index < bytes.size();
        const unsigned second = secondPresent ? static_cast<unsigned char>(bytes[index++]) : 0;
        const bool thirdPresent = index < bytes.size();
        const unsigned third = thirdPresent ? static_cast<unsigned char>(bytes[index++]) : 0;

        out << alphabet[first >> 2] << alphabet[((first & 3) << 4) | (second >> 4)]
            << (secondPresent ? alphabet[((second & 15) << 2) | (third >> 6)] : '=')
            << (thirdPresent ? alphabet[third & 63] : '=');
    }
}

void svgNumbers(std::ostream &out)
{
    out.imbue(std::locale::classic());
    out << std::setprecision(std::numeric_limits<Gfloat>::max_digits10);
}

struct LineStyle
{
    std::string color;
    Gfloat width;
    Gint type;
};

class SvgWorkstation : public gks::Workstation, public gks::OutlineOutput
{
public:
    SvgWorkstation(std::unique_ptr<gks::FileOutput> output, gks::FileFrameFactory nextFrame,
        bool grayscale, gks::PngEncoder encoder)
        : output(std::move(output)), nextFrame(std::move(nextFrame)), grayscale(grayscale), encoder(encoder)
    {
        svgNumbers(body);
        svgNumbers(defs);
    }

    std::optional<Gipoint> rasterSize() const override { return gks::svgRaster; }

    void polyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint colorIndex,
        Gfloat widthScale, const Glimit *clip) override
    {
        const std::vector<Gpoint> path = mapPath(points, transform);
        const std::optional<Glimit> bounds = clipBounds(transform, clip);
        const Gfloat width = std::isfinite(widthScale) ? std::clamp(widthScale, 1.0f, 64.0f) : 1.0f;
        if (!bounds || path.size() < 2 || !gks::epsStrokeBounds(path, lineType, width, *bounds))
        {
            return;
        }
        selectClip(*bounds);
        const std::string color = colorHex(realizedColor(colorIndex));
        selectLineStyle({color, width, lineType});
        body << "<path d=\"";
        writePath(body, path);
        body << "\"/>\n";
    }

    bool drawOrientedMarker(const Gpoint &center, const Gtran &transform, const Glimit *clip,
        Gint type, [[maybe_unused]] Gfloat size, Gint colorIndex, Gfloat deviceRadius,
        const Gpoint &markerUp) override
    {
        const Gpoint point = svgPoint(center, transform, gks::workstationScale(transform));
        const Gfloat stretch = std::hypot(markerUp.x, markerUp.y);
        if (!finite(point) || !(stretch > 0) || !std::isfinite(stretch)
            || type < GMK_DOT || type > GMK_DIAGONAL_CROSS)
        {
            return false;
        }
        const std::optional<Glimit> bounds = clipBounds(transform, clip);
        const Gfloat radius = type == GMK_DOT ? 0.5f : std::min(64.0f, deviceRadius * stretch);
        const double radians = std::atan2(static_cast<double>(markerUp.x), markerUp.y);
        if (!bounds || !gks::epsMarkerBounds(point, type, radius, radians, *bounds))
        {
            return true;
        }

        selectClip(*bounds);
        endLineStyle();
        const std::string color = colorHex(realizedColor(colorIndex));
        if (type == GMK_DOT || type == GMK_CIRCLE)
        {
            body << "<circle cx=\"" << point.x << "\" cy=\"" << point.y << "\" r=\"" << radius;
            if (type == GMK_DOT)
            {
                body << "\" fill=\"" << color << '"';
            }
            else
            {
                body << "\" fill=\"none\" stroke=\"" << color << '"';
            }
            body << "/>\n";
            return true;
        }

        constexpr double degreesPerRadian = 57.29577951308232;
        body << "<path transform=\"translate(" << point.x << ' ' << point.y << ") rotate("
            << radians * degreesPerRadian << ")\" fill=\"none\" stroke=\"" << color << "\" d=\"";
        writeMarkerAxes(body, type, radius);
        body << "\"/>\n";
        return true;
    }

    void drawText(const gks::Text &text, const Gtran &transform) override
    {
        const Glimit *clip = text.clip ? &*text.clip : nullptr;
        const std::optional<gks::NativeText> layout = gks::courierLayout(text);
        if (!layout)
        {
            gks::forEachTextStroke(text, [&](const std::vector<Gpoint> &path)
            {
                polyline(path, transform, GLN_SOLID, text.colorIndex, 1, clip);
            });
            return;
        }
        const std::optional<Glimit> bounds = clipBounds(transform, clip);
        if (!bounds || !visibleText(*layout, text.string, transform, *bounds))
        {
            return;
        }
        const Gfloat scale = gks::workstationScale(transform);
        const Gpoint origin = svgPoint(layout->origin, transform, scale);
        const Gpoint x{layout->x.x * scale, -layout->x.y * scale};
        const Gpoint y{-layout->y.x * scale, layout->y.y * scale};
        if (!finite(origin) || !finite(x) || !finite(y))
        {
            return;
        }
        selectClip(*bounds);
        endLineStyle();
        body << "<text xml:space=\"preserve\" transform=\"matrix(" << x.x << ' ' << x.y
            << ' ' << y.x << ' ' << y.y << ' ' << origin.x << ' ' << origin.y
            << ")\" font-family=\"'Courier New', Courier, monospace\" font-size=\"1\" textLength=\""
            << layout->advance << "\" lengthAdjust=\"spacingAndGlyphs\" fill=\""
            << colorHex(realizedColor(text.colorIndex)) << "\">";
        writeXmlText(body, text.string);
        body << "</text>\n";
    }

    bool textExtent(const gks::Text &text, [[maybe_unused]] const Gtran &transform,
        Gextent &extent) const override
    {
        const std::optional<gks::NativeText> layout = gks::courierLayout(text);
        extent = layout ? layout->extent() : gks::strokeTextExtent(text);
        return true;
    }

    bool fillOutline(const gks::OutlineShape &shape, const Gtran &transform,
        Gint colorIndex, const Glimit *clip) override
    {
        const std::optional<Glimit> clipArea = clipBounds(transform, clip);
        if (!clipArea)
        {
            return true;
        }
        gks::OutlineShape device = shape;
        const Gfloat scale = gks::workstationScale(transform);
        gks::mapOutline(device, [&](Gpoint point) { return svgPoint(point, transform, scale); });
        const std::optional<Glimit> bounds = gks::outlineControlBounds(device);
        if (!bounds || !usable(intersect(*bounds, *clipArea)))
        {
            return true;
        }
        selectClip(*clipArea);
        endLineStyle();
        body << "<path d=\"";
        gks::writeOutline(body, device, {"M", "L", "C", "Z", true});
        body << "\" fill-rule=\"" << (shape.evenOdd ? "evenodd" : "nonzero")
            << "\" fill=\"" << colorHex(realizedColor(colorIndex)) << "\"/>\n";
        return true;
    }

    void fillArea(const gks::FillArea &area, const Gtran &transform) override
    {
        const Glimit *clip = area.clip ? &*area.clip : nullptr;
        if (area.interior == GHATCH)
        {
            gks::forEachGliHatchSpan(area.points, transform.w, clip, area.styleIndex,
                [&](const std::vector<Gpoint> &span)
                {
                    polyline(span, transform, GLN_SOLID, area.colorIndex, 1, clip);
                });
            return;
        }

        const bool hollow = area.interior == GHOLLOW;
        const std::optional<Glimit> bounds = clipBounds(transform, clip);
        std::vector<Gpoint> path = mapPath(area.points, transform);
        if (!bounds || path.size() < 3)
        {
            return;
        }
        if (hollow)
        {
            path.push_back(path.front());
            if (!gks::epsStrokeBounds(path, GLN_SOLID, 1, *bounds))
            {
                return;
            }
            path.pop_back();
        }
        else if (!gks::epsPolygonBounds(path, *bounds))
        {
            return;
        }

        selectClip(*bounds);
        endLineStyle();
        body << "<path d=\"";
        writePath(body, path);
        body << " Z\"";
        const std::size_t pattern = area.interior == GPATTERN ? selectPattern(area, transform) : 0;
        const std::string color = pattern ? "url(#pattern" + std::to_string(pattern) + ')'
            : colorHex(realizedColor(area.colorIndex));
        if (hollow)
        {
            body << " fill=\"none\" stroke=\"" << color << "\" stroke-linejoin=\"round\"";
        }
        else
        {
            body << " fill-rule=\"evenodd\" fill=\"" << color << '"';
        }
        body << "/>\n";
    }

    void cellArray(const gks::CellArray &array, const Gtran &transform) override
    {
        const Glimit *clip = array.clip ? &*array.clip : nullptr;
        const std::optional<Glimit> bounds = clipBounds(transform, clip);
        const Gfloat scale = gks::workstationScale(transform);
        const Gpoint first = svgPoint(array.rectangle.ul, transform, scale);
        const Gpoint last = svgPoint(array.rectangle.lr, transform, scale);
        if (!bounds || !finite(first) || !finite(last) || !usable(intersect(boundsOf(first, last), *bounds))
            || array.dimensions.x_dim == 0 || array.dimensions.y_dim == 0)
        {
            return;
        }

        selectClip(*bounds);
        endLineStyle();
        if (!writeCellImage(array, first, last))
        {
            body << "<g shape-rendering=\"crispEdges\">\n";
            writeCellRuns(array, transform, scale);
            body << "</g>\n";
        }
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

    bool clear([[maybe_unused]] Gclrflag flag) override
    {
        return !failed && (body.tellp() == 0 || commit());
    }

    bool clearForRegeneration() override
    {
        if (failed)
        {
            return false;
        }
        resetPendingFrame();
        return true;
    }

    bool update() override
    {
        if (!failed && output)
        {
            failed = !output->stream().flush();
        }
        return !failed;
    }

    bool close() override
    {
        if (failed)
        {
            if (output)
            {
                output->close();
                output.reset();
            }
            return false;
        }
        return (frame > 1 && body.tellp() == 0) || commit();
    }

private:
    Gcobundl realizedColor(Gint index) const
    {
        return gks::fileColor(palette[index], grayscale);
    }

    static std::optional<Glimit> clipBounds(const Gtran &transform, const Glimit *clip)
    {
        const Glimit window = clip ? intersect(transform.w, *clip) : transform.w;
        if (!usable(window))
        {
            return std::nullopt;
        }
        const Gfloat scale = gks::workstationScale(transform);
        const Gpoint first = svgPoint({window.xmin, window.ymax}, transform, scale);
        const Gpoint last = svgPoint({window.xmax, window.ymin}, transform, scale);
        const Glimit bounds = intersect({first.x, last.x, first.y, last.y}, canvas);
        return usable(bounds) ? std::optional<Glimit>{bounds} : std::nullopt;
    }

    void endLineStyle()
    {
        if (activeLine)
        {
            body << "</g>\n";
            activeLine.reset();
        }
    }

    void selectLineStyle(const LineStyle &style)
    {
        if (activeLine && activeLine->color == style.color && activeLine->width == style.width
            && activeLine->type == style.type)
        {
            return;
        }
        endLineStyle();
        body << "<g fill=\"none\" stroke=\"" << style.color << "\" stroke-width=\""
            << style.width << "\" stroke-linecap=\"butt\" stroke-linejoin=\"round\"";
        const std::initializer_list<Gint> dash = gks::lineDashPattern(style.type);
        if (dash.size() > 0)
        {
            body << " stroke-dasharray=\"";
            const char *separator = "";
            for (Gint length : dash)
            {
                body << separator << length * style.width;
                separator = " ";
            }
            body << '"';
        }
        body << ">\n";
        activeLine = style;
    }

    void endClip()
    {
        endLineStyle();
        if (activeClip)
        {
            body << "</g>\n";
            activeClip = 0;
        }
    }

    void selectClip(const Glimit &bounds)
    {
        const auto existing = std::find_if(clips.begin(), clips.end(), [&](const Glimit &item)
        {
            return equalBounds(item, bounds);
        });
        const std::size_t id = static_cast<std::size_t>(existing - clips.begin()) + 1;
        if (existing == clips.end())
        {
            clips.push_back(bounds);
            defs << "<clipPath id=\"clip" << id << "\" clipPathUnits=\"userSpaceOnUse\">\n";
            writeRect(defs, bounds);
            defs << "</clipPath>\n";
        }
        if (!background)
        {
            background = colorHex(realizedColor(0));
        }
        if (activeClip != id)
        {
            endClip();
            body << "<g clip-path=\"url(#clip" << id << ")\">\n";
            activeClip = id;
        }
    }

    std::size_t selectPattern(const gks::FillArea &area, const Gtran &transform)
    {
        const Gfloat scale = gks::workstationScale(transform);
        const Gpoint origin = svgPoint(area.patternReference, transform, scale);
        const Gpoint x{area.patternWidth.x * scale, -area.patternWidth.y * scale};
        const Gpoint y{area.patternHeight.x * scale, -area.patternHeight.y * scale};
        if (!finite(origin) || !finite(x) || !finite(y) || x.x * y.y == x.y * y.x)
        {
            return 0;
        }
        const gks::IndexedPattern &tile = area.indexedPattern ? *area.indexedPattern : gks::fileDefaultPattern();
        std::ostringstream markup;
        svgNumbers(markup);
        const auto axis = [](Gfloat value) { return value == 0 ? 0 : value; };
        markup << " patternUnits=\"userSpaceOnUse\" width=\"1\" height=\"1\" patternTransform=\"matrix("
            << axis(x.x) << ' ' << axis(x.y) << ' ' << axis(y.x) << ' ' << axis(y.y)
            << ' ' << origin.x << ' ' << origin.y << ")\">\n";
        const Gfloat width = 1.0f / tile.dimensions.x_dim;
        const Gfloat height = 1.0f / tile.dimensions.y_dim;
        for (Guint row = 0; row < tile.dimensions.y_dim; ++row)
        {
            const Gfloat low = 1 - (row + 1) * height;
            for (Guint column = 0; column < tile.dimensions.x_dim; ++column)
            {
                const std::size_t index = static_cast<std::size_t>(row) * tile.dimensions.x_dim + column;
                const Glimit rect{column * width, (column + 1) * width, low, low + height};
                writeRect(markup, rect, " fill=\"" + colorHex(realizedColor(tile.colors[index])) + '"');
            }
        }
        markup << "</pattern>\n";
        std::string definition = markup.str();
        const auto found = std::find(patterns.begin(), patterns.end(), definition);
        const std::size_t id = static_cast<std::size_t>(found - patterns.begin()) + 1;
        if (found == patterns.end())
        {
            defs << "<pattern id=\"pattern" << id << '"' << definition;
            patterns.push_back(std::move(definition));
        }
        return id;
    }

    bool writeCellImage(const gks::CellArray &array, Gpoint first, Gpoint last)
    {
        if (!encoder)
        {
            return false;
        }
        std::string samples;
        gks::forEachCellSample(array, grayscale, [&](Gint index) { return realizedColor(index); },
            [&](unsigned char byte) { samples += static_cast<char>(byte); });
        const Guint width = array.dimensions.x_dim;
        const Guint height = array.dimensions.y_dim;
        const std::optional<std::string> png = encoder(width, height, grayscale, samples);
        if (!png)
        {
            return false;
        }
        body << "<image width=\"" << width << "\" height=\"" << height
            << "\" preserveAspectRatio=\"none\" image-rendering=\"pixelated\" transform=\"matrix("
            << (last.x - first.x) / width << " 0 0 " << (last.y - first.y) / height
            << ' ' << first.x << ' ' << first.y << ")\" href=\"data:image/png;base64,";
        writeBase64(body, *png);
        body << "\"/>\n";
        return true;
    }

    void writeCellRuns(const gks::CellArray &array, const Gtran &transform, Gfloat scale)
    {
        for (Guint row = 0; row < array.dimensions.y_dim; ++row)
        {
            Guint start = 0;
            std::string paint;
            const auto drawRun = [&](Guint end)
            {
                const Gpoint first = svgPoint(array.cellRectangle(start, row).ul, transform, scale);
                const Gpoint last = svgPoint(array.cellRectangle(end - 1, row).lr, transform, scale);
                writeRect(body, boundsOf(first, last), " fill=\"" + paint + '"');
            };
            gks::forEachCellColorInRow(array, row, [&](Gint index) { return realizedColor(index); },
                [&](Guint column, const Gcobundl &color)
                {
                    std::string desired = colorHex(color);
                    if (desired != paint)
                    {
                        if (column != 0)
                        {
                            drawRun(column);
                        }
                        start = column;
                        paint = std::move(desired);
                    }
                });
            drawRun(array.dimensions.x_dim);
        }
    }

    bool commit()
    {
        if (!output && nextFrame)
        {
            output = nextFrame(frame);
        }
        if (!output)
        {
            failed = true;
            return false;
        }
        std::ostream &file = output->stream();
        endClip();
        file << documentStart;
        if (!clips.empty())
        {
            file << "<defs>\n" << defs.str() << "</defs>\n";
        }
        const std::string color = background.value_or(colorHex(realizedColor(0)));
        if (background || color != "#ffffff")
        {
            writeRect(file, canvas, " fill=\"" + color + '"');
        }
        file << body.str() << "</svg>\n";
        const bool written = body.good() && defs.good() && static_cast<bool>(file.flush());
        const bool closed = output->close();
        output.reset();
        failed = !written || !closed;
        if (failed)
        {
            return false;
        }
        ++frame;
        resetPendingFrame();
        return true;
    }

    void resetPendingFrame()
    {
        body.str({});
        body.clear();
        defs.str({});
        defs.clear();
        clips.clear();
        patterns.clear();
        background.reset();
        activeClip = 0;
        activeLine.reset();
    }

    std::unique_ptr<gks::FileOutput> output;
    gks::FileFrameFactory nextFrame;
    std::ostringstream body;
    std::ostringstream defs;
    std::vector<Glimit> clips;
    std::vector<std::string> patterns;
    std::size_t activeClip = 0;
    std::optional<LineStyle> activeLine;
    std::optional<std::string> background;
    std::vector<Gcobundl> palette = gks::makeWorkstationColorTable(gks::postScriptColorCount,
        gks::postScriptColors.data(), static_cast<Gint>(gks::postScriptColors.size()));
    bool grayscale;
    gks::PngEncoder encoder;
    unsigned frame = 1;
    bool failed = false;
};
} // namespace

std::unique_ptr<gks::Workstation> gks::openSvg(const Gconn *connection)
{
    std::optional<FileConnection> file = fileConnection(connection);
    if (!file)
    {
        return {};
    }
    PngEncoder encoder = nullptr;
    constexpr std::string_view pngPrefix = "png:";
    if (file->path.compare(0, pngPrefix.size(), pngPrefix) == 0)
    {
        file->path.erase(0, pngPrefix.size());
        if (file->path.empty() || !supportsPng())
        {
            return {};
        }
        encoder = encodePng;
    }
    return openSvgOutput(openBinaryFile(file->path), numberedFileFrames(file->path), file->grayscale, encoder);
}

std::unique_ptr<gks::Workstation> gks::openSvgOutput(std::unique_ptr<FileOutput> output,
    FileFrameFactory nextFrame, bool grayscale, PngEncoder encoder)
{
    if (!output || !output->stream())
    {
        return {};
    }
    return std::make_unique<SvgWorkstation>(std::move(output), std::move(nextFrame), grayscale, encoder);
}
