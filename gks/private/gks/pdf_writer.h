#pragma once

#include <cstdint>
#include <iosfwd>
#include <string_view>
#include <vector>

namespace gks
{
using PdfObject = std::size_t;

class PdfWriter
{
public:
    explicit PdfWriter(std::ostream &stream);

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
};
}
