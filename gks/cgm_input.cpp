#include <gks/cgm_coordinates.h>
#include <gks/cgm_input.h>
#include <gks/metafile.h>

#include <cgm/reader.h>

#include <algorithm>
#include <deque>
#include <fstream>
#include <limits>
#include <map>
#include <string>
#include <utility>

namespace
{
constexpr std::size_t maxItemBytes = 16 * 1024 * 1024;
constexpr std::size_t maxPoints = 262144;
constexpr std::size_t maxCells = 1048576;
constexpr std::size_t maxReplayColors = 65536;

struct ItemColors
{
    std::map<std::array<Gfloat, 3>, Gint> indices;
    std::vector<Gcobundl> values;

    Gint index(Gcobundl color)
    {
        const std::array<Gfloat, 3> rgb{color.red, color.green, color.blue};
        const auto [found, inserted] = indices.try_emplace(rgb, static_cast<Gint>(values.size()));
        if (inserted)
        {
            values.push_back(color);
        }
        return found->second;
    }
};

struct FillStyle
{
    cgm::InteriorStyle interior = cgm::InteriorStyle::Hollow;
    cgm::ColorValue color = cgm::ColorIndex{1};
    std::int64_t hatch = 1;
    std::int64_t pattern = 1;
};

struct FillState
{
    FillStyle individual;
    std::int64_t index = 1;
    std::map<std::int64_t, FillStyle> bundles;
    std::array<bool, 4> bundled{};
    std::map<int, cgm::ColorGrid> patterns;
    cgm::VdcPoint reference = cgm::Point<std::int64_t>{0, 0};
    std::optional<cgm::PatternSize> size;
    bool edges = false;

    FillStyle realized() const
    {
        const auto found = bundles.find(index);
        const FillStyle fallback{};
        const FillStyle &bundle = found == bundles.end() ? fallback : found->second;
        return {bundled[0] ? bundle.interior : individual.interior,
            bundled[1] ? bundle.color : individual.color,
            bundled[2] ? bundle.hatch : individual.hatch,
            bundled[3] ? bundle.pattern : individual.pattern};
    }
};

struct Stroke
{
    std::int64_t type = 1;
    cgm::AttributeSize size{cgm::SizeAttribute::LineWidth, cgm::SpecificationMode::Scaled, 1.0};
    cgm::ColorValue color = cgm::ColorIndex{1};
};

struct TextStyle
{
    std::int64_t font = 1;
    cgm::TextPrecision precision = cgm::TextPrecision::String;
    double expansion = 1;
    double spacing = 0;
    cgm::ColorValue color = cgm::ColorIndex{1};
};

struct TextState
{
    TextStyle individual;
    std::int64_t index = 1;
    std::map<std::int64_t, TextStyle> bundles;
    std::array<bool, 5> bundled{};
    cgm::TextPath path = cgm::TextPath::Right;
    cgm::HorizAlign horizontal = cgm::HorizAlign::Normal;
    cgm::VertAlign vertical = cgm::VertAlign::Normal;
    cgm::VdcPoint up = cgm::Point<std::int64_t>{0, 1};
    cgm::VdcPoint base = cgm::Point<std::int64_t>{1, 0};
    std::optional<double> height;

    TextStyle realized() const
    {
        const auto found = bundles.find(index);
        const TextStyle defaults{};
        const TextStyle &bundle = found == bundles.end() ? defaults : found->second;
        return {bundled[0] ? bundle.font : individual.font,
            bundled[1] ? bundle.precision : individual.precision,
            bundled[2] ? bundle.expansion : individual.expansion,
            bundled[3] ? bundle.spacing : individual.spacing,
            bundled[4] ? bundle.color : individual.color};
    }
};

struct StrokeState
{
    Stroke individual;
    std::int64_t index = 1;
    std::map<std::int64_t, Stroke> bundles;
    std::array<bool, 3> bundled{};

    Stroke realized() const
    {
        const auto found = bundles.find(index);
        const Stroke fallback{};
        const Stroke &bundle = found == bundles.end() ? fallback : found->second;
        return {bundled[0] ? bundle.type : individual.type,
            bundled[1] ? bundle.size : individual.size,
            bundled[2] ? bundle.color : individual.color};
    }
};

GError classify(cgm::ReadErrorKind kind)
{
    switch (kind)
    {
    case cgm::ReadErrorKind::Unsupported: return GERROR_CANT_INTERPRET_ITEM;
    case cgm::ReadErrorKind::IoFailure: return GERROR_IO_ERROR_WHILE_READING_WS;
    case cgm::ReadErrorKind::LimitExceeded: return GERROR_GKS_STORAGE_OVERFLOW;
    default: return GERROR_INVALID_ITEM;
    }
}

template<typename... Types>
bool isElement(const cgm::Element &element)
{
    return (std::holds_alternative<Types>(element) || ...);
}

bool supportedElement(const cgm::Element &element)
{
    if (const cgm::TypeAttribute *type = std::get_if<cgm::TypeAttribute>(&element))
    {
        return type->kind != cgm::TypeAttributeKind::Edge;
    }
    if (const cgm::AttributeSize *size = std::get_if<cgm::AttributeSize>(&element))
    {
        return size->attribute != cgm::SizeAttribute::EdgeWidth;
    }
    if (const cgm::ColorAttribute *color = std::get_if<cgm::ColorAttribute>(&element))
    {
        return color->kind != cgm::ColorAttributeKind::Edge;
    }
    if (const cgm::BundleIndex *bundle = std::get_if<cgm::BundleIndex>(&element))
    {
        return bundle->kind != cgm::BundleKind::Edge;
    }
    return isElement<cgm::NoOp, cgm::MetafileVersion, cgm::MetafileDescription,
        cgm::MetafileElementList, cgm::BeginPicture, cgm::BeginPictureBody, cgm::EndPicture,
        cgm::IntegerPrecision, cgm::IndexPrecision, cgm::GeneralRealPrecision, cgm::VdcType,
        cgm::VdcIntegerPrecision, cgm::VdcRealPrecision, cgm::VdcExtent, cgm::MaximumVdcExtent,
        cgm::PictureDirectory, cgm::ClipRectangle, cgm::ClipIndicator, cgm::PictureScaling,
        cgm::SizeSpecification, cgm::IntegerPolyline, cgm::RealPolyline, cgm::DisjointPolyline,
        cgm::Polymarker, cgm::TextElement, cgm::AppendText, cgm::Polygon, cgm::CellArray,
        cgm::CharacterHeight, cgm::CharacterOrientation, cgm::ColorPrecision, cgm::ColorIndexPrecision,
        cgm::MaximumColorIndex, cgm::ColorValueExtent, cgm::ColorModel, cgm::ColorMode,
        cgm::BackgroundColor, cgm::ColorTable, cgm::PatternTable, cgm::FillReferencePoint,
        cgm::PatternSize, cgm::EdgeVisibility, cgm::InteriorStyle, cgm::HatchIndexAttribute,
        cgm::PatternIndexAttribute, cgm::AspectSourceFlags, cgm::FontListDescriptor,
        cgm::CharCodeAnnouncer, cgm::TextFontIndex, cgm::TextPrecision, cgm::TextPath,
        cgm::CharacterExpansion, cgm::CharacterSpacing, cgm::TextAlignment,
        cgm::LineRepresentation, cgm::MarkerRepresentation, cgm::TextRepresentation,
        cgm::FillRepresentation, cgm::PickIdentifier, cgm::MetafileMessage,
        cgm::ApplicationData, cgm::MetafileDefaultsReplacement>(element);
}

class CgmInput : public gks::Workstation
{
public:
    CgmInput(std::unique_ptr<std::istream> stream, cgm::Encoding encoding, const cgm::ReadLimits &limits)
        : stream(std::move(stream)), reader(cgm::createReader(*this->stream, encoding, limits))
    {
    }

    bool hasHeader()
    {
        const std::optional<cgm::Element> begin = reader->next();
        return begin && std::holds_alternative<cgm::BeginMetafile>(*begin);
    }

    std::optional<gks::CgmReadDiagnostic> diagnostic() const { return readDiagnostic; }

    GError inspectMetafileItem(Ggksmit &item) override
    {
        if (const GError result = ensureItem())
        {
            return result;
        }
        item = {static_cast<Gint>(pending->type), static_cast<Gint>(pending->payload.size())};
        return GERROR_NONE;
    }

    GError readMetafileItem(Gint length, Gchar *data) override
    {
        if (const GError result = ensureItem())
        {
            return result;
        }
        if (length > 0 && !pending->payload.empty())
        {
            const std::size_t count = std::min(static_cast<std::size_t>(length), pending->payload.size());
            std::copy_n(pending->payload.data(), count, data);
        }
        if (pending->type == gks::MetafileItem::End)
        {
            failure = GERROR_NO_MORE_ITEMS;
        }
        pending.reset();
        return GERROR_NONE;
    }

private:
    using Item = gks::MetafileItemData;

    GError queue(Item item)
    {
        if (item.payload.size() > maxItemBytes - queuedBytes)
        {
            return GERROR_GKS_STORAGE_OVERFLOW;
        }
        queuedBytes += item.payload.size();
        queued.push_back(std::move(item));
        return GERROR_NONE;
    }

    bool takeQueued()
    {
        if (queued.empty())
        {
            return false;
        }
        queuedBytes -= queued.front().payload.size();
        pending = std::move(queued.front());
        queued.pop_front();
        return true;
    }

    std::optional<Glimit> clip() const { return clippingEnabled ? rectangle : std::nullopt; }

    bool clippedOut() const
    {
        return clippingEnabled && rectangle
            && (rectangle->xmin >= rectangle->xmax || rectangle->ymin >= rectangle->ymax);
    }

    std::optional<Gcobundl> mappedColor(const cgm::ColorValue &color) const
    {
        if (const cgm::DirectColor *direct = std::get_if<cgm::DirectColor>(&color))
        {
            return direct->black ? std::nullopt : std::optional<Gcobundl>(rgb(*direct));
        }
        const cgm::ColorIndex *index = std::get_if<cgm::ColorIndex>(&color);
        const auto found = palette.find(index->value);
        if (found != palette.end())
        {
            return found->second;
        }
        if (index->value == 0)
        {
            return backgroundColor.value_or(Gcobundl{1, 1, 1});
        }
        return Gcobundl{0, 0, 0};
    }

    std::optional<Gfloat> strokeSize(const cgm::AttributeSize &size) const
    {
        const double value = gks::cgmNumber(size.value);
        const double realized = size.mode == cgm::SpecificationMode::Absolute ? value * coordinates.scale() : value;
        return realized >= 0 && realized <= std::numeric_limits<Gfloat>::max()
            ? std::optional<Gfloat>(static_cast<Gfloat>(realized)) : std::nullopt;
    }

    template<typename Point>
    bool mapPoints(const std::vector<Point> &source, std::size_t start, std::size_t count,
        std::vector<Gpoint> &mapped) const
    {
        mapped.reserve(count);
        for (std::size_t i = start; i < start + count; ++i)
        {
            const std::optional<Gpoint> point = coordinates.mapPoint(source[i]);
            if (!point)
            {
                return false;
            }
            mapped.push_back(*point);
        }
        return true;
    }

    template<typename Point>
    GError emitLines(const std::vector<Point> &points, bool disjoint)
    {
        if (points.size() < 2 || (disjoint && points.size() % 2 != 0))
        {
            return GERROR_INVALID_ITEM;
        }
        if (points.size() > maxPoints)
        {
            return GERROR_GKS_STORAGE_OVERFLOW;
        }
        if (clippedOut())
        {
            return GERROR_NONE;
        }
        const Stroke stroke = line.realized();
        const std::optional<Gfloat> width = strokeSize(stroke.size);
        const std::optional<Gcobundl> color = mappedColor(stroke.color);
        if (stroke.type < 1 || stroke.type > 4 || !width || !color
            || (stroke.size.mode != cgm::SpecificationMode::Absolute
                && stroke.size.mode != cgm::SpecificationMode::Scaled))
        {
            return GERROR_CANT_INTERPRET_ITEM;
        }
        const std::size_t count = disjoint ? 2 : points.size();
        for (std::size_t start = 0; start < points.size(); start += count)
        {
            gks::RetainedPolyline path{{}, static_cast<Gint>(stroke.type), 0, *width, clip(),
                stroke.size.mode == cgm::SpecificationMode::Absolute};
            if (!mapPoints(points, start, count, path.points))
            {
                return GERROR_INVALID_ITEM;
            }
            if (const GError status = queue(gks::encodeMetafilePrimitive(path, {}, {}, 0, {*color})))
            {
                return status;
            }
        }
        return GERROR_NONE;
    }

    template<typename Kind>
    StrokeState *forStroke(Kind value, Kind lineKind, Kind markerKind)
    {
        return value == lineKind ? &line : (value == markerKind ? &marker : nullptr);
    }

    void applyStrokeAttributes(const cgm::Element &element)
    {
        if (const cgm::TypeAttribute *value = std::get_if<cgm::TypeAttribute>(&element))
        {
            if (StrokeState *state = forStroke(value->kind, cgm::TypeAttributeKind::Line, cgm::TypeAttributeKind::Marker))
            {
                state->individual.type = value->value;
            }
        }
        else if (const cgm::AttributeSize *size = std::get_if<cgm::AttributeSize>(&element))
        {
            if (StrokeState *state = forStroke(size->attribute, cgm::SizeAttribute::LineWidth, cgm::SizeAttribute::MarkerSize))
            {
                state->individual.size = *size;
            }
        }
        else if (const cgm::ColorAttribute *value = std::get_if<cgm::ColorAttribute>(&element))
        {
            if (StrokeState *state = forStroke(value->kind, cgm::ColorAttributeKind::Line, cgm::ColorAttributeKind::Marker))
            {
                state->individual.color = value->value;
            }
        }
        else if (const cgm::BundleIndex *bundle = std::get_if<cgm::BundleIndex>(&element))
        {
            if (StrokeState *state = forStroke(bundle->kind, cgm::BundleKind::Line, cgm::BundleKind::Marker))
            {
                state->index = bundle->index;
            }
        }
        else if (const cgm::LineRepresentation *rep = std::get_if<cgm::LineRepresentation>(&element))
        {
            line.bundles[rep->index] = {rep->type, rep->width, rep->color};
        }
        else if (const cgm::MarkerRepresentation *rep = std::get_if<cgm::MarkerRepresentation>(&element))
        {
            marker.bundles[rep->index] = {rep->type, rep->size, rep->color};
        }
        else if (const cgm::AspectSourceFlags *flags = std::get_if<cgm::AspectSourceFlags>(&element))
        {
            for (const cgm::AspectSourceFlag &flag : flags->flags)
            {
                const int aspect = static_cast<int>(flag.aspect);
                if (aspect >= 0 && aspect < 6)
                {
                    StrokeState &state = aspect < 3 ? line : marker;
                    state.bundled[aspect % 3] = flag.source == cgm::AspectSource::Bundled;
                }
            }
        }
    }

    template<typename Point>
    GError emitMarkers(const std::vector<Point> &points)
    {
        if (points.size() > maxPoints)
        {
            return GERROR_GKS_STORAGE_OVERFLOW;
        }
        if (clippedOut())
        {
            return GERROR_NONE;
        }
        const Stroke stroke = marker.realized();
        const std::optional<Gfloat> size = strokeSize(stroke.size);
        const std::optional<Gcobundl> color = mappedColor(stroke.color);
        if (stroke.type < GMK_DOT || stroke.type > GMK_DIAGONAL_CROSS || !size || !color
            || (stroke.size.mode != cgm::SpecificationMode::Absolute
                && stroke.size.mode != cgm::SpecificationMode::Scaled))
        {
            return GERROR_CANT_INTERPRET_ITEM;
        }
        gks::RetainedPolymarker marks{{}, clip(), static_cast<Gint>(stroke.type), *size, 0,
            {0, 1}, stroke.size.mode == cgm::SpecificationMode::Absolute};
        if (!mapPoints(points, 0, points.size(), marks.centers))
        {
            return GERROR_INVALID_ITEM;
        }
        return queue(gks::encodeMetafilePrimitive(marks, {}, {}, 0, {*color}));
    }

    std::optional<Gpoint> textDirection(const cgm::VdcPoint &value, double height) const
    {
        const std::optional<Gpoint> mapped = coordinates.direction(value);
        if (!mapped)
        {
            return std::nullopt;
        }
        const double length = std::hypot(static_cast<double>(mapped->x), static_cast<double>(mapped->y));
        if (!(length > 0))
        {
            return std::nullopt;
        }
        return Gpoint{static_cast<Gfloat>(mapped->x / length * height),
            static_cast<Gfloat>(mapped->y / length * height)};
    }

    GError beginText(const cgm::TextElement &label)
    {
        const std::optional<Gpoint> position = coordinates.position(label.position);
        const TextStyle style = text.realized();
        const double height = text.height ? *text.height * coordinates.scale() : 0.01;
        if (!(height > 0 && height <= std::numeric_limits<Gfloat>::max()))
        {
            return GERROR_INVALID_ITEM;
        }
        const std::optional<Gpoint> up = textDirection(text.up, height);
        const std::optional<Gpoint> base = textDirection(text.base, height);
        const std::optional<Gcobundl> color = mappedColor(style.color);
        if (!position || !up || !base || !color
            || text.horizontal == cgm::HorizAlign::Continuous || text.vertical == cgm::VertAlign::Continuous)
        {
            return GERROR_CANT_INTERPRET_ITEM;
        }
        if (!(style.expansion > 0) || style.expansion > std::numeric_limits<Gfloat>::max()
            || !std::isfinite(style.spacing) || std::abs(style.spacing) > std::numeric_limits<Gfloat>::max()
            || label.text.find('\0') != std::string::npos)
        {
            return GERROR_INVALID_ITEM;
        }
        constexpr std::array<Gtxprec, 3> precisions{GP_STRING, GP_CHAR, GP_STROKE};
        constexpr std::array<Gtxpath, 4> paths{GTP_RIGHT, GTP_LEFT, GTP_UP, GTP_DOWN};
        constexpr std::array<Gtxhor, 4> horizontal{GAH_NORMAL, GAH_LEFT, GAH_CENTER, GAH_RIGHT};
        constexpr std::array<Gtxver, 6> vertical{GAV_NORMAL, GAV_TOP, GAV_CAP, GAV_HALF, GAV_BASE, GAV_BOTTOM};
        Gtxprec precision = precisions[static_cast<std::size_t>(style.precision)];
        if (!fonts.empty() && (style.font < 1 || static_cast<std::size_t>(style.font) > fonts.size()
                || (fonts[style.font - 1] != "Courier" && fonts[style.font - 1] != "COURIER")))
        {
            precision = GP_STROKE;
        }
        pendingText = gks::Text{*position, *base, *up, label.text, clip(),
            {horizontal[static_cast<std::size_t>(text.horizontal)], vertical[static_cast<std::size_t>(text.vertical)]},
            paths[static_cast<std::size_t>(text.path)], {1, precision}, 0,
            static_cast<Gfloat>(style.expansion), static_cast<Gfloat>(style.spacing)};
        textColor = *color;
        return label.flag == cgm::TextFlag::Final ? finishText() : GERROR_NONE;
    }

    GError finishText()
    {
        GError result = GERROR_NONE;
        if (!pendingText->string.empty() && !clippedOut())
        {
            result = queue(gks::encodeMetafilePrimitive(*pendingText, {}, {}, 0, {textColor}));
        }
        pendingText.reset();
        return result;
    }

    bool applyTextAttributes(const cgm::Element &element)
    {
        if (const cgm::FontListDescriptor *list = std::get_if<cgm::FontListDescriptor>(&element))
        {
            fonts = list->names;
        }
        else if (const cgm::TextFontIndex *font = std::get_if<cgm::TextFontIndex>(&element))
        {
            text.individual.font = font->index;
        }
        else if (const cgm::TextPrecision *precision = std::get_if<cgm::TextPrecision>(&element))
        {
            text.individual.precision = *precision;
        }
        else if (const cgm::CharacterHeight *height = std::get_if<cgm::CharacterHeight>(&element))
        {
            text.height = gks::cgmNumber(height->value);
        }
        else if (const cgm::CharacterOrientation *orientation = std::get_if<cgm::CharacterOrientation>(&element))
        {
            text.up = orientation->up;
            text.base = orientation->base;
        }
        else if (const cgm::CharacterExpansion *expansion = std::get_if<cgm::CharacterExpansion>(&element))
        {
            text.individual.expansion = gks::cgmNumber(expansion->factor);
        }
        else if (const cgm::CharacterSpacing *spacing = std::get_if<cgm::CharacterSpacing>(&element))
        {
            text.individual.spacing = gks::cgmNumber(spacing->spacing);
        }
        else if (const cgm::TextPath *path = std::get_if<cgm::TextPath>(&element))
        {
            text.path = *path;
        }
        else if (const cgm::TextAlignment *align = std::get_if<cgm::TextAlignment>(&element))
        {
            text.horizontal = align->horizontal;
            text.vertical = align->vertical;
        }
        else if (const cgm::TextRepresentation *bundle = std::get_if<cgm::TextRepresentation>(&element))
        {
            text.bundles[bundle->index] = {bundle->fontIndex, bundle->precision,
                gks::cgmNumber(bundle->expansion), gks::cgmNumber(bundle->spacing), bundle->color};
        }
        else if (const cgm::BundleIndex *bundle = std::get_if<cgm::BundleIndex>(&element);
            bundle && bundle->kind == cgm::BundleKind::Text)
        {
            text.index = bundle->index;
        }
        else if (const cgm::ColorAttribute *color = std::get_if<cgm::ColorAttribute>(&element);
            color && color->kind == cgm::ColorAttributeKind::Text)
        {
            text.individual.color = color->value;
        }
        else if (const cgm::AspectSourceFlags *flags = std::get_if<cgm::AspectSourceFlags>(&element))
        {
            bool changesText = false;
            for (const cgm::AspectSourceFlag &flag : flags->flags)
            {
                const int index = static_cast<int>(flag.aspect) - static_cast<int>(cgm::Aspect::TextFontIndex);
                if (index >= 0 && index < 5)
                {
                    text.bundled[index] = flag.source == cgm::AspectSource::Bundled;
                    changesText = true;
                }
            }
            return changesText;
        }
        else
        {
            return false;
        }
        return true;
    }

    GError translateText(const cgm::Element &element)
    {
        if (const cgm::TextElement *label = std::get_if<cgm::TextElement>(&element))
        {
            return beginText(*label);
        }
        if (const cgm::AppendText *next = std::get_if<cgm::AppendText>(&element))
        {
            if (!pendingText || next->text.find('\0') != std::string::npos)
            {
                return GERROR_INVALID_ITEM;
            }
            if (next->text.size() > maxItemBytes - pendingText->string.size())
            {
                return GERROR_GKS_STORAGE_OVERFLOW;
            }
            pendingText->string += next->text;
            return next->flag == cgm::TextFlag::Final ? finishText() : GERROR_NONE;
        }
        if (applyTextAttributes(element) && pendingText)
        {
            return GERROR_CANT_INTERPRET_ITEM;
        }
        return GERROR_NONE;
    }

    static bool validGrid(const cgm::ColorGrid &grid)
    {
        return grid.columns > 0 && grid.rows > 0
            && static_cast<std::size_t>(grid.rows) <= maxCells / grid.columns
            && grid.cells.size() == static_cast<std::size_t>(grid.columns) * grid.rows;
    }

    GError translateGridColors(const cgm::ColorGrid &grid, ItemColors &palette, std::vector<Gint> &cells) const
    {
        if (!validGrid(grid))
        {
            return GERROR_INVALID_ITEM;
        }
        cells.reserve(grid.cells.size());
        for (const cgm::ColorValue &source : grid.cells)
        {
            const std::optional<Gcobundl> color = mappedColor(source);
            if (!color)
            {
                return GERROR_CANT_INTERPRET_ITEM;
            }
            cells.push_back(palette.index(*color));
            if (palette.values.size() > maxReplayColors)
            {
                return GERROR_GKS_STORAGE_OVERFLOW;
            }
        }
        return GERROR_NONE;
    }

    GError emitSkewedGrid(const gks::CellArray &grid, Gpoint rowEnd,
        const std::vector<Gcobundl> &colors)
    {
        const Gpoint p = grid.rectangle.ul;
        const Gpoint q = grid.rectangle.lr;
        const double columnX = static_cast<double>(rowEnd.x) - p.x;
        const double columnY = static_cast<double>(rowEnd.y) - p.y;
        const double rowX = static_cast<double>(q.x) - rowEnd.x;
        const double rowY = static_cast<double>(q.y) - rowEnd.y;
        constexpr double limit = std::numeric_limits<Gfloat>::max();
        if (columnX * rowY == columnY * rowX
            || std::abs(p.x + rowX) > limit || std::abs(p.y + rowY) > limit)
        {
            return GERROR_INVALID_ITEM;
        }

        const auto corner = [&](Guint column, Guint row) -> Gpoint
        {
            const double x = static_cast<double>(column) / grid.dimensions.x_dim;
            const double y = static_cast<double>(row) / grid.dimensions.y_dim;
            return {static_cast<Gfloat>(p.x + x * columnX + y * rowX),
                static_cast<Gfloat>(p.y + x * columnY + y * rowY)};
        };
        for (Guint row = 0; row < grid.dimensions.y_dim; ++row)
        {
            Guint start = 0;
            while (start < grid.dimensions.x_dim)
            {
                const Gint index = grid.colorAt(start, row);
                Guint end = start + 1;
                while (end < grid.dimensions.x_dim && grid.colorAt(end, row) == index)
                {
                    ++end;
                }
                const gks::FillArea area{{corner(start, row), corner(end, row),
                    corner(end, row + 1), corner(start, row + 1)}, grid.clip, GSOLID, 1, 0};
                if (const GError error = queue(gks::encodeMetafilePrimitive(area, {}, {}, 0, {colors[index]})))
                {
                    return error;
                }
                start = end;
            }
        }
        return GERROR_NONE;
    }

    GError emitCellArray(const cgm::CellArray &source)
    {
        const std::optional<Gpoint> p = coordinates.position(source.p);
        const std::optional<Gpoint> q = coordinates.position(source.q);
        const std::optional<Gpoint> r = coordinates.position(source.r);
        if (!p || !q || !r)
        {
            return GERROR_CANT_INTERPRET_ITEM;
        }
        if (clippedOut())
        {
            return GERROR_NONE;
        }

        ItemColors colors;
        std::vector<Gint> cells;
        if (const GError error = translateGridColors(source.grid, colors, cells))
        {
            return error;
        }
        const gks::CellArray grid{{*p, *q},
            {static_cast<Guint>(source.grid.columns), static_cast<Guint>(source.grid.rows)},
            static_cast<std::size_t>(source.grid.columns), std::move(cells), clip()};
        if (p->y == r->y && r->x == q->x && p->x != q->x && p->y != q->y)
        {
            return queue(gks::encodeMetafilePrimitive(grid, {}, {}, 0, colors.values));
        }
        return emitSkewedGrid(grid, *r, colors.values);
    }

    GError attachPattern(gks::FillArea &area, std::int64_t index, ItemColors &colors) const
    {
        if (index < 1 || index > std::numeric_limits<int>::max())
        {
            return GERROR_INVALID_ITEM;
        }
        const auto table = fill.patterns.find(static_cast<int>(index));
        if (table == fill.patterns.end() || !fill.size
            || fill.size->mode != cgm::SpecificationMode::Absolute)
        {
            return GERROR_CANT_INTERPRET_ITEM;
        }
        const std::optional<Gpoint> width = coordinates.direction(fill.size->width);
        const std::optional<Gpoint> height = coordinates.direction(fill.size->height);
        const std::optional<Gpoint> origin = coordinates.position(fill.reference);
        if (!width || !height || !origin)
        {
            return GERROR_CANT_INTERPRET_ITEM;
        }
        const cgm::ColorGrid &grid = table->second;
        std::shared_ptr<gks::IndexedPattern> pattern = std::make_shared<gks::IndexedPattern>();
        if (const GError status = translateGridColors(grid, colors, pattern->colors))
        {
            return status;
        }
        pattern->dimensions = {static_cast<Guint>(grid.columns), static_cast<Guint>(grid.rows)};
        area.patternWidth = *width;
        area.patternHeight = *height;
        area.patternReference = *origin;
        area.indexedPattern = std::move(pattern);
        area.styleIndex = static_cast<Gint>(index);
        return GERROR_NONE;
    }

    template<typename Point>
    GError emitPolygon(const std::vector<Point> &points)
    {
        if (points.size() > maxPoints)
        {
            return GERROR_GKS_STORAGE_OVERFLOW;
        }
        if (points.size() < 3)
        {
            return GERROR_INVALID_ITEM;
        }
        if (clippedOut())
        {
            return GERROR_NONE;
        }
        std::vector<Gpoint> contour;
        if (!mapPoints(points, 0, points.size(), contour))
        {
            return GERROR_INVALID_ITEM;
        }
        const FillStyle style = fill.realized();
        if (style.interior != cgm::InteriorStyle::Empty)
        {
            if (const GError status = emitInterior(contour, style))
            {
                return status;
            }
        }
        if (fill.edges && style.interior != cgm::InteriorStyle::Hollow)
        {
            contour.push_back(contour.front());
            const gks::RetainedPolyline edge{std::move(contour), GLN_SOLID, 0, 1.0f, clip()};
            return queue(gks::encodeMetafilePrimitive(edge, {}, {}, 0, {{0, 0, 0}}));
        }
        return GERROR_NONE;
    }

    GError emitInterior(const std::vector<Gpoint> &contour, const FillStyle &style)
    {
        const std::optional<Gcobundl> color = mappedColor(style.color);
        if (!color)
        {
            return GERROR_CANT_INTERPRET_ITEM;
        }
        gks::FillArea area{contour, clip(), GHOLLOW, 1, 0};
        ItemColors colors;
        area.colorIndex = colors.index(*color);
        switch (style.interior)
        {
        case cgm::InteriorStyle::Hollow: break;
        case cgm::InteriorStyle::Solid: area.interior = GSOLID; break;
        case cgm::InteriorStyle::Hatch:
        {
            constexpr std::array<Gint, 6> hatchStyles{-2, -1, -3, -4, -5, -6};
            if (style.hatch < 1 || style.hatch > static_cast<std::int64_t>(hatchStyles.size()))
            {
                return GERROR_CANT_INTERPRET_ITEM;
            }
            area.interior = GHATCH;
            area.styleIndex = hatchStyles[style.hatch - 1];
            break;
        }
        case cgm::InteriorStyle::Pattern:
            area.interior = GPATTERN;
            if (const GError status = attachPattern(area, style.pattern, colors))
            {
                return status;
            }
            break;
        default: return GERROR_CANT_INTERPRET_ITEM;
        }
        return queue(gks::encodeMetafilePrimitive(area, {}, {}, 0, colors.values));
    }

    void applyFillAttributes(const cgm::Element &element)
    {
        if (const cgm::InteriorStyle *value = std::get_if<cgm::InteriorStyle>(&element))
        {
            fill.individual.interior = *value;
        }
        else if (const cgm::HatchIndexAttribute *value = std::get_if<cgm::HatchIndexAttribute>(&element))
        {
            fill.individual.hatch = value->index;
        }
        else if (const cgm::PatternIndexAttribute *value = std::get_if<cgm::PatternIndexAttribute>(&element))
        {
            fill.individual.pattern = value->index;
        }
        else if (const cgm::PatternTable *table = std::get_if<cgm::PatternTable>(&element))
        {
            fill.patterns[table->index] = table->grid;
        }
        else if (const cgm::FillReferencePoint *point = std::get_if<cgm::FillReferencePoint>(&element))
        {
            fill.reference = point->point;
        }
        else if (const cgm::PatternSize *size = std::get_if<cgm::PatternSize>(&element))
        {
            fill.size = *size;
        }
        else if (const cgm::EdgeVisibility *value = std::get_if<cgm::EdgeVisibility>(&element))
        {
            fill.edges = value->enabled;
        }
        else if (const cgm::ColorAttribute *value = std::get_if<cgm::ColorAttribute>(&element);
            value && value->kind == cgm::ColorAttributeKind::Fill)
        {
            fill.individual.color = value->value;
        }
        else if (const cgm::BundleIndex *bundle = std::get_if<cgm::BundleIndex>(&element);
            bundle && bundle->kind == cgm::BundleKind::Fill)
        {
            fill.index = bundle->index;
        }
        else if (const cgm::FillRepresentation *rep = std::get_if<cgm::FillRepresentation>(&element))
        {
            fill.bundles[rep->index] = {rep->style, rep->color, rep->hatchIndex, rep->patternIndex};
        }
        else if (const cgm::AspectSourceFlags *flags = std::get_if<cgm::AspectSourceFlags>(&element))
        {
            for (const cgm::AspectSourceFlag &flag : flags->flags)
            {
                const int index = static_cast<int>(flag.aspect) - static_cast<int>(cgm::Aspect::InteriorStyle);
                if (index >= 0 && index < 4)
                {
                    fill.bundled[index] = flag.source == cgm::AspectSource::Bundled;
                }
            }
        }
    }

    GError translateFill(const cgm::Element &element)
    {
        if (const cgm::Polygon *polygon = std::get_if<cgm::Polygon>(&element))
        {
            return std::visit([this](const auto &points) { return emitPolygon(points); }, polygon->points);
        }
        if (const cgm::CellArray *array = std::get_if<cgm::CellArray>(&element))
        {
            return emitCellArray(*array);
        }
        applyFillAttributes(element);
        return GERROR_NONE;
    }

    GError translateStroke(const cgm::Element &element)
    {
        if (const cgm::IntegerPolyline *path = std::get_if<cgm::IntegerPolyline>(&element))
        {
            return emitLines(path->points, false);
        }
        if (const cgm::RealPolyline *path = std::get_if<cgm::RealPolyline>(&element))
        {
            return emitLines(path->points, false);
        }
        if (const cgm::DisjointPolyline *path = std::get_if<cgm::DisjointPolyline>(&element))
        {
            return std::visit([this](const auto &points) { return emitLines(points, true); }, path->points);
        }
        if (const cgm::Polymarker *marks = std::get_if<cgm::Polymarker>(&element))
        {
            return std::visit([this](const auto &points) { return emitMarkers(points); }, marks->points);
        }
        applyStrokeAttributes(element);
        return GERROR_NONE;
    }

    Gcobundl rgb(const cgm::DirectColor &color) const
    {
        const auto component = [](std::uint32_t value, std::uint32_t low, std::uint32_t high)
        {
            return high > low ? static_cast<Gfloat>(std::clamp(
                (static_cast<double>(value) - low) / (high - low), 0.0, 1.0)) : 0.0f;
        };
        return {component(color.red, colorMinimum.red, colorMaximum.red),
            component(color.green, colorMinimum.green, colorMaximum.green),
            component(color.blue, colorMinimum.blue, colorMaximum.blue)};
    }

    bool applyColor(const cgm::Element &element)
    {
        if (const cgm::ColorPrecision *precision = std::get_if<cgm::ColorPrecision>(&element))
        {
            const std::uint32_t max = std::visit([](const auto &operand) -> std::uint32_t
            {
                using Operand = std::decay_t<decltype(operand)>;
                if constexpr (std::is_same_v<Operand, cgm::BinaryIntegerPrecision>)
                {
                    return operand.width == 32 ? 0xffffffffu : (std::uint32_t{1} << operand.width) - 1;
                }
                else
                {
                    return operand.maximum;
                }
            }, precision->value);
            colorMaximum = {max, max, max};
        }
        else if (const cgm::ColorValueExtent *extent = std::get_if<cgm::ColorValueExtent>(&element))
        {
            colorMinimum = extent->minimum;
            colorMaximum = extent->maximum;
        }
        else if (const cgm::ColorTable *table = std::get_if<cgm::ColorTable>(&element))
        {
            std::uint64_t index = table->startIndex.value;
            for (const cgm::DirectColor &color : table->colors)
            {
                palette[static_cast<std::uint32_t>(index++)] = rgb(color);
            }
        }
        else if (const cgm::BackgroundColor *background = std::get_if<cgm::BackgroundColor>(&element))
        {
            backgroundColor = rgb(background->value);
        }
        else
        {
            return false;
        }
        return true;
    }

    GError pictureControl(const cgm::Element &element)
    {
        if (const cgm::MetafileDefaultsReplacement *replacement =
            std::get_if<cgm::MetafileDefaultsReplacement>(&element))
        {
            defaults = replacement->payload;
        }
        else if (const cgm::VdcType *type = std::get_if<cgm::VdcType>(&element))
        {
            vdcType = *type;
        }
        else if (std::holds_alternative<cgm::BeginPicture>(element))
        {
            coordinates = {};
            if (vdcType == cgm::VdcType::Real)
            {
                coordinates.setExtent(cgm::RealVdcRectangle{{{0.0, 0.0}, {1.0, 1.0}}});
            }
            line = {};
            marker = {};
            text = {};
            fill = {};
            palette.clear();
            backgroundColor.reset();
            rectangle.reset();
            clippingEnabled = true;
            if (defaults)
            {
                for (const cgm::Element &value : defaults->elements)
                {
                    if (!supportedElement(value))
                    {
                        return GERROR_CANT_INTERPRET_ITEM;
                    }
                    applyStrokeAttributes(value);
                    applyTextAttributes(value);
                    applyFillAttributes(value);
                    if (applyColor(value))
                    {
                        continue;
                    }
                    if (const GError status = pictureControl(value))
                    {
                        return status;
                    }
                }
            }
        }
        else if (const cgm::VdcExtent *extent = std::get_if<cgm::VdcExtent>(&element))
        {
            return coordinates.setExtent(extent->corners) ? GERROR_NONE : GERROR_INVALID_ITEM;
        }
        else if (const cgm::BeginPictureBody *body = std::get_if<cgm::BeginPictureBody>(&element))
        {
            clippingEnabled = body->clippingEnabled;
            rectangle = coordinates.rectangle(body->clipRectangle);
            if (!rectangle)
            {
                return GERROR_INVALID_ITEM;
            }
            if (pictureStarted)
            {
                std::ostringstream payload = gks::metafilePayload();
                payload << GALWAYS;
                pending = Item{gks::MetafileItem::Clear, payload.str()};
            }
            pictureStarted = true;
            if (backgroundColor)
            {
                std::ostringstream payload = gks::metafilePayload();
                payload << 0 << ' ' << backgroundColor->red << ' ' << backgroundColor->green
                    << ' ' << backgroundColor->blue;
                Item color{gks::MetafileItem::Color, payload.str()};
                if (pending)
                {
                    nextControl = std::move(color);
                }
                else
                {
                    pending = std::move(color);
                }
            }
        }
        else if (const cgm::ClipRectangle *clip = std::get_if<cgm::ClipRectangle>(&element))
        {
            rectangle = coordinates.rectangle(clip->corners);
            return rectangle ? GERROR_NONE : GERROR_INVALID_ITEM;
        }
        else if (const cgm::ClipIndicator *clip = std::get_if<cgm::ClipIndicator>(&element))
        {
            clippingEnabled = clip->enabled;
        }
        else if (const cgm::ColorModel *model = std::get_if<cgm::ColorModel>(&element))
        {
            return *model == cgm::ColorModel::RGB ? GERROR_NONE : GERROR_CANT_INTERPRET_ITEM;
        }
        else if (const cgm::PictureScaling *scale = std::get_if<cgm::PictureScaling>(&element))
        {
            return scale->mode == cgm::ScalingMode::Abstract ? GERROR_NONE : GERROR_CANT_INTERPRET_ITEM;
        }
        return GERROR_NONE;
    }

    GError ensureItem()
    {
        if (failure != GERROR_NONE)
        {
            return failure;
        }
        if (pending)
        {
            return GERROR_NONE;
        }
        if (nextControl)
        {
            pending = std::move(nextControl);
            nextControl.reset();
            return GERROR_NONE;
        }
        if (takeQueued())
        {
            return GERROR_NONE;
        }
        try
        {
            while (const std::optional<cgm::Element> element = reader->next())
            {
                if (std::holds_alternative<cgm::EndMetafile>(*element))
                {
                    pending = Item{gks::MetafileItem::End, {}};
                    return GERROR_NONE;
                }
                if (const cgm::MetafileMessage *message = std::get_if<cgm::MetafileMessage>(&*element))
                {
                    if (message->text.size() > maxItemBytes)
                    {
                        failure = GERROR_GKS_STORAGE_OVERFLOW;
                        return failure;
                    }
                    if (message->text.find('\0') != std::string::npos)
                    {
                        break;
                    }
                    pending = Item{gks::MetafileItem::Message, message->text};
                    return GERROR_NONE;
                }
                if (!supportedElement(*element))
                {
                    failure = GERROR_CANT_INTERPRET_ITEM;
                    return failure;
                }
                if (applyColor(*element))
                {
                    continue;
                }
                if (const GError status = pictureControl(*element))
                {
                    failure = status;
                    return failure;
                }
                if (pending)
                {
                    return GERROR_NONE;
                }
                if (const GError status = translateText(*element))
                {
                    failure = status;
                    return failure;
                }
                if (const GError status = translateStroke(*element))
                {
                    failure = status;
                    return failure;
                }
                if (const GError status = translateFill(*element))
                {
                    failure = status;
                    return failure;
                }
                if (takeQueued())
                {
                    return GERROR_NONE;
                }
            }
        }
        catch (const cgm::ReadError &error)
        {
            readDiagnostic = gks::CgmReadDiagnostic{error.kind, error.location, error.element};
            failure = classify(error.kind);
            return failure;
        }
        catch (const std::ios_base::failure &)
        {
            failure = GERROR_IO_ERROR_WHILE_READING_WS;
            return failure;
        }
        catch (const std::bad_alloc &)
        {
            failure = GERROR_GKS_STORAGE_OVERFLOW;
            return failure;
        }
        failure = GERROR_INVALID_ITEM;
        return failure;
    }

    std::unique_ptr<std::istream> stream;
    std::unique_ptr<cgm::MetafileReader> reader;
    std::optional<Item> pending;
    std::optional<Item> nextControl;
    std::deque<Item> queued;
    std::size_t queuedBytes = 0;
    StrokeState line;
    StrokeState marker;
    TextState text;
    FillState fill;
    std::vector<std::string> fonts;
    std::optional<gks::Text> pendingText;
    Gcobundl textColor{};
    std::optional<Gcobundl> backgroundColor;
    std::map<std::uint32_t, Gcobundl> palette;
    cgm::DirectColor colorMinimum{0, 0, 0};
    cgm::DirectColor colorMaximum{255, 255, 255};
    std::optional<gks::CgmReadDiagnostic> readDiagnostic;
    GError failure = GERROR_NONE;
    gks::CgmCoordinates coordinates;
    cgm::VdcType vdcType = cgm::VdcType::Integer;
    std::shared_ptr<const cgm::MetafileDefaultElements> defaults;
    std::optional<Glimit> rectangle;
    bool clippingEnabled = true;
    bool pictureStarted = false;
};

std::unique_ptr<gks::Workstation> openCgmInput(const Gconn *connection, cgm::Encoding encoding)
{
    if (!connection || !*connection)
    {
        return nullptr;
    }
    std::unique_ptr<std::ifstream> stream = std::make_unique<std::ifstream>(connection, std::ios::binary);
    cgm::ReadLimits limits{};
    limits.elementBytes = maxItemBytes;
    return gks::openCgmInputStream(std::move(stream), encoding, limits);
}
} // namespace

std::optional<gks::CgmReadDiagnostic> gks::cgmReadDiagnostic(const Workstation &workstation)
{
    const CgmInput *const input = dynamic_cast<const CgmInput *>(&workstation);
    return input ? input->diagnostic() : std::nullopt;
}

std::unique_ptr<gks::Workstation> gks::openCgmInputStream(std::unique_ptr<std::istream> stream,
    cgm::Encoding encoding, const cgm::ReadLimits &limits)
{
    if (!stream || !*stream)
    {
        return nullptr;
    }
    try
    {
        std::unique_ptr<CgmInput> input = std::make_unique<CgmInput>(std::move(stream), encoding, limits);
        return input->hasHeader() ? std::move(input) : nullptr;
    }
    catch (const cgm::ReadError &)
    {
        return nullptr;
    }
    catch (const std::ios_base::failure &)
    {
        return nullptr;
    }
}

std::unique_ptr<gks::Workstation> gks::openCgmBinaryInput(const Gconn *connection)
{
    return openCgmInput(connection, cgm::Encoding::Binary);
}

std::unique_ptr<gks::Workstation> gks::openCgmClearTextInput(const Gconn *connection)
{
    return openCgmInput(connection, cgm::Encoding::ClearText);
}
