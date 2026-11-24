#include <gks/metafile.h>

#include <array>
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
constexpr char header[] = "GKSM GKS 1\n";
using File = std::unique_ptr<std::FILE, decltype(&std::fclose)>;

class MetafileWorkstation : public gks::Workstation
{
public:
    MetafileWorkstation(File file, bool output) : file(std::move(file)), output(output) {}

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

    void polyline(const std::vector<Gpoint> &points, const Gtran &transform,
        Gint type, Gint color, Gfloat width, const Glimit *clip) override
    {
        std::ostringstream payload = gks::metafilePayload();
        payload << type << ' ' << width << ' ' << color << ' ';
        writeClip(payload, clip ? std::optional<Glimit>(*clip) : std::nullopt);
        writePoints(payload, points);
        write(MetafileItem::Polyline, payload);
    }

    bool drawMarker(const Gpoint &point, const Gtran &transform, const Glimit *clip,
        Gint type, Gfloat size, Gint color, Gfloat radius) override
    {
        std::ostringstream payload = gks::metafilePayload();
        payload << type << ' ' << size << ' ' << color << ' ';
        writeClip(payload, clip ? std::optional<Glimit>(*clip) : std::nullopt);
        writePoints(payload, {point});
        write(MetafileItem::Polymarker, payload);
        return true;
    }

    void drawText(const gks::Text &text, const Gtran &transform) override
    {
        std::ostringstream payload = gks::metafilePayload();
        writePoint(payload, text.anchor);
        writePoint(payload, text.base);
        writePoint(payload, text.up);
        payload << text.font.font << ' ' << text.font.prec << ' ' << text.colorIndex
            << ' ' << text.expansion << ' ' << text.spacing << ' ' << text.path
            << ' ' << text.alignment.hor << ' ' << text.alignment.ver << ' ';
        writeClip(payload, text.clip);
        payload << std::quoted(text.string);
        write(MetafileItem::Text, payload);
    }

    void fillArea(const gks::FillArea &area, const Gtran &transform) override
    {
        std::ostringstream payload = gks::metafilePayload();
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
        write(MetafileItem::Fill, payload);
    }

    void cellArray(const gks::CellArray &array, const Gtran &transform) override
    {
        std::ostringstream payload = gks::metafilePayload();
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
        write(MetafileItem::CellArray, payload);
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
    void write(MetafileItem type, const std::ostringstream &payload)
    {
        writeMetafileItem(static_cast<Gint>(type), payload.str());
    }

    File file;
    bool output;
    bool failed = false;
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

std::unique_ptr<gks::Workstation> gks::openMetafileInput(const Gconn *connection)
{
    return openMetafile(connection, false);
}

std::unique_ptr<gks::Workstation> gks::openMetafileOutput(const Gconn *connection)
{
    return openMetafile(connection, true);
}
