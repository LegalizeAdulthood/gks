#pragma once

#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>

namespace gks
{
inline constexpr std::int16_t wmfExtent = 500;
inline constexpr std::uint16_t wmfUnitsPerInch = 75;

std::string wmfPlaceableHeader();
void appendWmfWord(std::string &bytes, std::uint16_t value);
void appendWmfDword(std::string &bytes, std::uint32_t value);

class WmfWriter
{
public:
    bool append(std::uint16_t function, std::string_view parameters);
    bool words(std::uint16_t function, std::initializer_list<std::uint16_t> parameters);
    std::optional<std::string> finish(std::uint16_t objects = 0) const;
    bool good() const { return !failed; }
    void fail() { failed = true; }

    static bool fitsRecord(std::uint64_t frameBytes, std::uint64_t parameterBytes);

private:
    std::string records;
    std::uint32_t largest = 3;
    bool failed = false;
};
}
