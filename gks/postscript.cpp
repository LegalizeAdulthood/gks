#include <gks/postscript.h>

#include <fstream>
#include <utility>

namespace
{
class PostScriptWorkstation : public gks::Workstation
{
public:
    explicit PostScriptWorkstation(std::ofstream output) : stream(std::move(output)) {}

    bool close() override
    {
        stream.close();
        return static_cast<bool>(stream);
    }

private:
    std::ofstream stream;
};
} // namespace

std::unique_ptr<gks::Workstation> gks::openPostScript(const Gconn *connection)
{
    if (!connection || !*connection)
    {
        return {};
    }
    std::ofstream stream(connection, std::ios::binary);
    if (!stream)
    {
        return {};
    }
    return std::make_unique<PostScriptWorkstation>(std::move(stream));
}
