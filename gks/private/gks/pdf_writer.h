#pragma once

#include <cstdint>
#include <iosfwd>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gks
{
using PdfObject = std::size_t;

bool pdfSupportsFlate();
using PdfStreamEncoder = std::optional<std::string> (*)(std::string_view bytes);

class PdfWriter
{
public:
    explicit PdfWriter(std::ostream &stream, bool compression = false);
    PdfWriter(std::ostream &stream, PdfStreamEncoder encode);

    PdfObject reserveObject();
    bool object(PdfObject number, std::string_view dictionary);
    bool streamObject(PdfObject number, std::string_view entries, std::string_view bytes);
    bool finish(PdfObject root);
    bool flush();
    bool good() const;

private:
    bool startObject(PdfObject number);
    bool write(std::string_view bytes);

    std::ostream &stream;
    std::vector<std::uint64_t> offsets{0};
    std::uint64_t position = 0;
    bool failed = false;
    bool finished = false;
    PdfStreamEncoder encode;
};
}
