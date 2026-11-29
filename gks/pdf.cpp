#include <gks/pdf.h>
#include <gks/pdf_writer.h>
#include <gks/polyline.h>
#include <gks/postscript.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <iterator>
#include <ostream>
#include <sstream>
#include <string>
#include <utility>

namespace
{
void writeNumber(std::ostream &out, double value)
{
    char decimal[384];
    const std::to_chars_result result = std::to_chars(std::begin(decimal), std::end(decimal),
        value == 0 ? 0 : value, std::chars_format::fixed, 7);
    if (result.ec == std::errc{} && std::isfinite(value))
    {
        const char *end = result.ptr;
        while (end > decimal && end[-1] == '0')
        {
            --end;
        }
        if (end > decimal && end[-1] == '.')
        {
            --end;
        }
        out.write(decimal, end - decimal);
    }
    else
    {
        out.setstate(std::ios::failbit);
    }
}

bool finitePoint(Gpoint point)
{
    return std::isfinite(point.x) && std::isfinite(point.y);
}

void writePoint(std::ostream &out, Gpoint point)
{
    writeNumber(out, static_cast<double>(point.x));
    out << ' ';
    writeNumber(out, static_cast<double>(point.y));
}

class PdfWorkstation : public gks::Workstation
{
public:
    PdfWorkstation(std::unique_ptr<gks::FileOutput> output, bool landscape)
        : output(std::move(output)), writer(this->output->stream()), landscape(landscape) {}

    bool ready() const { return writer.good(); }

    std::optional<Gipoint> rasterSize() const override { return gks::postScriptRaster(landscape); }

    void polyline(const std::vector<Gpoint> &points, const Gtran &transform,
        [[maybe_unused]] Gint lineType, [[maybe_unused]] Gint colorIndex,
        [[maybe_unused]] Gfloat widthScale, [[maybe_unused]] const Glimit *clip) override
    {
        gks::forEachDevicePolyline(points, transform, [&](const std::vector<Gpoint> &path)
        {
            if (!std::all_of(path.begin(), path.end(), finitePoint))
            {
                return;
            }
            writePoint(content, path.front());
            content << " m\n";
            for (std::size_t index = 1; index < path.size(); ++index)
            {
                writePoint(content, path[index]);
                content << " l\n";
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
        std::string commands = content.str();
        if (commands.empty() && !allowBlank)
        {
            return true;
        }
        const Gint width = landscape ? gks::letterHeight : gks::letterWidth;
        const Gint height = landscape ? gks::letterWidth : gks::letterHeight;
        if (!commands.empty())
        {
            const std::string margin = std::to_string(gks::postScriptMargin);
            commands = "q\n1 0 0 1 " + margin + ' ' + margin + " cm\n" + commands + "Q\n";
        }
        const gks::PdfObject page = writer.reserveObject();
        const gks::PdfObject stream = writer.reserveObject();
        if (!writer.streamObject(stream, {}, commands)
            || !writer.object(page, "<< /Type /Page /Parent " + reference(pagesObject)
                + " /MediaBox [0 0 " + std::to_string(width) + ' ' + std::to_string(height)
                + "] /Resources << >> /Contents " + reference(stream) + " >>"))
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
    bool landscape;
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
    std::unique_ptr<PdfWorkstation> workstation = std::make_unique<PdfWorkstation>(std::move(output), file->landscape);
    if (!workstation->ready())
    {
        return {};
    }
    return workstation;
}
