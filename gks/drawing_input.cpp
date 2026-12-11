#include <gks/drawing_input.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>

namespace
{
constexpr std::size_t maxDrawingBytes = 16 * 1024 * 1024;

class DrawingInput : public gks::Workstation
{
public:
    DrawingInput(std::ifstream file, gks::DrawingReader reader)
        : file(std::move(file)), reader(std::move(reader))
    {
    }

    GError inspectMetafileItem(Ggksmit &item) override
    {
        if (const GError error = ensureItem())
        {
            return error;
        }
        const gks::MetafileItemData &current = items[next];
        item = {static_cast<Gint>(current.type), static_cast<Gint>(current.payload.size())};
        return GERROR_NONE;
    }

    GError readMetafileItem(Gint length, Gchar *data) override
    {
        if (const GError error = ensureItem())
        {
            return error;
        }
        const std::string &payload = items[next++].payload;
        if (length > 0)
        {
            std::copy_n(payload.data(), std::min(static_cast<std::size_t>(length), payload.size()), data);
        }
        return GERROR_NONE;
    }

private:
    GError ensureItem()
    {
        if (reader)
        {
            parse();
            reader = {};
            file.close();
        }
        return failure != GERROR_NONE ? failure
            : next < items.size() ? GERROR_NONE : GERROR_NO_MORE_ITEMS;
    }

    void parse()
    {
        try
        {
            file.seekg(0, std::ios::end);
            const std::streamoff length = file.tellg();
            if (length < 0)
            {
                throw GERROR_IO_ERROR_WHILE_READING_WS;
            }
            if (static_cast<std::uintmax_t>(length) > maxDrawingBytes)
            {
                throw GERROR_GKS_STORAGE_OVERFLOW;
            }
            file.seekg(0);
            std::string bytes(static_cast<std::size_t>(length), '\0');
            if (!file.read(bytes.data(), length))
            {
                throw GERROR_IO_ERROR_WHILE_READING_WS;
            }
            items = reader(bytes);
            items.push_back({gks::MetafileItem::End, {}});
        }
        catch (GError error)
        {
            failure = error;
        }
        catch (const std::bad_alloc &)
        {
            failure = GERROR_GKS_STORAGE_OVERFLOW;
        }
    }

    std::ifstream file;
    gks::DrawingReader reader;
    gks::DrawingItems items;
    std::size_t next = 0;
    GError failure = GERROR_NONE;
};
}

gks::DrawingPoint gks::DrawingTransform::map(DrawingPoint point) const
{
    return {a * point.x + c * point.y + x, b * point.x + d * point.y + y};
}

gks::DrawingTransform gks::DrawingTransform::then(const DrawingTransform &outer) const
{
    const DrawingPoint first = outer.map({x, y});
    return {outer.a * a + outer.c * b, outer.b * a + outer.d * b,
        outer.a * c + outer.c * d, outer.b * c + outer.d * d, first.x, first.y};
}

std::unique_ptr<gks::Workstation> gks::openDrawingInput(const Gconn *path, DrawingReader read)
{
    if (!path || !*path)
    {
        return nullptr;
    }
    std::ifstream file(path, std::ios::binary);
    return file ? std::make_unique<DrawingInput>(std::move(file), std::move(read)) : nullptr;
}

std::string_view gks::drawingTrim(std::string_view text)
{
    constexpr std::string_view space = " \t\r\n";
    const std::size_t start = text.find_first_not_of(space);
    return start == text.npos ? std::string_view{} : text.substr(start, text.find_last_not_of(space) - start + 1);
}

double gks::drawingNumber(std::string_view text)
{
    std::istringstream input{std::string(text)};
    input.imbue(std::locale::classic());
    double value = 0;
    if (!(input >> value) || !std::isfinite(value) || !gks::metafileAtEnd(input))
    {
        throw GERROR_INVALID_ITEM_CONTENT_DATA;
    }
    return value;
}
