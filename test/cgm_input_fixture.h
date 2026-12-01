#pragma once

#include <cgm/cgm.h>

#include <cstddef>
#include <initializer_list>
#include <string>
#include <string_view>

namespace cgm_test
{
class Metafile
{
public:
    explicit Metafile(cgm::Encoding encoding, bool picture = true, unsigned char version = 1)
        : encoding(encoding)
    {
        add(0, 1, "BegMF 'M'", {1, 'M'});
        add(1, 1, "MFVersion " + std::to_string(version), {0, version});
        add(1, 11, "MFElemList 'DRAWINGPLUS'", {0, 1, 255, 255, 0, 1});
        if (picture)
        {
            begin();
            body();
        }
    }

    void begin() { add(0, 3, "BegPic 'P'", {1, 'P'}); }
    void body() { add(0, 4, "BegPicBody", {}); }
    void end() { add(0, 5, "EndPic", {}); }

    void add(unsigned group, unsigned id, std::string_view command,
        std::initializer_list<unsigned char> bytes, std::size_t split = 0)
    {
        if (encoding == cgm::Encoding::ClearText)
        {
            data.append(command);
            data += ";\n";
            return;
        }
        appendWord((group << 12) | (id << 5) | (split ? 31u : static_cast<unsigned>(bytes.size())));
        if (split)
        {
            appendWord(0x8000 | static_cast<unsigned>(split));
        }
        std::size_t index = 0;
        for (unsigned char byte : bytes)
        {
            if (split && index == split)
            {
                appendWord(static_cast<unsigned>(bytes.size() - split));
            }
            data.push_back(static_cast<char>(byte));
            ++index;
        }
        if (bytes.size() % 2)
        {
            data.push_back('\0');
        }
    }

    std::string complete(bool picture = true) const
    {
        Metafile file = *this;
        if (picture)
        {
            file.end();
        }
        file.add(0, 2, "EndMF", {});
        return file.data;
    }

    const std::string &inPicture() const { return data; }

private:
    void appendWord(unsigned word)
    {
        data.push_back(static_cast<char>(word >> 8));
        data.push_back(static_cast<char>(word & 255));
    }

    cgm::Encoding encoding;
    std::string data;
};
}
