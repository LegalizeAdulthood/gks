#include <gks/drawing_input.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <map>

namespace
{
using gks::DrawingPoint;
using gks::DrawingTransform;
constexpr double pi = 3.14159265358979323846;
constexpr std::size_t maxPoints = 200000;
constexpr GError invalid = GERROR_INVALID_ITEM_CONTENT_DATA;
constexpr GError unsupported = GERROR_CANT_INTERPRET_ITEM;

struct Group
{
    int code;
    std::string_view value;
};

int integer(std::string_view text)
{
    if (text.empty())
    {
        throw invalid;
    }
    if (text.front() == '+')
    {
        text.remove_prefix(1);
    }
    int result = 0;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), result);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size())
    {
        throw invalid;
    }
    return result;
}

std::string_view takeLine(std::string_view &input)
{
    if (input.empty())
    {
        throw invalid;
    }
    const std::size_t end = input.find('\n');
    const std::string_view line = gks::drawingTrim(input.substr(0, end));
    input.remove_prefix(end == input.npos ? input.size() : end + 1);
    return line;
}

std::vector<Group> readGroups(std::string_view text)
{
    if (text.substr(0, 3) == "\xef\xbb\xbf")
    {
        text.remove_prefix(3);
    }
    std::vector<Group> groups;
    while (!gks::drawingTrim(text).empty())
    {
        const int code = integer(takeLine(text));
        const std::string_view value = takeLine(text);
        if (code != 999)
        {
            groups.push_back({code, value});
        }
    }
    return groups;
}

struct Record
{
    std::string_view name;
    const Group *first;
    const Group *last;

    std::string_view field(int code) const
    {
        const Group *found = std::find_if(first, last, [code](const Group &group) { return group.code == code; });
        return found == last ? std::string_view{} : found->value;
    }

    int whole(int code, int fallback = 0) const
    {
        const std::string_view value = field(code);
        return value.empty() ? fallback : integer(value);
    }

    double number(int code, double fallback = 0) const
    {
        const std::string_view value = field(code);
        return value.empty() ? fallback : gks::drawingNumber(value);
    }

    DrawingPoint point(int code) const
    {
        return {gks::drawingNumber(field(code)), gks::drawingNumber(field(code + 10))};
    }
};

Record nextRecord(const Group *&group, const Group *end)
{
    if (group == end || group->code != 0)
    {
        throw invalid;
    }
    const Group *first = group++;
    while (group != end && group->code != 0)
    {
        ++group;
    }
    return {first->value, first + 1, group};
}

std::string key(std::string_view name)
{
    std::string lower(name);
    for (char &letter : lower)
    {
        if ('A' <= letter && letter <= 'Z')
        {
            letter = static_cast<char>(letter + ('a' - 'A'));
        }
    }
    return lower;
}

struct Layer
{
    int color = 7;
    int trueColor = -1;
    bool visible = true;
};

struct Block
{
    DrawingPoint origin;
    std::vector<Record> records;
};

std::optional<Gcobundl> drawingColor(int index, int trueColor)
{
    if (trueColor != -1)
    {
        if (trueColor < 0 || trueColor > 0xffffff)
        {
            throw invalid;
        }
        return Gcobundl{((trueColor >> 16) & 255) / 255.0f,
            ((trueColor >> 8) & 255) / 255.0f, (trueColor & 255) / 255.0f};
    }
    if (index == 7)
    {
        return std::nullopt; // The foreground color contrasts with the workstation background.
    }
    constexpr Gcobundl basic[]{{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0},
        {0, 1, 1}, {0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0.5f, 0.5f, 0.5f}, {0.75f, 0.75f, 0.75f}};
    if (index >= 1 && index < 10)
    {
        return basic[index];
    }
    if (index >= 250 && index <= 255)
    {
        const Gfloat intensity = (index - 249) / 6.0f;
        return Gcobundl{intensity, intensity, intensity};
    }
    if (index < 10 || index > 249)
    {
        throw invalid;
    }
    constexpr Gfloat values[]{1, 0.65f, 0.5f, 0.3f, 0.15f};
    const int hue = (index - 10) / 10;
    const Gfloat fraction = (hue % 4) / 4.0f;
    const Gfloat high = values[(index % 10) / 2];
    const Gfloat low = index % 2 ? high * 0.5f : 0;
    const Gfloat rise = low + (high - low) * fraction;
    const Gfloat fall = high - (high - low) * fraction;
    const Gcobundl sectors[]{{high, rise, low}, {fall, high, low}, {low, high, rise},
        {low, fall, high}, {rise, low, high}, {high, low, fall}};
    return sectors[hue / 4];
}

struct Vertex
{
    DrawingPoint point;
    double bulge = 0;
};

std::vector<Vertex> lightweightVertices(const Record &record)
{
    std::vector<Vertex> vertices;
    const Group *group = record.first;
    while (group != record.last)
    {
        if (group->code != 10)
        {
            ++group;
            continue;
        }
        const Group *first = group++;
        while (group != record.last && group->code != 10)
        {
            ++group;
        }
        const Record vertex{"", first, group};
        vertices.push_back({vertex.point(10), vertex.number(42)});
    }
    if (record.whole(90, -1) != static_cast<int>(vertices.size()))
    {
        throw invalid;
    }
    return vertices;
}

std::vector<Vertex> legacyVertices(const std::vector<Record> &records, std::size_t &index, bool visible)
{
    std::vector<Vertex> vertices;
    while (++index < records.size())
    {
        const Record &vertex = records[index];
        if (vertex.name == "SEQEND")
        {
            return vertices;
        }
        if (vertex.name != "VERTEX")
        {
            break;
        }
        if (visible)
        {
            if (vertex.whole(70) != 0)
            {
                throw unsupported;
            }
            vertices.push_back({vertex.point(10), vertex.number(42)});
        }
    }
    throw invalid;
}

void appendArc(std::vector<DrawingPoint> &points, DrawingPoint center,
    double radius, double start, double sweep)
{
    const int steps = std::max(1, static_cast<int>(std::ceil(std::abs(sweep) * 90 / pi)));
    for (int i = 1; i <= steps; ++i)
    {
        const double angle = start + sweep * i / steps;
        points.push_back({center.x + radius * std::cos(angle), center.y + radius * std::sin(angle)});
    }
    if (points.size() > maxPoints)
    {
        throw GERROR_GKS_STORAGE_OVERFLOW;
    }
}

void appendBulge(std::vector<DrawingPoint> &points, const Vertex &first, DrawingPoint last)
{
    const double dx = last.x - first.point.x;
    const double dy = last.y - first.point.y;
    if (std::abs(first.bulge) < 1e-12 || (dx == 0 && dy == 0))
    {
        points.push_back(last);
        return;
    }
    const double offset = (1 / first.bulge - first.bulge) / 4;
    const DrawingPoint center{first.point.x + dx / 2 - offset * dy,
        first.point.y + dy / 2 + offset * dx};
    const double start = std::atan2(first.point.y - center.y, first.point.x - center.x);
    appendArc(points, center, std::hypot(dx, dy) * std::hypot(0.5, offset), start, 4 * std::atan(first.bulge));
    points.back() = last;
}

std::vector<DrawingPoint> polyline(const std::vector<Vertex> &vertices, bool closed)
{
    if (vertices.size() < 2)
    {
        throw invalid;
    }
    std::vector<DrawingPoint> points{vertices.front().point};
    for (std::size_t i = 1; i < vertices.size(); ++i)
    {
        appendBulge(points, vertices[i - 1], vertices[i].point);
    }
    if (closed)
    {
        appendBulge(points, vertices.back(), vertices.front().point);
    }
    return points;
}

std::vector<DrawingPoint> circleOrArc(const Record &record)
{
    const DrawingPoint center = record.point(10);
    const double radius = gks::drawingNumber(record.field(40));
    if (radius <= 0)
    {
        throw invalid;
    }
    const bool circle = record.name == "CIRCLE";
    const double start = circle ? 0 : std::fmod(gks::drawingNumber(record.field(50)), 360) * pi / 180;
    const double end = circle ? 0 : std::fmod(gks::drawingNumber(record.field(51)), 360) * pi / 180;
    const double sweep = end <= start ? end - start + 2 * pi : end - start;
    std::vector<DrawingPoint> points{{center.x + radius * std::cos(start), center.y + radius * std::sin(start)}};
    appendArc(points, center, radius, start, sweep);
    if (circle)
    {
        points.back() = points.front();
    }
    return points;
}

struct Stroke
{
    std::vector<DrawingPoint> points;
    std::optional<Gcobundl> color;
};

struct Placement
{
    DrawingTransform transform;
    std::string layer = "0";
    std::optional<Gcobundl> color;
};

class DxfDrawing
{
public:
    explicit DxfDrawing(const std::vector<Group> &groups)
    {
        if (groups.empty())
        {
            throw invalid;
        }
        const Group *cursor = groups.data();
        const Group *end = cursor + groups.size();
        while (cursor != end)
        {
            const Record section = nextRecord(cursor, end);
            if (section.name == "EOF" && cursor == end && hasEntities)
            {
                return;
            }
            if (section.name != "SECTION")
            {
                throw invalid;
            }
            readSection(section, cursor, end);
        }
        throw invalid;
    }

    gks::DrawingItems render(std::optional<double> scale, std::optional<double> units)
    {
        emit(entities, {}, 0);
        if (strokes.empty())
        {
            return {};
        }
        const double width = maximum.x - minimum.x;
        const double height = maximum.y - minimum.y;
        const double span = std::max(width, height);
        if (!std::isfinite(span))
        {
            throw invalid;
        }
        const double divisor = span > 0 ? span : 1;
        gks::DrawingItems items;
        if (scale && span > 0)
        {
            const double meters = units ? *units : metersPerUnit();
            const double side = meters * *scale * span;
            if (!std::isfinite(side) || side <= 0)
            {
                throw invalid;
            }
            std::ostringstream data = gks::metafilePayload();
            data << side << ' ' << width / divisor << ' ' << height / divisor;
            items.push_back({gks::MetafileItem::PhysicalViewport, data.str()});
        }
        for (const Stroke &stroke : strokes)
        {
            gks::RetainedPolyline line{{}, GLN_SOLID, stroke.color ? 0 : 1, 1, {}};
            line.points.reserve(stroke.points.size());
            for (DrawingPoint point : stroke.points)
            {
                line.points.push_back({static_cast<Gfloat>((point.x - minimum.x) / divisor),
                    static_cast<Gfloat>((point.y - minimum.y) / divisor)});
            }
            items.push_back(gks::encodeMetafilePrimitive(line, {}, {}, 0,
                stroke.color ? std::vector<Gcobundl>{*stroke.color} : std::vector<Gcobundl>{}));
        }
        return items;
    }

private:
    void readSection(const Record &section, const Group *&cursor, const Group *end)
    {
        const std::string_view name = section.field(2);
        if (name == "HEADER")
        {
            const Group *header = section.first;
            while (header != section.last)
            {
                if (header->code == 9 && header->value == "$INSUNITS")
                {
                    ++header;
                    if (header == section.last || header->code != 70)
                    {
                        throw invalid;
                    }
                    drawingUnits = integer(header->value);
                }
                else
                {
                    ++header;
                }
            }
        }
        std::vector<Record> *block = nullptr;
        while (cursor != end)
        {
            const Record record = nextRecord(cursor, end);
            if (record.name == "ENDSEC" && !block)
            {
                hasEntities = hasEntities || name == "ENTITIES";
                return;
            }
            if (name == "ENTITIES")
            {
                entities.push_back(record);
            }
            else if (name == "TABLES" && record.name == "LAYER")
            {
                const int indexed = record.whole(62, 7);
                layers[key(record.field(2))] = {indexed, record.whole(420, -1),
                    indexed > 0 && (record.whole(70) & 1) == 0};
            }
            else if (name == "BLOCKS")
            {
                readBlock(record, block);
            }
        }
        throw invalid;
    }

    void readBlock(const Record &record, std::vector<Record> *&block)
    {
        if (record.name == "BLOCK" && !block && !record.field(2).empty())
        {
            const auto [entry, inserted] = blocks.emplace(key(record.field(2)), Block{record.point(10), {}});
            if (!inserted)
            {
                throw invalid;
            }
            block = &entry->second.records;
        }
        else if (record.name == "ENDBLK" && block)
        {
            block = nullptr;
        }
        else if (block && record.name != "BLOCK")
        {
            block->push_back(record);
        }
        else
        {
            throw invalid;
        }
    }

    void insert(const Record &record, const Placement &placement, unsigned depth)
    {
        const auto block = blocks.find(key(record.field(2)));
        if (block == blocks.end())
        {
            throw invalid;
        }
        const int columns = record.whole(70, 1);
        const int rows = record.whole(71, 1);
        const double sx = record.number(41, 1);
        const double sy = record.number(42, 1);
        if (columns <= 0 || rows <= 0 || sx == 0 || sy == 0)
        {
            throw invalid;
        }
        const double theta = std::fmod(record.number(50), 360) * pi / 180;
        const double co = std::cos(theta);
        const double si = std::sin(theta);
        const DrawingPoint at = record.point(10);
        const DrawingPoint base = block->second.origin;
        const double dx = record.number(44);
        const double dy = record.number(45);
        for (int row = 0; row < rows; ++row)
        {
            for (int column = 0; column < columns; ++column)
            {
                if (++instances > maxPoints)
                {
                    throw GERROR_GKS_STORAGE_OVERFLOW;
                }
                const double x = column * dx - sx * base.x;
                const double y = row * dy - sy * base.y;
                const DrawingTransform local{co * sx, si * sx, -si * sy, co * sy,
                    at.x + co * x - si * y, at.y + si * x + co * y};
                emit(block->second.records, {local.then(placement.transform), placement.layer, placement.color},
                    depth + 1);
            }
        }
    }

    void emit(const std::vector<Record> &records, const Placement &parent, unsigned depth)
    {
        if (depth > 32)
        {
            throw invalid;
        }
        for (std::size_t i = 0; i < records.size(); ++i)
        {
            const Record &record = records[i];
            std::string layer = key(record.field(8));
            if (layer.empty() || layer == "0")
            {
                layer = parent.layer;
            }
            const auto entry = layers.find(layer);
            const Layer style = entry == layers.end() ? Layer{} : entry->second;
            const int indexed = record.whole(62, 256);
            const bool visible = style.visible && indexed >= 0 && record.whole(60) == 0
                && record.whole(67) == 0;
            if (visible && (record.number(210) != 0 || record.number(220) != 0 || record.number(230, 1) != 1))
            {
                throw unsupported;
            }
            std::vector<DrawingPoint> points = geometry(records, i, visible);
            if (!visible)
            {
                continue;
            }
            const int rgb = record.whole(420, -1);
            const std::optional<Gcobundl> color = indexed == 0 && rgb == -1 ? parent.color
                : indexed == 256 && rgb == -1 ? drawingColor(style.color, style.trueColor)
                : drawingColor(indexed, rgb);
            if (record.name == "INSERT")
            {
                insert(record, {parent.transform, std::move(layer), color}, depth);
            }
            else
            {
                addStroke(std::move(points), parent.transform, color);
            }
        }
    }

    static std::vector<DrawingPoint> geometry(const std::vector<Record> &records,
        std::size_t &index, bool visible)
    {
        const Record &record = records[index];
        if (record.name == "POLYLINE")
        {
            const std::vector<Vertex> vertices = legacyVertices(records, index, visible);
            if (!visible)
            {
                return {};
            }
            if (record.whole(70) & 126)
            {
                throw unsupported;
            }
            return polyline(vertices, (record.whole(70) & 1) != 0);
        }
        if (!visible || record.name == "INSERT")
        {
            return {};
        }
        if (record.name == "LINE")
        {
            if (record.number(30) != record.number(31))
            {
                throw unsupported;
            }
            return {record.point(10), record.point(11)};
        }
        if (record.name == "CIRCLE" || record.name == "ARC")
        {
            return circleOrArc(record);
        }
        if (record.name == "LWPOLYLINE")
        {
            return polyline(lightweightVertices(record), (record.whole(70) & 1) != 0);
        }
        throw unsupported;
    }

    void addStroke(std::vector<DrawingPoint> points, const DrawingTransform &transform,
        const std::optional<Gcobundl> &color)
    {
        if (points.size() > maxPoints - pointCount)
        {
            throw GERROR_GKS_STORAGE_OVERFLOW;
        }
        pointCount += points.size();
        for (DrawingPoint &point : points)
        {
            point = transform.map(point);
            if (!std::isfinite(point.x) || !std::isfinite(point.y))
            {
                throw invalid;
            }
            if (!hasBounds)
            {
                minimum = maximum = point;
                hasBounds = true;
            }
            minimum = {std::min(minimum.x, point.x), std::min(minimum.y, point.y)};
            maximum = {std::max(maximum.x, point.x), std::max(maximum.y, point.y)};
        }
        strokes.push_back({std::move(points), color});
    }

    double metersPerUnit() const
    {
        constexpr double factors[]{0, .0254, .3048, 1609.344, .001, .01, 1, 1000, 2.54e-8,
            2.54e-5, .9144, 1e-10, 1e-9, 1e-6, .1, 10, 100, 1e9, 149597870700.0,
            9.4607304725808e15, 3.08567758149137e16, 1200.0 / 3937, 100.0 / 3937,
            3600.0 / 3937, 6336000.0 / 3937};
        return drawingUnits > 0 && drawingUnits < static_cast<int>(std::size(factors))
            ? factors[drawingUnits] : 0;
    }

    std::map<std::string, Layer> layers;
    std::map<std::string, Block> blocks;
    std::vector<Record> entities;
    std::vector<Stroke> strokes;
    DrawingPoint minimum;
    DrawingPoint maximum;
    std::size_t pointCount = 0;
    std::size_t instances = 0;
    int drawingUnits = 0;
    bool hasEntities = false;
    bool hasBounds = false;
};

double parseUnits(std::string_view name)
{
    constexpr std::pair<std::string_view, double> units[]{
        {"mm", .001}, {"cm", .01}, {"m", 1}, {"in", .0254}, {"ft", .3048}};
    for (const auto &[unit, multiplier] : units)
    {
        if (name == unit)
        {
            return multiplier;
        }
    }
    throw invalid;
}
}

std::unique_ptr<gks::Workstation> gks::openDxfInput(const Gconn *connection)
{
    if (!connection)
    {
        return nullptr;
    }
    std::string_view path(connection);
    std::optional<double> units;
    std::optional<double> scale;
    try
    {
        while (path.substr(0, 6) == "scale=" || path.substr(0, 6) == "units=")
        {
            const bool setScale = path.front() == 's';
            const std::size_t delimiter = path.find(':');
            if (delimiter == path.npos || (setScale ? scale.has_value() : units.has_value()))
            {
                return nullptr;
            }
            const std::string_view setting = path.substr(6, delimiter - 6);
            if (setScale)
            {
                scale = drawingNumber(setting);
                if (*scale <= 0)
                {
                    return nullptr;
                }
            }
            else
            {
                units = parseUnits(setting);
            }
            path.remove_prefix(delimiter + 1);
        }
    }
    catch (GError)
    {
        return nullptr;
    }
    // path is a suffix of the original, null-terminated connection string.
    return openDrawingInput(path.data(), [scale, units](std::string_view contents) {
        const std::vector<Group> groups = readGroups(contents);
        return DxfDrawing(groups).render(scale, units);
    });
}
