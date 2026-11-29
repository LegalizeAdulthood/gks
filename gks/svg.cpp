#include <gks/file_output.h>
#include <gks/svg.h>

#include <ostream>
#include <utility>

namespace
{
class SvgWorkstation : public gks::Workstation
{
public:
    explicit SvgWorkstation(std::unique_ptr<gks::FileOutput> output)
        : output(std::move(output)) {}

    bool close() override { return output->close(); }

private:
    std::unique_ptr<gks::FileOutput> output;
};
} // namespace

std::unique_ptr<gks::Workstation> gks::openSvg(const Gconn *connection)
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
    return std::make_unique<SvgWorkstation>(std::move(output));
}
