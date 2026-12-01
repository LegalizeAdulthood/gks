#include <gks/cgm_input.h>
#include <gks/metafile.h>

#include <cgm/reader.h>

#include <algorithm>
#include <fstream>
#include <limits>
#include <string>
#include <utility>

namespace
{
class CgmInput : public gks::Workstation
{
public:
    CgmInput(std::unique_ptr<std::istream> stream, cgm::Encoding encoding)
        : stream(std::move(stream)), reader(cgm::createReader(*this->stream, encoding))
    {
    }

    bool hasHeader()
    {
        const std::optional<cgm::Element> begin = reader->next();
        return begin && std::holds_alternative<cgm::BeginMetafile>(*begin);
    }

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
    struct Item
    {
        gks::MetafileItem type;
        std::string payload;
    };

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
                    if (message->text.size() > static_cast<std::size_t>(std::numeric_limits<Gint>::max()))
                    {
                        break;
                    }
                    pending = Item{gks::MetafileItem::Message, message->text};
                    return GERROR_NONE;
                }
            }
        }
        catch (const cgm::ReadError &)
        {
        }
        failure = GERROR_INVALID_ITEM;
        return failure;
    }

    std::unique_ptr<std::istream> stream;
    std::unique_ptr<cgm::MetafileReader> reader;
    std::optional<Item> pending;
    GError failure = GERROR_NONE;
};

std::unique_ptr<gks::Workstation> openCgmInput(const Gconn *connection, cgm::Encoding encoding)
{
    if (!connection || !*connection)
    {
        return nullptr;
    }
    std::unique_ptr<std::ifstream> stream = std::make_unique<std::ifstream>(connection, std::ios::binary);
    if (!*stream)
    {
        return nullptr;
    }
    try
    {
        std::unique_ptr<CgmInput> input = std::make_unique<CgmInput>(std::move(stream), encoding);
        return input->hasHeader() ? std::move(input) : nullptr;
    }
    catch (const cgm::ReadError &)
    {
        return nullptr;
    }
}
} // namespace

std::unique_ptr<gks::Workstation> gks::openCgmBinaryInput(const Gconn *connection)
{
    return openCgmInput(connection, cgm::Encoding::Binary);
}

std::unique_ptr<gks::Workstation> gks::openCgmClearTextInput(const Gconn *connection)
{
    return openCgmInput(connection, cgm::Encoding::ClearText);
}
