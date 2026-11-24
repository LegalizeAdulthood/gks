#include <gks/metafile.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <utility>

namespace
{
constexpr char header[] = "GKSM GKS 1\n";
using File = std::unique_ptr<std::FILE, decltype(&std::fclose)>;

class MetafileWorkstation : public gks::Workstation
{
public:
    explicit MetafileWorkstation(File file) : file(std::move(file)) {}

    bool update() override
    {
        return std::fflush(file.get()) == 0;
    }

    bool close() override
    {
        return std::fclose(file.release()) == 0;
    }

private:
    File file;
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
    return std::make_unique<MetafileWorkstation>(std::move(file));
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
