#pragma once

#include <gks/wmf_writer.h>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gks
{
enum class WmfObjectKind { Pen, Brush, Font };

class WmfObjects
{
public:
    bool select(WmfWriter &writer, WmfObjectKind kind, std::uint16_t function,
        std::string_view parameters);
    void save(WmfWriter &writer);
    void restore(WmfWriter &writer);
    std::uint16_t capacity() const { return static_cast<std::uint16_t>(slots.size()); }

private:
    struct Entry
    {
        WmfObjectKind kind;
        std::uint16_t function;
        std::string parameters;
    };

    using Selection = std::array<std::optional<std::uint16_t>, 3>;
    void retireUnused(WmfWriter &writer);

    std::vector<std::optional<Entry>> slots;
    Selection selected{};
    std::vector<Selection> saved;
};
}
