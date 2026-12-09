#include <gks/metafile.h>

#include <gks/gdp.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <new>
#include <cstdio>
#include <cstring>
#include <iomanip>
#include <limits>
#include <locale>
#include <utility>

std::ostringstream gks::metafilePayload()
{
    std::ostringstream payload;
    payload.imbue(std::locale::classic());
    payload << std::setprecision(std::numeric_limits<Gfloat>::max_digits10);
    return payload;
}

namespace
{
using gks::MetafileItem;

void writePoint(std::ostringstream &payload, const Gpoint &point)
{
    payload << point.x << ' ' << point.y << ' ';
}

void writeClip(std::ostringstream &payload, const std::optional<Glimit> &clip)
{
    payload << (clip ? 1 : 0) << ' ';
    if (clip)
    {
        payload << clip->xmin << ' ' << clip->xmax << ' '
            << clip->ymin << ' ' << clip->ymax << ' ';
    }
}

void writePoints(std::ostringstream &payload, const std::vector<Gpoint> &points)
{
    payload << points.size() << ' ';
    for (const Gpoint &point : points)
    {
        writePoint(payload, point);
    }
}

MetafileItem writePrimitive(std::ostringstream &payload, const gks::RetainedPolyline &line)
{
    payload << line.lineType << ' ' << line.widthScale << ' ' << line.colorIndex << ' ';
    writeClip(payload, line.clip);
    writePoints(payload, line.points);
    return MetafileItem::Polyline;
}

MetafileItem writePrimitive(std::ostringstream &payload, const gks::RetainedPolymarker &markers)
{
    payload << markers.type << ' ' << markers.size << ' ' << markers.colorIndex << ' ';
    writeClip(payload, markers.clip);
    writePoints(payload, markers.centers);
    return MetafileItem::Polymarker;
}

MetafileItem writePrimitive(std::ostringstream &payload, const gks::Text &text)
{
    writePoint(payload, text.anchor);
    writePoint(payload, text.base);
    writePoint(payload, text.up);
    payload << text.font.font << ' ' << text.font.prec << ' ' << text.colorIndex
        << ' ' << text.expansion << ' ' << text.spacing << ' ' << text.path
        << ' ' << text.alignment.hor << ' ' << text.alignment.ver << ' ';
    writeClip(payload, text.clip);
    payload << std::quoted(text.string);
    return MetafileItem::Text;
}

MetafileItem writePrimitive(std::ostringstream &payload, const gks::FillArea &area)
{
    payload << area.interior << ' ' << area.styleIndex << ' ' << area.colorIndex << ' ';
    writePoint(payload, area.patternWidth);
    writePoint(payload, area.patternHeight);
    writePoint(payload, area.patternReference);
    writeClip(payload, area.clip);
    writePoints(payload, area.points);
    if (area.indexedPattern)
    {
        const gks::IndexedPattern &pattern = *area.indexedPattern;
        payload << pattern.dimensions.x_dim << ' ' << pattern.dimensions.y_dim << ' ';
        for (Gint color : pattern.colors)
        {
            payload << color << ' ';
        }
    }
    else
    {
        payload << "0 0";
    }
    if (area.curve && area.curve->identifier == GGDP_RING)
    {
        payload << " R ";
        writePoint(payload, area.curve->center);
        writePoint(payload, area.curve->axisX);
        writePoint(payload, area.curve->axisY);
        payload << std::setprecision(std::numeric_limits<double>::max_digits10)
            << area.curve->innerRadiusRatio;
    }
    return MetafileItem::Fill;
}

MetafileItem writePrimitive(std::ostringstream &payload, const gks::CellArray &array)
{
    writePoint(payload, array.rectangle.ul);
    writePoint(payload, array.rectangle.lr);
    writeClip(payload, array.clip);
    payload << array.dimensions.x_dim << ' ' << array.dimensions.y_dim << ' ';
    for (Guint row = 0; row < array.dimensions.y_dim; ++row)
    {
        for (Guint column = 0; column < array.dimensions.x_dim; ++column)
        {
            payload << array.colorAt(column, row) << ' ';
        }
    }
    return MetafileItem::CellArray;
}

constexpr Gasf Gasfs::* aspectFields[]{
    &Gasfs::ln_type, &Gasfs::ln_width, &Gasfs::ln_color,
    &Gasfs::mk_type, &Gasfs::mk_size, &Gasfs::mk_color,
    &Gasfs::tx_fp, &Gasfs::tx_exp, &Gasfs::tx_space, &Gasfs::tx_color,
    &Gasfs::fl_inter, &Gasfs::fl_style, &Gasfs::fl_color
};

constexpr char header[] = "GKSM GKS 1\n";
using File = std::unique_ptr<std::FILE, decltype(&std::fclose)>;

class MetafileWorkstation : public gks::Workstation
{
public:
    MetafileWorkstation(File file, bool output) : file(std::move(file)), output(output) {}

    GError inspectMetafileItem(Ggksmit &item) override
    {
        if (output)
        {
            return GERROR_WS_NOT_MI;
        }
        if (readFailure != GERROR_NONE)
        {
            return readFailure;
        }
        if (!current)
        {
            const GError status = readHeader();
            if (status != GERROR_NONE)
            {
                return status;
            }
        }
        item = *current;
        return GERROR_NONE;
    }

    GError readMetafileItem(Gint length, Gchar *data) override
    {
        Ggksmit item{};
        if (const GError status = inspectMetafileItem(item))
        {
            return status;
        }
        const Gint preserved = std::min(length, item.length);
        std::vector<Gchar> prefix;
        try
        {
            prefix.resize(preserved);
        }
        catch (const std::bad_alloc &)
        {
            return GERROR_GKS_STORAGE_OVERFLOW;
        }
        if (preserved > 0 && !readExact(prefix.data(), preserved))
        {
            return recordTruncation();
        }
        std::array<Gchar, 4096> discard{};
        for (Gint remaining = item.length - preserved; remaining > 0;)
        {
            const Gint count = std::min(remaining, static_cast<Gint>(discard.size()));
            if (!readExact(discard.data(), count))
            {
                return recordTruncation();
            }
            remaining -= count;
        }
        if (std::fgetc(file.get()) != '\n')
        {
            return recordTruncation();
        }
        if (!prefix.empty())
        {
            std::copy(prefix.begin(), prefix.end(), data);
        }
        current.reset();
        if (item.type == static_cast<Gint>(MetafileItem::End))
        {
            readFailure = GERROR_NO_MORE_ITEMS;
        }
        return GERROR_NONE;
    }

    bool writeMetafileItem(Gint type, std::string_view data) override
    {
        if (!output || failed || data.size() > static_cast<std::size_t>(std::numeric_limits<Gint>::max()))
        {
            return false;
        }
        failed = std::fprintf(file.get(), "%d %d\n", type, static_cast<Gint>(data.size())) < 0
            || (!data.empty() && std::fwrite(data.data(), 1, data.size(), file.get()) != data.size())
            || std::fputc('\n', file.get()) == EOF;
        return !failed;
    }

    void setColor(Gint index, const Gcobundl &color) override
    {
        gks::writeMetafileValues(*this, MetafileItem::Color, index, color.red, color.green, color.blue);
    }

    bool message(const Gchar *text) override
    {
        return writeMetafileItem(static_cast<Gint>(MetafileItem::Message), text);
    }

    bool clear(Gclrflag flag) override
    {
        return gks::writeMetafileValues(*this, MetafileItem::Clear, flag);
    }

    bool update() override
    {
        return !failed && std::fflush(file.get()) == 0;
    }

    bool close() override
    {
        const bool complete = !output || writeMetafileItem(static_cast<Gint>(MetafileItem::End), {});
        return std::fclose(file.release()) == 0 && complete;
    }

private:
    bool readExact(Gchar *target, Gint length)
    {
        const std::size_t count = length;
        return std::fread(target, 1, count, file.get()) == count;
    }

    GError recordTruncation()
    {
        readFailure = std::ferror(file.get()) ? GERROR_IO_ERROR_WHILE_READING_WS : GERROR_INVALID_ITEM;
        return readFailure;
    }

    GError readHeader()
    {
        std::array<char, 64> line{};
        if (!std::fgets(line.data(), static_cast<int>(line.size()), file.get()))
        {
            return std::ferror(file.get()) ? recordTruncation() : GERROR_NO_MORE_ITEMS;
        }
        const std::string_view entry(line.data());
        if (entry.empty() || entry.back() != '\n')
        {
            return recordTruncation();
        }
        const char *const end = entry.data() + entry.size() - 1;
        Ggksmit item{};
        const std::from_chars_result type = std::from_chars(entry.data(), end, item.type);
        if (type.ec != std::errc{} || type.ptr == end || *type.ptr != ' ' || item.type < 0)
        {
            return recordTruncation();
        }
        const std::from_chars_result length = std::from_chars(type.ptr + 1, end, item.length);
        if (length.ec != std::errc{} || length.ptr != end || item.length < 0
            || (item.type == static_cast<Gint>(MetafileItem::End) && item.length != 0))
        {
            return recordTruncation();
        }
        current = item;
        return GERROR_NONE;
    }

    File file;
    bool output;
    bool failed = false;
    std::optional<Ggksmit> current;
    GError readFailure = GERROR_NONE;
};

std::unique_ptr<gks::Workstation> openMetafile(const Gconn *connection, bool output)
{
    if (!connection || !*connection)
    {
        return {};
    }
    File file(std::fopen(connection, output ? "wb" : "rb"), std::fclose);
    if (!file)
    {
        return {};
    }

    constexpr std::size_t length = sizeof(header) - 1;
    if (output)
    {
        if (std::fwrite(header, 1, length, file.get()) != length || std::fflush(file.get()) != 0)
        {
            return {};
        }
    }
    else
    {
        std::array<char, length> actual{};
        if (std::fread(actual.data(), 1, length, file.get()) != length
            || std::memcmp(actual.data(), header, length) != 0)
        {
            return {};
        }
    }
    return std::make_unique<MetafileWorkstation>(std::move(file), output);
}
} // namespace

namespace
{
bool readPoint(std::istream &input, Gpoint &point)
{
    return (input >> point.x >> point.y) && std::isfinite(point.x) && std::isfinite(point.y);
}

bool readClip(std::istream &input, std::optional<Glimit> &clip)
{
    int enabled = 0;
    if (!(input >> enabled) || (enabled != 0 && enabled != 1))
    {
        return false;
    }
    if (!enabled)
    {
        return true;
    }
    Glimit limits{};
    if (!(input >> limits.xmin >> limits.xmax >> limits.ymin >> limits.ymax)
        || !(limits.xmin < limits.xmax && limits.ymin < limits.ymax))
    {
        return false;
    }
    clip = limits;
    return true;
}

bool readPoints(std::istream &input, std::size_t limit, std::size_t minimum,
    std::vector<Gpoint> &points)
{
    std::size_t count = 0;
    if (!(input >> count) || count < minimum || count > limit || count > points.max_size())
    {
        return false;
    }
    points.resize(count);
    return std::all_of(points.begin(), points.end(),
        [&](Gpoint &point) { return readPoint(input, point); });
}

bool readColors(std::istream &input, std::size_t limit, Gidim dims, std::vector<Gint> &colors)
{
    const std::size_t width = dims.x_dim;
    const std::size_t height = dims.y_dim;
    if (!width || !height || height > std::min(limit, colors.max_size()) / width)
    {
        return false;
    }
    colors.resize(width * height);
    return std::all_of(colors.begin(), colors.end(),
        [&](Gint &color) { return (input >> color) && color >= 0; });
}

bool readPrimitive(std::istream &input, std::size_t limit, gks::RetainedPolyline &line)
{
    return (input >> line.lineType >> line.widthScale >> line.colorIndex)
        && line.lineType != 0 && std::isfinite(line.widthScale) && line.widthScale >= 0
        && line.colorIndex >= 0 && readClip(input, line.clip)
        && readPoints(input, limit, 2, line.points);
}

bool readPrimitive(std::istream &input, std::size_t limit, gks::RetainedPolymarker &markers)
{
    return (input >> markers.type >> markers.size >> markers.colorIndex)
        && markers.type != 0 && std::isfinite(markers.size) && markers.size >= 0
        && markers.colorIndex >= 0 && readClip(input, markers.clip)
        && readPoints(input, limit, 1, markers.centers);
}

bool readPrimitive(std::istream &input, std::size_t, gks::Text &text)
{
    Gint precision = 0, path = 0, horizontal = 0, vertical = 0;
    if (!readPoint(input, text.anchor) || !readPoint(input, text.base) || !readPoint(input, text.up)
        || !(input >> text.font.font >> precision >> text.colorIndex >> text.expansion
            >> text.spacing >> path >> horizontal >> vertical)
        || text.font.font == 0 || precision < GP_STRING || precision > GP_STROKE
        || text.colorIndex < 0 || !(text.expansion > 0) || !std::isfinite(text.expansion)
        || !std::isfinite(text.spacing) || path < GTP_RIGHT || path > GTP_DOWN
        || horizontal < GAH_NORMAL || horizontal > GAH_RIGHT
        || vertical < GAV_NORMAL || vertical > GAV_BOTTOM || !readClip(input, text.clip))
    {
        return false;
    }
    text.font.prec = static_cast<Gtxprec>(precision);
    text.path = static_cast<Gtxpath>(path);
    text.alignment = {static_cast<Gtxhor>(horizontal), static_cast<Gtxver>(vertical)};
    input >> std::ws;
    return input.peek() == '"' && (input >> std::quoted(text.string)) && !text.string.empty()
        && text.string.find('\0') == std::string::npos;
}

bool readRingGeometry(std::istream &input, gks::FillArea &area)
{
    input >> std::ws;
    if (input.peek() != 'R')
    {
        return true;
    }
    input.get();
    gks::GdpPath ring{GGDP_RING};
    if (!readPoint(input, ring.center) || !readPoint(input, ring.axisX)
        || !readPoint(input, ring.axisY) || !(input >> ring.innerRadiusRatio)
        || !(ring.innerRadiusRatio > 0 && ring.innerRadiusRatio < 1))
    {
        return false;
    }
    ring.start = {ring.center.x + ring.axisX.x, ring.center.y + ring.axisX.y};
    ring.through = {ring.center.x - ring.axisX.x, ring.center.y - ring.axisX.y};
    ring.end = ring.start;
    ring.throughAngle = std::acos(-1.0);
    ring.sweep = 2 * ring.throughAngle;
    const double areaScale = static_cast<double>(ring.axisX.x) * ring.axisY.y
        - static_cast<double>(ring.axisX.y) * ring.axisY.x;
    if (!areaScale || !gks::finiteGdp(ring))
    {
        return false;
    }
    area.curve = std::make_shared<const gks::GdpPath>(std::move(ring));
    return true;
}

bool readPrimitive(std::istream &input, std::size_t limit, gks::FillArea &area)
{
    Gint interior = 0;
    if (!(input >> interior >> area.styleIndex >> area.colorIndex)
        || interior < GHOLLOW || interior > GHATCH || area.styleIndex == 0 || area.colorIndex < 0
        || !readPoint(input, area.patternWidth) || !readPoint(input, area.patternHeight)
        || !readPoint(input, area.patternReference) || !readClip(input, area.clip)
        || !readPoints(input, limit, 3, area.points))
    {
        return false;
    }
    area.interior = static_cast<Gflinter>(interior);
    Gidim dims{};
    if (!(input >> dims.x_dim >> dims.y_dim))
    {
        return false;
    }
    if (dims.x_dim || dims.y_dim)
    {
        gks::IndexedPattern pattern{dims, {}};
        if (area.interior != GPATTERN || !readColors(input, limit, dims, pattern.colors))
        {
            return false;
        }
        area.indexedPattern = std::make_shared<gks::IndexedPattern>(std::move(pattern));
    }
    return readRingGeometry(input, area);
}

bool readPrimitive(std::istream &input, std::size_t limit, gks::CellArray &array)
{
    if (!readPoint(input, array.rectangle.ul) || !readPoint(input, array.rectangle.lr)
        || !readClip(input, array.clip) || !(input >> array.dimensions.x_dim >> array.dimensions.y_dim))
    {
        return false;
    }
    array.rowStride = array.dimensions.x_dim;
    return readColors(input, limit, array.dimensions, array.colors);
}

template<typename Primitive>
std::optional<gks::RetainedPrimitive> readTypedPrimitive(std::istream &input, std::size_t limit)
{
    Primitive primitive{};
    if (!readPrimitive(input, limit, primitive) || !gks::metafileAtEnd(input))
    {
        return std::nullopt;
    }
    return gks::RetainedPrimitive(std::move(primitive));
}
} // namespace

bool gks::metafileAtEnd(std::istream &input)
{
    input >> std::ws;
    return input.eof();
}

gks::MetafileItemData gks::encodeMetafilePrimitive(const RetainedPrimitive &primitive,
    const std::optional<PrimitiveBinding> &binding,
    const std::optional<PrimitiveTransform> &placement, Gint pickIdentifier,
    const std::vector<Gcobundl> &colors)
{
    std::ostringstream payload = metafilePayload();
    if (pickIdentifier != 0)
    {
        payload << "I " << pickIdentifier << ' ';
    }
    if (placement)
    {
        payload << "T ";
        for (const Gfloat (&row)[3] : placement->matrix)
        {
            for (Gfloat value : row)
            {
                payload << value << ' ';
            }
        }
    }
    if (binding)
    {
        payload << "B " << binding->index << ' ';
        for (Gasf Gasfs::*field : aspectFields)
        {
            payload << binding->aspects.*field << ' ';
        }
    }
    if (!colors.empty())
    {
        payload << "C " << colors.size() << ' ';
        for (const Gcobundl &color : colors)
        {
            payload << color.red << ' ' << color.green << ' ' << color.blue << ' ';
        }
    }
    const RetainedPolyline *line = std::get_if<RetainedPolyline>(&primitive);
    const RetainedPolymarker *markers = std::get_if<RetainedPolymarker>(&primitive);
    if ((line && line->widthInNdc) || (markers && markers->sizeInNdc))
    {
        payload << "S ";
    }
    const MetafileItem type = std::visit([&](const auto &value) {
        return writePrimitive(payload, value);
    }, primitive);
    return {type, payload.str()};
}

bool gks::writeMetafilePrimitive(Workstation &workstation, const RetainedPrimitive &primitive,
    const std::optional<PrimitiveBinding> &binding,
    const std::optional<PrimitiveTransform> &placement, Gint pickIdentifier)
{
    const MetafileItemData item = encodeMetafilePrimitive(primitive, binding, placement, pickIdentifier);
    return workstation.writeMetafileItem(static_cast<Gint>(item.type), item.payload);
}

std::optional<gks::IndexedPattern> gks::readMetafilePattern(std::istream &input, std::size_t limit)
{
    IndexedPattern pattern{};
    if (!(input >> pattern.dimensions.x_dim >> pattern.dimensions.y_dim)
        || !readColors(input, limit, pattern.dimensions, pattern.colors)
        || !metafileAtEnd(input))
    {
        return std::nullopt;
    }
    return pattern;
}

namespace
{
std::optional<gks::RetainedPrimitive> readMetafilePrimitive(
    MetafileItem type, std::istream &input, std::size_t limit)
{
    switch (type)
    {
    case MetafileItem::Polyline: return readTypedPrimitive<gks::RetainedPolyline>(input, limit);
    case MetafileItem::Polymarker: return readTypedPrimitive<gks::RetainedPolymarker>(input, limit);
    case MetafileItem::Text: return readTypedPrimitive<gks::Text>(input, limit);
    case MetafileItem::Fill: return readTypedPrimitive<gks::FillArea>(input, limit);
    case MetafileItem::CellArray: return readTypedPrimitive<gks::CellArray>(input, limit);
    default: return std::nullopt;
    }
}
} // namespace

std::optional<gks::MetafilePrimitive> gks::decodeMetafilePrimitive(
    MetafileItem type, std::string_view data)
{
    std::istringstream input{std::string(data)};
    input.imbue(std::locale::classic());
    Gint pickIdentifier = 0;
    if (input.peek() == 'I')
    {
        input.get();
        if (!(input >> pickIdentifier) || pickIdentifier < 0)
        {
            return std::nullopt;
        }
        input >> std::ws;
    }
    std::optional<PrimitiveTransform> placement;
    if (input.peek() == 'T')
    {
        input.get();
        placement.emplace();
        for (Gfloat (&row)[3] : placement->matrix)
        {
            for (Gfloat &value : row)
            {
                if (!(input >> value) || !std::isfinite(value))
                {
                    return std::nullopt;
                }
            }
        }
        input >> std::ws;
    }
    std::optional<PrimitiveBinding> binding;
    if (input.peek() == 'B')
    {
        input.get();
        binding.emplace();
        if (type == MetafileItem::CellArray || !(input >> binding->index) || binding->index < 1)
        {
            return std::nullopt;
        }
        for (Gasf Gasfs::*field : aspectFields)
        {
            int flag = 0;
            if (!(input >> flag) || (flag != GBUNDLED && flag != GINDIVIDUAL))
            {
                return std::nullopt;
            }
            binding->aspects.*field = static_cast<Gasf>(flag);
        }
        input >> std::ws;
    }
    std::vector<Gcobundl> colors;
    if (input.peek() == 'C')
    {
        input.get();
        std::size_t count = 0;
        const auto component = [](Gfloat value) { return value >= 0 && value <= 1; };
        if (binding || !(input >> count) || count == 0 || count > data.size() || count > 65536)
        {
            return std::nullopt;
        }
        colors.resize(count);
        for (Gcobundl &color : colors)
        {
            if (!(input >> color.red >> color.green >> color.blue)
                || !component(color.red) || !component(color.green) || !component(color.blue))
            {
                return std::nullopt;
            }
        }
    }
    input >> std::ws;
    const bool absoluteSize = input.peek() == 'S';
    if (absoluteSize)
    {
        input.get();
        if (type != MetafileItem::Polyline && type != MetafileItem::Polymarker)
        {
            return std::nullopt;
        }
    }
    std::optional<RetainedPrimitive> primitive = readMetafilePrimitive(type, input, data.size());
    if (!primitive)
    {
        return std::nullopt;
    }
    if (absoluteSize)
    {
        if (RetainedPolyline *line = std::get_if<RetainedPolyline>(&*primitive))
        {
            line->widthInNdc = true;
        }
        else
        {
            std::get<RetainedPolymarker>(*primitive).sizeInNdc = true;
        }
    }
    return MetafilePrimitive{std::move(*primitive), binding, placement, pickIdentifier, std::move(colors)};
}

std::unique_ptr<gks::Workstation> gks::openMetafileInput(const Gconn *connection)
{
    return openMetafile(connection, false);
}

std::unique_ptr<gks::Workstation> gks::openMetafileOutput(const Gconn *connection)
{
    return openMetafile(connection, true);
}
