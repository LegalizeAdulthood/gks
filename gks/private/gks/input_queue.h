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

struct InputSource
{
    Gint wsId;
    Gint device;
    GFunction function;
};

class InputQueue
{
public:
    static constexpr std::size_t capacity = 20;

    void push(std::vector<InputReport> reports)
    {
        if (reports.empty() || suspended)
        {
            return;
        }
        if (reports.size() > capacity - size)
        {
            const InputReport &report = reports.front();
            overflow = InputSource{report.wsId, report.device, report.function};
            overflowPending = true;
            overflowWorkstationClosed = false;
            suspended = true;
            return;
        }
        for (InputReport &report : reports)
        {
            report.group = nextGroup;
            records[(first + size++) % capacity] = std::move(report);
        }
        ++nextGroup;
    }

    bool takeOverflowError() { return std::exchange(overflowPending, false); }
    const std::optional<InputSource> &overflowSource() const { return overflow; }
    bool overflowSourceClosed() const { return overflowWorkstationClosed; }

    void closeWorkstation(Gint wsId)
    {
        erase([&](const InputReport &report) { return report.wsId == wsId; });
        if (overflow && overflow->wsId == wsId)
        {
            overflowWorkstationClosed = true;
        }
    }

    void resumeIfEmpty()
    {
        if (!size)
        {
            suspended = false;
        }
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

    template<typename Match>
    void erase(const Match &matches)
    {
        std::size_t kept = 0;
        for (std::size_t i = 0; i < size; ++i)
        {
            const std::size_t source = (first + i) % capacity;
            if (!matches(*records[source]))
            {
                const std::size_t target = (first + kept++) % capacity;
                if (source != target)
                {
                    records[target] = std::move(records[source]);
                }
            }
        }
        for (std::size_t i = kept; i < size; ++i)
        {
            records[(first + i) % capacity].reset();
        }
        size = kept;
    }

private:
    std::array<std::optional<InputReport>, capacity> records{};
    std::size_t first = 0;
    std::size_t size = 0;
    std::uint64_t nextGroup = 1;
    std::optional<InputSource> overflow;
    bool overflowPending = false;
    bool overflowWorkstationClosed = false;
    bool suspended = false;
};
}
