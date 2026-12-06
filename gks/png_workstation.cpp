#include <gks/png_workstation.h>

#include <gks/file_output.h>
#include <gks/png_codec.h>

#include <ostream>
#include <utility>

namespace
{
class PngWorkstation : public gks::Workstation
{
public:
    explicit PngWorkstation(std::unique_ptr<gks::FileOutput> output) : output(std::move(output)) {}

    bool close() override { return output->close(); }

private:
    std::unique_ptr<gks::FileOutput> output;
};
}

std::unique_ptr<gks::Workstation> gks::openPng(const Gconn *connection)
{
    if (!supportsPng() || !connection || !*connection)
    {
        return {};
    }
    std::unique_ptr<FileOutput> output = openBinaryFile(connection);
    if (!output || !output->stream())
    {
        return {};
    }
    return std::make_unique<PngWorkstation>(std::move(output));
}
