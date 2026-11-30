#include <gks/cgm.h>
#include <gks/courier_layout.h>
#include <gks/polyline.h>
#include <gks/postscript.h>
#include <gks/stroke_text.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <ostream>
#include <utility>

namespace
{
cgm::DirectColor directColor(const Gcobundl &value)
{
    const auto component = [](Gfloat value)
    {
        return static_cast<std::uint32_t>(std::lround(value * 255.0f));
    };
    return {component(value.red), component(value.green), component(value.blue)};
}

bool sameColor(const cgm::DirectColor &first, const cgm::DirectColor &second)
{
    return first.red == second.red && first.green == second.green && first.blue == second.blue;
}

std::vector<cgm::DirectColor> initialPalette()
{
    const std::vector<Gcobundl> colors = gks::makeWorkstationColorTable(gks::cgmColorCount,
        gks::postScriptColors.data(), static_cast<Gint>(gks::postScriptColors.size()));
    std::vector<cgm::DirectColor> palette;
    palette.reserve(colors.size());
    std::transform(colors.begin(), colors.end(), std::back_inserter(palette), directColor);
    return palette;
}

class CgmWorkstation : public gks::Workstation
{
public:
    CgmWorkstation(std::unique_ptr<gks::FileOutput> output, cgm::Encoding encoding)
        : output(std::move(output)), writer(cgm::create(this->output->stream(), encoding)),
          encoding(encoding), palette(initialPalette())
    {
        writer->beginMetafile("GKS");
        writer->metafileVersion(1);
        writer->metafileDescription("GKS workstation output");
        writer->vdcType(cgm::VdcType::Integer);
        if (encoding == cgm::Encoding::Binary)
        {
            writer->colorPrecisionBinary(8);
            writer->colorIndexPrecisionBinary(8);
        }
        else
        {
            writer->colorPrecisionClearText(255);
            writer->colorIndexPrecisionClearText(255);
        }
        writer->maximumColorIndex(gks::cgmColorCount - 1);
        writer->metafileElementListEntries({cgm::MetafileElementSet::DrawingPlusControl});
        writer->fontList({"Courier"});
        writer->characterCodingAnnouncer(cgm::CharCodeAnnouncer::Basic7Bit);
    }

    void polyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint lineType, Gint colorIndex, Gfloat widthScale, const Glimit *clip) override
    {
        const std::optional<Glimit> bounds = drawingBounds(transform, clip);
        if (!bounds || points.size() < 2 || !std::all_of(points.begin(), points.end(), finite))
        {
            return;
        }
        const Gfloat scale = gks::workstationScale(transform);
        gks::forEachClippedPolyline(points, *bounds, [&](const std::vector<Gpoint> &path)
        {
            prepareDrawing(*bounds, transform, scale);
            const Gfloat width = std::isfinite(widthScale)
                ? std::clamp(std::round(widthScale), 1.0f, 64.0f) : 1.0f;
            if (lineType == GLN_LONG_DASHED)
            {
                selectLine(GLN_SOLID, colorIndex, width);
                const std::vector<Gpoint> mapped = mappedPath(path, transform, scale);
                gks::forEachDashedPolyline(mapped, lineType,
                    [&](const std::vector<Gpoint> &run) { writer->polyline(integerPath(run)); }, width);
            }
            else
            {
                selectLine(lineType, colorIndex, width);
                writer->polyline(devicePath(path, transform, scale));
            }
        });
    }


    bool drawOrientedMarker(const Gpoint &center, const Gtran &transform,
        const Glimit *clip, Gint type, [[maybe_unused]] Gfloat size, Gint colorIndex,
        Gfloat deviceRadius, const Gpoint &markerUp) override
    {
        const std::optional<Glimit> bounds = drawingBounds(transform, clip);
        if (!bounds)
        {
            return true;
        }
        const bool symmetric = type == GMK_DOT || type == GMK_CIRCLE;
        const Gfloat scale = gks::workstationScale(transform);
        if (type < GMK_DOT || type > GMK_DIAGONAL_CROSS
            || (!symmetric && (markerUp.x != 0 || markerUp.y <= 0))
            || !fitsMarker(center, *bounds, deviceRadius / scale))
        {
            return false;
        }
        writeMarkers({devicePoint(center, transform, scale)}, *bounds, transform, scale,
            type, colorIndex, static_cast<float>(quantize(deviceRadius * 2)));
        return true;
    }

    std::size_t drawDotBatch(const Gpoint *centers, std::size_t count,
        const Gtran &transform, const Glimit *clip, Gint colorIndex) override
    {
        const std::optional<Glimit> bounds = drawingBounds(transform, clip);
        if (!bounds)
        {
            return count;
        }
        const Gfloat scale = gks::workstationScale(transform);
        std::vector<cgm::Point<int>> positions;
        while (positions.size() < count && fitsMarker(centers[positions.size()], *bounds, 1 / scale))
        {
            positions.push_back(devicePoint(centers[positions.size()], transform, scale));
        }
        if (!positions.empty())
        {
            writeMarkers(positions, *bounds, transform, scale, GMK_DOT, colorIndex, 1);
        }
        return positions.size();
    }


    void drawText(const gks::Text &text, const Gtran &transform) override
    {
        const Glimit *clip = text.clip ? &*text.clip : nullptr;
        const std::optional<Glimit> bounds = drawingBounds(transform, clip);
        if (!bounds)
        {
            return;
        }

        const Gfloat scale = gks::workstationScale(transform);
        const std::optional<gks::NativeText> layout = nativeText(text, transform, scale);
        if (!layout)
        {
            gks::forEachTextStroke(text, [&](const std::vector<Gpoint> &path)
            {
                polyline(path, transform, GLN_SOLID, text.colorIndex, 1, clip);
            });
            return;
        }

        prepareDrawing(*bounds, transform, scale);
        if (!textAttributes.initialized)
        {
            writer->textFontIndex(1);
            writer->textPrecision(cgm::TextPrecision::String);
            writer->charSpacing(0.0f);
            writer->textPath(cgm::TextPath::Right);
            writer->textAlignment(cgm::HorizAlign::Left, cgm::VertAlign::Base, 0.0f, 0.0f);
            textAttributes.initialized = true;
        }
        select(textAttributes.height, quantize(length(text.up) * scale), &cgm::MetafileWriter::charHeight);
        select(textAttributes.color, colorIndexFor(text.colorIndex), &cgm::MetafileWriter::textColor);
        select(textAttributes.expansion, expansion(text), &cgm::MetafileWriter::charExpansion);
        const std::array<int, 4> directions = orientation(text);
        if (textAttributes.orientation != directions)
        {
            writer->charOrientation(directions[0], directions[1], directions[2], directions[3]);
            textAttributes.orientation = directions;
        }
        writer->text(devicePoint(layout->origin, transform, scale), cgm::TextFlag::Final, text.string);
    }

    bool textExtent(const gks::Text &text, const Gtran &transform, Gextent &extent) const override
    {
        const std::optional<gks::NativeText> layout =
            nativeText(text, transform, gks::workstationScale(transform));
        extent = layout ? layout->extent() : gks::strokeTextExtent(text);
        return true;
    }

    void setColor(Gint index, const Gcobundl &color) override
    {
        if (index >= 0 && index < gks::cgmColorCount)
        {
            const cgm::DirectColor desired = directColor(color);
            if (!sameColor(palette[index], desired))
            {
                palette[index] = desired;
                dirtyColors[index] = true;
            }
        }
    }

    bool clear([[maybe_unused]] Gclrflag flag) override
    {
        if (pictureOpen)
        {
            writer->endPicture();
            pictureOpen = false;
            activeClip.reset();
            lineAttributes = {};
            markerAttributes = {};
            textAttributes = {};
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

    static std::vector<Gpoint> mappedPath(const std::vector<Gpoint> &path,
        const Gtran &transform, Gfloat scale)
    {
        std::vector<Gpoint> mapped;
        mapped.reserve(path.size());
        for (const Gpoint &point : path)
        {
            mapped.push_back(gks::mapWorkstationPoint(point, transform, scale));
        }
        return mapped;
    }

    static std::vector<cgm::Point<int>> integerPath(const std::vector<Gpoint> &mapped)
    {
        std::vector<cgm::Point<int>> converted;
        converted.reserve(mapped.size());
        for (const Gpoint &point : mapped)
        {
            converted.push_back({quantize(point.x), quantize(point.y)});
        }
        return converted;
    }

    static std::vector<cgm::Point<int>> devicePath(const std::vector<Gpoint> &path,
        const Gtran &transform, Gfloat scale)
    {
        return integerPath(mappedPath(path, transform, scale));
    }

    template<typename T>
    void select(std::optional<T> &current, T value, void (cgm::MetafileWriter::*emit)(T))
    {
        if (current != value)
        {
            (writer.get()->*emit)(value);
            current = value;
        }
    }

    static int colorIndexFor(int index)
    {
        return index >= 0 && index < gks::cgmColorCount ? index : 1;
    }

    void selectLine(int type, int index, float width)
    {
        select(lineAttributes.type, type, &cgm::MetafileWriter::lineType);
        select(lineAttributes.width, width, &cgm::MetafileWriter::lineWidth);
        select(lineAttributes.color, colorIndexFor(index), &cgm::MetafileWriter::lineColor);
    }

    static Gfloat length(Gpoint point)
    {
        return std::hypot(point.x, point.y);
    }

    static Gfloat expansion(const gks::Text &text)
    {
        return text.expansion * length(text.base) / length(text.up);
    }

    static std::array<int, 4> orientation(const gks::Text &text)
    {
        const auto direction = [](Gfloat component, Gfloat magnitude)
        {
            return static_cast<int>(std::lround(component / magnitude * gks::cgmExtent));
        };
        const Gfloat up = length(text.up);
        const Gfloat base = length(text.base);
        return {direction(text.up.x, up), direction(text.up.y, up),
            direction(text.base.x, base), direction(text.base.y, base)};
    }

    static std::optional<gks::NativeText> nativeText(const gks::Text &text,
        const Gtran &transform, Gfloat scale)
    {
        const std::optional<gks::NativeText> layout = gks::courierLayout(text);
        if (!layout || !std::isfinite(scale) || scale <= 0
            || std::any_of(text.string.begin(), text.string.end(),
                [](unsigned char value) { return value > 126; }))
        {
            return std::nullopt;
        }
        const Gpoint origin = gks::mapWorkstationPoint(layout->origin, transform, scale);
        const Gfloat height = length(text.up) * scale;
        const Gfloat widen = expansion(text);
        const Gfloat dot = text.up.x * text.base.x + text.up.y * text.base.y;
        if (!(origin.x >= 0 && origin.x <= gks::cgmExtent && origin.y >= 0 && origin.y <= gks::cgmExtent
            && height >= 0.5f && height <= gks::cgmExtent && widen >= 1.0f / 65536 && widen <= 32767
            && std::abs(dot) <= 0.0001f * length(text.up) * length(text.base)))
        {
            return std::nullopt;
        }
        return layout;
    }

    static bool fitsMarker(const Gpoint &center, const Glimit &bounds, Gfloat radius)
    {
        return center.x - radius >= bounds.xmin && center.x + radius <= bounds.xmax
            && center.y - radius >= bounds.ymin && center.y + radius <= bounds.ymax;
    }

    void writeMarkers(const std::vector<cgm::Point<int>> &positions, const Glimit &bounds,
        const Gtran &transform, Gfloat scale, Gint type, Gint index, Gfloat size)
    {
        prepareDrawing(bounds, transform, scale);
        select(markerAttributes.type, type, &cgm::MetafileWriter::markerType);
        select(markerAttributes.width, size, &cgm::MetafileWriter::markerSize);
        select(markerAttributes.color, colorIndexFor(index), &cgm::MetafileWriter::markerColor);
        writer->polymarker(positions);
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

    void prepareDrawing(const Glimit &bounds, const Gtran &transform, Gfloat scale)
    {
        beginPicture();
        for (std::size_t index = 0; index < dirtyColors.size(); ++index)
        {
            if (dirtyColors[index])
            {
                writer->colorTable(cgm::ColorIndex{static_cast<std::uint32_t>(index)}, {palette[index]});
                dirtyColors[index] = false;
            }
        }
        selectClip(bounds, transform, scale);
    }

    void beginPicture()
    {
        if (!pictureOpen)
        {
            writer->beginPicture("Picture " + std::to_string(++pictureNumber));
            writer->colorSelectionMode(cgm::ColorMode::Indexed);
            writer->lineWidthSpecificationMode(cgm::SpecificationMode::Absolute);
            writer->markerSizeSpecificationMode(cgm::SpecificationMode::Absolute);
            writer->vdcExtent(0, 0, gks::cgmExtent, gks::cgmExtent);
            writer->backgroundColor(palette.front());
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
            writer->colorTable(cgm::ColorIndex{0}, palette);
            dirtyColors.fill(false);
            pictureOpen = true;
        }
    }

    std::unique_ptr<gks::FileOutput> output;
    std::unique_ptr<cgm::MetafileWriter> writer;
    const cgm::Encoding encoding;
    std::optional<std::array<int, 4>> activeClip;
    struct StrokeAttributes
    {
        std::optional<int> type;
        std::optional<float> width;
        std::optional<int> color;
    } lineAttributes, markerAttributes;
    struct TextAttributes
    {
        bool initialized = false;
        std::optional<int> height;
        std::optional<int> color;
        std::optional<float> expansion;
        std::optional<std::array<int, 4>> orientation;
    } textAttributes;
    std::vector<cgm::DirectColor> palette;
    std::array<bool, gks::cgmColorCount> dirtyColors{};
    unsigned pictureNumber = 0;
    bool pictureOpen = false;
};

std::unique_ptr<gks::Workstation> openCgm(const Gconn *connection, cgm::Encoding encoding)
{
    return connection && *connection
        ? gks::openCgmOutput(gks::openBinaryFile(connection), encoding) : nullptr;
}
} // namespace


Gcobundl gks::realizeCgmColor(const Gcobundl &color)
{
    const cgm::DirectColor realized = directColor(color);
    return {realized.red / 255.0f, realized.green / 255.0f, realized.blue / 255.0f};
}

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
