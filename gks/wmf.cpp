#include <gks/file_output.h>
#include <gks/wmf.h>
#include <gks/wmf_writer.h>

#include <ostream>
#include <utility>

namespace
{
class WmfWorkstation : public gks::Workstation
{
public:
    explicit WmfWorkstation(std::unique_ptr<gks::FileOutput> output)
        : output(std::move(output)) {}

    bool close() override
    {
        const std::optional<std::string> bytes = writer.finish();
        std::ostream &stream = output->stream();
        if (bytes)
        {
            const std::string placeable = gks::wmfPlaceableHeader();
            stream.write(placeable.data(), placeable.size());
            stream.write(bytes->data(), bytes->size());
        }
        const bool written = bytes && stream.good();
        return output->close() && written;
    }

private:
    std::unique_ptr<gks::FileOutput> output;
    gks::WmfWriter writer;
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
