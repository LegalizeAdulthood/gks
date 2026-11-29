#include <gks/pdf_writer.h>

#include <algorithm>
#include <limits>
#include <locale>
#include <optional>
#include <ostream>
#include <sstream>
#include <string>

#ifdef GKS_HAVE_PDF_FLATE
#include <zlib.h>
#endif

namespace
{
constexpr std::uint64_t largestOffset = 9999999999ULL;

std::optional<std::string> encodeFlate([[maybe_unused]] std::string_view bytes)
{
#ifdef GKS_HAVE_PDF_FLATE
    if (bytes.size() > std::numeric_limits<uLong>::max())
    {
        return std::nullopt;
    }
    const uLong length = static_cast<uLong>(bytes.size());
    uLongf packedLength = compressBound(length);
    if (packedLength < length || packedLength > std::string{}.max_size())
    {
        return std::nullopt;
    }
    std::string packed(packedLength, '\0');
    if (compress2(reinterpret_cast<Bytef *>(packed.data()), &packedLength,
            reinterpret_cast<const Bytef *>(bytes.data()), length, Z_DEFAULT_COMPRESSION) == Z_OK)
    {
        packed.resize(packedLength);
        return packed;
    }
#endif
    return std::nullopt;
}
}

bool gks::pdfSupportsFlate()
{
#ifdef GKS_HAVE_PDF_FLATE
    return true;
#else
    return false;
#endif
}

gks::PdfWriter::PdfWriter(std::ostream &stream, bool compression)
    : PdfWriter(stream, compression ? encodeFlate : nullptr) {}

gks::PdfWriter::PdfWriter(std::ostream &stream, PdfStreamEncoder encode)
    : stream(stream), encode(encode)
{
    write("%PDF-1.4\n%\342\343\317\323\n");
}

gks::PdfObject gks::PdfWriter::reserveObject()
{
    const PdfObject number = offsets.size();
    offsets.push_back(0);
    return number;
}

bool gks::PdfWriter::startObject(PdfObject number)
{
    if (failed || finished || number == 0 || number >= offsets.size() || offsets[number] != 0)
    {
        failed = true;
        return false;
    }
    offsets[number] = position;
    return write(std::to_string(number) + " 0 obj\n");
}

bool gks::PdfWriter::object(PdfObject number, std::string_view dictionary)
{
    return startObject(number) && write(dictionary) && write("\nendobj\n");
}

bool gks::PdfWriter::streamObject(PdfObject number, std::string_view entries,
    std::string_view bytes)
{
    const std::optional<std::string> packed = encode && !bytes.empty() ? encode(bytes) : std::nullopt;
    const bool useFlate = packed && packed->size() < bytes.size();
    if (useFlate)
    {
        bytes = *packed;
    }
    return startObject(number) && write("<< ") && write(entries)
        && (!useFlate || write("/Filter /FlateDecode "))
        && write("/Length " + std::to_string(bytes.size()) + " >>\nstream\n")
        && write(bytes) && write("\nendstream\nendobj\n");
}

bool gks::PdfWriter::finish(PdfObject root)
{
    if (!good() || finished || root == 0 || root >= offsets.size()
        || std::find(offsets.begin() + 1, offsets.end(), 0) != offsets.end())
    {
        failed = true;
        return false;
    }
    const std::uint64_t xref = position;
    if (!write("xref\n0 " + std::to_string(offsets.size()) + "\n0000000000 65535 f \n"))
    {
        return false;
    }

    for (PdfObject number = 1; number < offsets.size(); ++number)
    {
        const std::string offset = std::to_string(offsets[number]);
        if (!write(std::string(10 - offset.size(), '0') + offset + " 00000 n \n"))
        {
            return false;
        }
    }

    const bool complete = write("trailer\n<< /Size " + std::to_string(offsets.size())
        + " /Root " + std::to_string(root) + " 0 R >>\nstartxref\n" + std::to_string(xref)
        + "\n%%EOF\n");
    finished = complete;
    return complete;
}

bool gks::PdfWriter::flush()
{
    if (!failed)
    {
        stream.flush();
        failed = !stream;
    }
    return !failed;
}

bool gks::PdfWriter::good() const
{
    return !failed;
}

bool gks::PdfWriter::write(std::string_view bytes)
{
    if (failed || finished || bytes.size() > largestOffset - position
        || bytes.size() > static_cast<std::uint64_t>(std::numeric_limits<std::streamsize>::max()))
    {
        failed = true;
        return false;
    }
    if (!bytes.empty())
    {
        stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        failed = !stream;
        if (!failed)
        {
            position += bytes.size();
        }
    }
    return !failed;
}
