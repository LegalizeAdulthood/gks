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

    bool close() override
    {
        std::ostream &file = output->stream();
        file << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"500\" height=\"500\""
            " viewBox=\"0 0 500 500\">\n";
        file << "</svg>\n";
        const bool written = static_cast<bool>(file);
        return output->close() && written;
    }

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
