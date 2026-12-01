#include <gks/cgm_coordinates.h>
#include <gks/cgm_input.h>
#include <gks/metafile.h>

#include <cgm/reader.h>

#include <algorithm>
#include <fstream>
#include <limits>
#include <map>
#include <string>
#include <utility>

namespace
{
constexpr std::size_t maxItemBytes = 16 * 1024 * 1024;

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
        else if (std::holds_alternative<cgm::BeginPicture>(element))
        {
            coordinates = {};
            palette.clear();
            backgroundColor.reset();
            rectangle.reset();
            clippingEnabled = true;
            if (defaults)
            {
                for (const cgm::Element &value : defaults->elements)
                {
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
        }
        else if (const cgm::ClipIndicator *clip = std::get_if<cgm::ClipIndicator>(&element))
        {
            clippingEnabled = clip->enabled;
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
                if (std::holds_alternative<cgm::EscapeRecord>(*element))
                {
                    failure = GERROR_CANT_INTERPRET_ITEM;
                    return failure;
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
    std::optional<Gcobundl> backgroundColor;
    std::map<std::uint32_t, Gcobundl> palette;
    cgm::DirectColor colorMinimum{0, 0, 0};
    cgm::DirectColor colorMaximum{255, 255, 255};
    std::optional<gks::CgmReadDiagnostic> readDiagnostic;
    GError failure = GERROR_NONE;
    gks::CgmCoordinates coordinates;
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
