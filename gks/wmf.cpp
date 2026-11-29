#include <gks/file_output.h>
#include <gks/wmf.h>

#include <ostream>
#include <utility>

namespace
{
class WmfWorkstation : public gks::Workstation
{
public:
    explicit WmfWorkstation(std::unique_ptr<gks::FileOutput> output)
        : output(std::move(output)) {}

    bool close() override { return output->close(); }

private:
    std::unique_ptr<gks::FileOutput> output;
};
}

std::unique_ptr<gks::Workstation> gks::openWmf(const Gconn *connection)
{
    const std::optional<FileConnection> file = fileConnection(connection);
    if (!file)
    {
        return {};
    }
    std::unique_ptr<FileOutput> output = openBinaryFile(file->path);
    if (!output->stream())
    {
        return {};
    }
    return std::make_unique<WmfWorkstation>(std::move(output));
}
