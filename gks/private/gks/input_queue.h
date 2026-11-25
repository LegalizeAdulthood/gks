#pragma once

#include <gks/gks.h>
#include <gks/gkserror.h>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace gks
{
struct StrokeReport
{
    Gint transform;
    std::vector<Gpoint> points;
};

using InputValue = std::variant<Gloc, StrokeReport, Gfloat, Gchoice, Gqpick, std::string>;

struct InputReport
{
    Gint wsId;
    Gint device;
    GFunction function;
    InputValue measure;
    std::uint64_t group = 0;
};

class InputQueue
{
public:
    static constexpr std::size_t capacity = 20;

    void push(std::vector<InputReport> reports)
    {
        if (reports.empty() || reports.size() > capacity - size)
        {
            return;
        }
        for (InputReport &report : reports)
        {
            report.group = nextGroup;
            records[(first + size++) % capacity] = std::move(report);
        }
        ++nextGroup;
    }

    const InputReport *front() const
    {
        return size ? &*records[first] : nullptr;
    }

    std::optional<InputReport> pop()
    {
        if (!size)
        {
            return std::nullopt;
        }
        std::optional<InputReport> report = std::move(records[first]);
        records[first].reset();
        first = (first + 1) % capacity;
        --size;
        return report;
    }

private:
    std::array<std::optional<InputReport>, capacity> records{};
    std::size_t first = 0;
    std::size_t size = 0;
    std::uint64_t nextGroup = 1;
};
}
