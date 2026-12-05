#include <gks/cgm.h>
#include <gks/courier_layout.h>
#include <gks/file_samples.h>
#include <gks/polyline.h>
#include <gks/postscript.h>
#include <gks/stroke_text.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <ostream>
#include <sstream>
#include <unordered_map>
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
        : output(std::move(output)), encoding(encoding), palette(initialPalette())
    {
        startMetafile();
        if (writePending())
        {
            update();
        }
    }

    bool ready() const { return !failed; }

    bool nameNextPicture(const Gchar *name)
    {
        if (!ready())
        {
            return false;
        }
        nextPictureName = name;
        return true;
    }

private:
    void startMetafile()
    {
        writer = cgm::create(pending, encoding);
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

public:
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


    void fillArea(const gks::FillArea &area, const Gtran &transform) override
    {
        const Glimit *clip = area.clip ? &*area.clip : nullptr;
        const std::optional<Glimit> bounds = drawingBounds(transform, clip);
        if (!bounds || area.points.size() < 3
            || !std::all_of(area.points.begin(), area.points.end(), finite))
        {
            return;
        }

        const Gint hatch = hatchFor(area.styleIndex);
        if (area.interior == GHATCH && hatch == 0)
        {
            gks::forEachGliHatchSpan(area.points, transform.w, clip, area.styleIndex,
                [&](const std::vector<Gpoint> &span)
                {
                    polyline(span, transform, GLN_SOLID, area.colorIndex, 1, clip);
                });
            return;
        }

        const Gfloat scale = gks::workstationScale(transform);
        const std::vector<Gpoint> visible = gks::clipFillContour(area.points, *bounds);
        if (area.interior == GHOLLOW)
        {
            drawHollow(area, transform, *bounds, scale);
        }
        else if (visible.size() >= 3)
        {
            drawInterior(area, transform, *bounds, scale, visible, hatch);
        }
    }


    void cellArray(const gks::CellArray &array, const Gtran &transform) override
    {
        const Glimit *clip = array.clip ? &*array.clip : nullptr;
        const std::optional<Glimit> bounds = drawingBounds(transform, clip);
        const Gpoint first = array.rectangle.ul;
        const Gpoint last = array.rectangle.lr;
        if (!bounds || !finite(first) || !finite(last)
            || first.x == last.x || first.y == last.y
            || !array.dimensions.x_dim || !array.dimensions.y_dim)
        {
            return;
        }

        const Gfloat scale = gks::workstationScale(transform);
        const bool uncut = contains(*bounds, first) && contains(*bounds, last);
        if (uncut && array.dimensions.x_dim <= gks::cgmExtent && array.dimensions.y_dim <= gks::cgmExtent)
        {
            const cgm::Point<int> p = devicePoint(first, transform, scale);
            const cgm::Point<int> q = devicePoint(last, transform, scale);
            if (p.x != q.x && p.y != q.y)
            {
                writeCellArray(array, *bounds, transform, scale, p, q);
                return;
            }
        }
        writeCellRuns(array, *bounds, transform, scale);
    }

    void setColor(Gint index, const Gcobundl &color) override
    {
        if (index >= 0 && index < gks::cgmColorCount)
        {
            const cgm::DirectColor desired = directColor(color);
            if (!sameColor(palette[index], desired))
            {
                palette[index] = desired;
                dirtyColors[index] = pictureOpen && !sameColor(emittedPalette[index], desired);
            }
        }
    }

    bool clear([[maybe_unused]] Gclrflag flag) override
    {
        if (!ready())
        {
            return false;
        }
        if (pictureOpen)
        {
            writer->endPicture();
            ++pictureNumber;
            pictureName.reset();
            resetPictureState();
            return writePending() && update();
        }
        pictureName.reset();
        return update();
    }

    bool clearForRegeneration() override
    {
        if (!ready())
        {
            return false;
        }
        pending.str({});
        pending.clear();
        startMetafile();
        pending.str({});
        resetPictureState();
        return ready();
    }

    bool update() override
    {
        return writeToFile([](std::ostream &file) { file.flush(); });
    }

    bool close() override
    {
        bool finished = clear(GALWAYS);
        if (finished)
        {
            writer->endMetafile();
            finished = writePending() && update();
        }
        writer.reset();
        try
        {
            return output->close() && finished;
        }
        catch (const std::ios_base::failure &)
        {
            return false;
        }
    }

private:
    void resetPictureState()
    {
        pictureOpen = false;
        activeClip.reset();
        lineAttributes = {};
        markerAttributes = {};
        textAttributes = {};
        fillAttributes = {};
        activePatterns.clear();
    }

    template<typename Write>
    bool writeToFile(const Write &write)
    {
        if (!ready())
        {
            return false;
        }
        try
        {
            std::ostream &file = output->stream();
            write(file);
            failed = !file;
        }
        catch (const std::ios_base::failure &)
        {
            failed = true;
        }
        return ready();
    }

    bool writePending()
    {
        const std::string bytes = pending.str();
        pending.str({});
        return writeToFile([&](std::ostream &file)
        {
            file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        });
    }

    static bool finite(const Gpoint &point)
    {
        return std::isfinite(point.x) && std::isfinite(point.y);
    }

    std::optional<Glimit> drawingBounds(const Gtran &transform, const Glimit *clip) const
    {
        if (!ready())
        {
            return std::nullopt;
        }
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

    static bool contains(const Glimit &bounds, Gpoint point)
    {
        return point.x >= bounds.xmin && point.x <= bounds.xmax
            && point.y >= bounds.ymin && point.y <= bounds.ymax;
    }

    void writeCellArray(const gks::CellArray &array, const Glimit &bounds, const Gtran &transform,
        Gfloat scale, cgm::Point<int> p, cgm::Point<int> q)
    {
        const unsigned precision = encoding == cgm::Encoding::Binary ? 8 : 255;
        cgm::ColorGrid grid{static_cast<int>(array.dimensions.x_dim),
            static_cast<int>(array.dimensions.y_dim), precision, {}};
        grid.cells.reserve(static_cast<std::size_t>(grid.columns) * grid.rows);
        for (Guint row = 0; row < array.dimensions.y_dim; ++row)
        {
            gks::forEachCellColorInRow(array, row, colorIndexFor,
                [&]([[maybe_unused]] Guint column, Gint color)
                {
                    grid.cells.emplace_back(cgm::ColorIndex{static_cast<std::uint32_t>(color)});
                });
        }
        prepareDrawing(bounds, transform, scale);
        writer->cellArray(p, q, {q.x, p.y}, grid);
    }

    void writeCellRuns(const gks::CellArray &array, const Glimit &bounds,
        const Gtran &transform, Gfloat scale)
    {
        for (Guint row = 0; row < array.dimensions.y_dim; ++row)
        {
            Guint start = 0;
            int paint = -1;
            const auto drawRun = [&](Guint end)
            {
                const Gpoint first = array.cellRectangle(start, row).ul;
                const Gpoint last = array.cellRectangle(end - 1, row).lr;
                const Gpoint lo{std::max(bounds.xmin, std::min(first.x, last.x)),
                    std::max(bounds.ymin, std::min(first.y, last.y))};
                const Gpoint hi{std::min(bounds.xmax, std::max(first.x, last.x)),
                    std::min(bounds.ymax, std::max(first.y, last.y))};
                if (lo.x < hi.x && lo.y < hi.y)
                {
                    const cgm::Point<int> a = devicePoint(lo, transform, scale);
                    const cgm::Point<int> b = devicePoint(hi, transform, scale);
                    if (a.x != b.x && a.y != b.y)
                    {
                        prepareDrawing(bounds, transform, scale);
                        selectFill(cgm::InteriorStyle::Solid, paint);
                        writer->polygon({a, {b.x, a.y}, b, {a.x, b.y}});
                    }
                }
            };
            gks::forEachCellColorInRow(array, row, colorIndexFor, [&](Guint column, int color)
            {
                if (paint != color)
                {
                    if (column != 0)
                    {
                        drawRun(column);
                    }
                    start = column;
                    paint = color;
                }
            });
            drawRun(array.dimensions.x_dim);
        }
    }

    static int hatchFor(Gint style)
    {
        constexpr std::array<int, 6> indices{cgm::HT_VerticalLines, cgm::HT_HorizontalLines,
            cgm::HT_PositiveSlopeLines, cgm::HT_NegativeSlopeLines,
            cgm::HT_HorizontalVerticalCrossHatch, cgm::HT_PositiveNegativeSlopeCrossHatch};
        return style >= -6 && style < 0 ? indices[-style - 1] : 0;
    }

    static bool fitsSignedVdc(Gpoint point)
    {
        return std::abs(point.x) <= gks::cgmExtent && std::abs(point.y) <= gks::cgmExtent;
    }

    static cgm::Point<int> signedPoint(Gpoint point)
    {
        return {static_cast<int>(std::lround(point.x)), static_cast<int>(std::lround(point.y))};
    }

    void drawHollow(const gks::FillArea &area, const Gtran &transform,
        const Glimit &bounds, Gfloat scale)
    {
        const std::vector<Gpoint> mapped = mappedPath(area.points, transform, scale);
        if (!std::all_of(mapped.begin(), mapped.end(), fitsSignedVdc))
        {
            std::vector<Gpoint> contour = area.points;
            contour.push_back(contour.front());
            polyline(contour, transform, GLN_SOLID, area.colorIndex, 1, &bounds);
            return;
        }
        std::vector<cgm::Point<int>> points;
        points.reserve(mapped.size());
        std::transform(mapped.begin(), mapped.end(), std::back_inserter(points), signedPoint);
        prepareDrawing(bounds, transform, scale);
        selectFill(cgm::InteriorStyle::Hollow, area.colorIndex);
        writer->polygon(points);
    }

    void selectFill(cgm::InteriorStyle style, Gint index)
    {
        select(fillAttributes.style, style, &cgm::MetafileWriter::interiorStyle);
        select(fillAttributes.color, colorIndexFor(index), &cgm::MetafileWriter::fillColor);
    }

    void drawInterior(const gks::FillArea &area, const Gtran &transform, const Glimit &bounds,
        Gfloat scale, const std::vector<Gpoint> &visible, Gint hatch)
    {
        prepareDrawing(bounds, transform, scale);
        if (area.interior == GPATTERN)
        {
            const gks::IndexedPattern &pattern =
                area.indexedPattern ? *area.indexedPattern : gks::fileDefaultPattern();
            if (!selectPattern(area, pattern, transform, scale))
            {
                drawPatternSpans(area, pattern, transform, bounds, scale);
                return;
            }
        }
        else if (area.interior == GHATCH)
        {
            selectFill(cgm::InteriorStyle::Hatch, area.colorIndex);
            select(fillAttributes.hatch, hatch, &cgm::MetafileWriter::hatchIndex);
        }
        else
        {
            selectFill(cgm::InteriorStyle::Solid, area.colorIndex);
        }
        writer->polygon(devicePath(visible, transform, scale));
    }

    bool selectPattern(const gks::FillArea &area, const gks::IndexedPattern &pattern,
        const Gtran &transform, Gfloat scale)
    {
        const Gpoint width{area.patternWidth.x * scale, area.patternWidth.y * scale};
        const Gpoint height{area.patternHeight.x * scale, area.patternHeight.y * scale};
        const Gpoint origin = gks::mapWorkstationPoint(area.patternReference, transform, scale);
        const Gidim dimensions = pattern.dimensions;
        if (!fitsSignedVdc(width) || !fitsSignedVdc(height) || !fitsSignedVdc(origin)
            || !dimensions.x_dim || !dimensions.y_dim
            || dimensions.x_dim > gks::cgmExtent || dimensions.y_dim > gks::cgmExtent)
        {
            return false;
        }
        const cgm::Point<int> u = signedPoint(width);
        const cgm::Point<int> v = signedPoint(height);
        if (u.x * v.y == u.y * v.x)
        {
            return false;
        }

        const Gint id = std::clamp(area.styleIndex, 1, gks::cgmExtent);
        const auto existing = activePatterns.find(id);
        if (existing == activePatterns.end() || existing->second.dimensions.x_dim != dimensions.x_dim
            || existing->second.dimensions.y_dim != dimensions.y_dim
            || existing->second.colors != pattern.colors)
        {
            cgm::ColorGrid grid{static_cast<int>(dimensions.x_dim), static_cast<int>(dimensions.y_dim), 0, {}};
            grid.cells.reserve(pattern.colors.size());
            for (Gint index : pattern.colors)
            {
                grid.cells.emplace_back(cgm::ColorIndex{static_cast<std::uint32_t>(colorIndexFor(index))});
            }
            writer->patternTable(id, grid);
            activePatterns.insert_or_assign(id, pattern);
        }
        selectFill(cgm::InteriorStyle::Pattern, area.colorIndex);
        select(fillAttributes.pattern, id, &cgm::MetafileWriter::patternIndex);
        const cgm::Point<int> at = signedPoint(origin);
        const std::array<int, 2> reference{at.x, at.y};
        const std::array<int, 4> size{v.x, v.y, u.x, u.y};
        if (fillAttributes.reference != reference)
        {
            writer->fillReferencePoint(at);
            fillAttributes.reference = reference;
        }
        if (fillAttributes.size != size)
        {
            writer->patternSize(v, u);
            fillAttributes.size = size;
        }
        return true;
    }

    void drawPatternSpans(const gks::FillArea &area, const gks::IndexedPattern &pattern,
        const Gtran &transform, const Glimit &bounds, Gfloat scale)
    {
        const Gpoint u = area.patternWidth;
        const Gpoint v = area.patternHeight;
        const double areaScale = static_cast<double>(u.x) * v.y - static_cast<double>(u.y) * v.x;
        if (!finite(area.patternReference) || !std::isfinite(areaScale) || areaScale == 0
            || !pattern.dimensions.x_dim || !pattern.dimensions.y_dim || pattern.colors.empty())
        {
            return;
        }
        const auto sample = [&](double x, double y)
        {
            const double dx = x - area.patternReference.x;
            const double dy = y - area.patternReference.y;
            const double col = (dx * v.y - dy * v.x) / areaScale;
            const double row = (dy * u.x - dx * u.y) / areaScale;
            const auto tileIndex = [](double value, Guint count)
            {
                return std::min(static_cast<std::size_t>((value - std::floor(value)) * count),
                    static_cast<std::size_t>(count - 1));
            };
            const std::size_t ix = tileIndex(col, pattern.dimensions.x_dim);
            const std::size_t iy = pattern.dimensions.y_dim - 1 - tileIndex(row, pattern.dimensions.y_dim);
            return pattern.colors[iy * pattern.dimensions.x_dim + ix];
        };
        gks::forEachFillSpan(area.points, transform, &bounds, [&](const std::vector<Gpoint> &span)
        {
            const Gpoint first = gks::mapWorkstationPoint(span.front(), transform, scale);
            const Gpoint last = gks::mapWorkstationPoint(span.back(), transform, scale);
            const auto ndc = [&](int x)
            {
                return transform.w.xmin + (static_cast<double>(x) - transform.v.xmin) / scale;
            };
            const int end = quantize(last.x);
            for (int x = quantize(first.x); x <= end;)
            {
                const Gint color = sample(ndc(x), span.front().y);
                int next = x + 1;
                while (next <= end && sample(ndc(next), span.front().y) == color)
                {
                    ++next;
                }
                selectLine(GLN_SOLID, color, 1);
                writer->polyline({{x, quantize(first.y)}, {next - 1, quantize(first.y)}});
                x = next;
            }
        });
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
                emittedPalette[index] = palette[index];
                dirtyColors[index] = false;
            }
        }
        selectClip(bounds, transform, scale);
    }

    void beginPicture()
    {
        if (!pictureOpen)
        {
            if (!pictureName)
            {
                pictureName = std::exchange(nextPictureName, std::nullopt);
                if (!pictureName)
                {
                    pictureName = "Picture " + std::to_string(pictureNumber + 1);
                }
            }
            writer->beginPicture(*pictureName);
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
            emittedPalette = palette;
            dirtyColors.fill(false);
            pictureOpen = true;
        }
    }

    std::unique_ptr<gks::FileOutput> output;
    std::ostringstream pending;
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
    struct FillAttributes
    {
        std::optional<cgm::InteriorStyle> style;
        std::optional<int> color;
        std::optional<int> hatch;
        std::optional<int> pattern;
        std::optional<std::array<int, 2>> reference;
        std::optional<std::array<int, 4>> size;
    } fillAttributes;
    std::unordered_map<Gint, gks::IndexedPattern> activePatterns;
    std::vector<cgm::DirectColor> palette;
    std::vector<cgm::DirectColor> emittedPalette;
    std::array<bool, gks::cgmColorCount> dirtyColors{};
    std::optional<std::string> pictureName;
    std::optional<std::string> nextPictureName;
    unsigned pictureNumber = 0;
    bool pictureOpen = false;
    bool failed = false;
};

std::unique_ptr<gks::Workstation> openCgm(const Gconn *connection, cgm::Encoding encoding)
{
    return connection && *connection
        ? gks::openCgmOutput(gks::openBinaryFile(connection), encoding) : nullptr;
}
} // namespace


bool gks::nameNextCgmPicture(Workstation &workstation, const Gchar *name)
{
    CgmWorkstation *target = dynamic_cast<CgmWorkstation *>(&workstation);
    return target && target->nameNextPicture(name);
}

Gcobundl gks::realizeCgmColor(const Gcobundl &color)
{
    const cgm::DirectColor realized = directColor(color);
    return {realized.red / 255.0f, realized.green / 255.0f, realized.blue / 255.0f};
}

std::unique_ptr<gks::Workstation> gks::openCgmOutput(std::unique_ptr<FileOutput> output,
    cgm::Encoding encoding)
{
    if (!output || !output->stream())
    {
        return nullptr;
    }
    std::unique_ptr<CgmWorkstation> display = std::make_unique<CgmWorkstation>(
        std::move(output), encoding);
    return display->ready() ? std::move(display) : nullptr;
}

std::unique_ptr<gks::Workstation> gks::openCgmBinary(const Gconn *connection)
{
    return openCgm(connection, cgm::Encoding::Binary);
}

std::unique_ptr<gks::Workstation> gks::openCgmClearText(const Gconn *connection)
{
    return openCgm(connection, cgm::Encoding::ClearText);
}
