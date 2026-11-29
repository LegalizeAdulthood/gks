#include <gks/pdf.h>
#include <gks/pdf_writer.h>

#include <ostream>
#include <string>
#include <utility>

namespace
{
class PdfWorkstation : public gks::Workstation
{
public:
    explicit PdfWorkstation(std::unique_ptr<gks::FileOutput> output)
        : output(std::move(output)), writer(this->output->stream()) {}

    bool ready() const { return writer.good(); }

    bool close() override
    {
        const gks::PdfObject root = writer.reserveObject();
        const gks::PdfObject pages = writer.reserveObject();
        const gks::PdfObject page = writer.reserveObject();
        const gks::PdfObject content = writer.reserveObject();
        const bool complete = writer.streamObject(content, {}, {})
            && writer.object(page, "<< /Type /Page /Parent " + reference(pages)
                + " /MediaBox [0 0 612 792] /Resources << >> /Contents " + reference(content) + " >>")
            && writer.object(pages, "<< /Type /Pages /Count 1 /Kids [" + reference(page) + "] >>")
            && writer.object(root, "<< /Type /Catalog /Pages " + reference(pages) + " >>")
            && writer.finish(root) && writer.flush();
        const bool closed = output->close();
        return complete && closed;
    }

private:
    static std::string reference(gks::PdfObject object)
    {
        return std::to_string(object) + " 0 R";
    }

    std::unique_ptr<gks::FileOutput> output;
    gks::PdfWriter writer;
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
    std::unique_ptr<PdfWorkstation> workstation = std::make_unique<PdfWorkstation>(std::move(output));
    if (!workstation->ready())
    {
        return {};
    }
    return workstation;
}
