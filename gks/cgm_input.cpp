#include <gks/cgm_input.h>

#include <cgm/reader.h>

#include <fstream>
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

private:
    std::unique_ptr<std::istream> stream;
    std::unique_ptr<cgm::MetafileReader> reader;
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
