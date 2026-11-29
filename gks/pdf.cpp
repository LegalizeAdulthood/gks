#include <gks/pdf.h>
#include <gks/pdf_writer.h>
#include <gks/polyline.h>

#include <ostream>
#include <sstream>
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

    void polyline(const std::vector<Gpoint> &points, const Gtran &transform,
        [[maybe_unused]] Gint lineType, [[maybe_unused]] Gint colorIndex,
        [[maybe_unused]] Gfloat widthScale, [[maybe_unused]] const Glimit *clip) override
    {
        gks::forEachDevicePolyline(points, transform, [&](const std::vector<Gpoint> &path)
        {
            content << path.front().x << ' ' << path.front().y << " m\n";
            for (std::size_t index = 1; index < path.size(); ++index)
            {
                content << path[index].x << ' ' << path[index].y << " l\n";
            }
            content << "S\n";
        });
    }

    bool clear([[maybe_unused]] Gclrflag flag) override { return commitPage(false); }
    bool update() override { return writer.flush(); }

    bool close() override
    {
        const bool complete = commitPage(pages.empty()) && finishDocument();
        const bool closed = output->close();
        return complete && closed;
    }

private:
    static std::string reference(gks::PdfObject object)
    {
        return std::to_string(object) + " 0 R";
    }

    bool commitPage(bool allowBlank)
    {
        if (!writer.good())
        {
            return false;
        }
        const std::string commands = content.str();
        if (commands.empty() && !allowBlank)
        {
            return true;
        }
        const gks::PdfObject page = writer.reserveObject();
        const gks::PdfObject stream = writer.reserveObject();
        if (!writer.streamObject(stream, {}, commands)
            || !writer.object(page, "<< /Type /Page /Parent " + reference(pagesObject)
                + " /MediaBox [0 0 612 792] /Resources << >> /Contents " + reference(stream) + " >>"))
        {
            return false;
        }
        pages.push_back(page);
        content.str({});
        return writer.flush();
    }

    bool finishDocument()
    {
        std::string kids;
        for (gks::PdfObject page : pages)
        {
            kids += reference(page) + ' ';
        }
        return writer.object(pagesObject, "<< /Type /Pages /Count " + std::to_string(pages.size())
                + " /Kids [" + kids + "] >>")
            && writer.object(rootObject, "<< /Type /Catalog /Pages " + reference(pagesObject) + " >>")
            && writer.finish(rootObject) && writer.flush();
    }

    std::unique_ptr<gks::FileOutput> output;
    gks::PdfWriter writer;
    const gks::PdfObject rootObject = writer.reserveObject();
    const gks::PdfObject pagesObject = writer.reserveObject();
    std::vector<gks::PdfObject> pages;
    std::ostringstream content;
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
