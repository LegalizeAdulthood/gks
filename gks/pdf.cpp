#include <gks/pdf.h>

#include <ostream>
#include <utility>

namespace
{
class PdfWorkstation : public gks::Workstation
{
public:
    explicit PdfWorkstation(std::unique_ptr<gks::FileOutput> output)
        : output(std::move(output)) {}

    bool close() override { return output->close(); }

private:
    std::unique_ptr<gks::FileOutput> output;
};
} // namespace

std::unique_ptr<gks::Workstation> gks::openPdf(const Gconn *connection)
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
    return std::make_unique<PdfWorkstation>(std::move(output));
}
