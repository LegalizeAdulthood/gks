#pragma once

#include <gks/tek4662.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <utility>

namespace gks
{
enum class Tek4662ReplyKind { Invalid, Accepted, Rejected, Point, Status, Size };

struct Tek4662Reply
{
    Tek4662ReplyKind kind;
    Gint first = 0;
    Gint second = 0;
    bool penDown = false;
    bool messageEnd = true;
};

std::optional<Tek4662Reply> takeTek4662Reply(std::string &bytes, const Tek4662Setup &setup);
std::optional<Tek4662Reply> readTek4662Reply(TerminalByteSink &sink, std::string &bytes,
    const Tek4662Setup &setup);

std::string frameTekPlotterBlock(char address, std::string_view payload,
    std::size_t payloadLimit, bool ignoreDel);
std::optional<std::vector<std::string>> splitTekPlotterBlocks(std::string_view bytes,
    bool &graph, std::size_t payloadLimit, char argumentEnd);

std::string frameTek4662Block(char address, std::string_view payload, bool ignoreDel = false);
std::optional<std::vector<std::string>> splitTek4662Blocks(std::string_view bytes, bool &graph);

class TekPlotterFlaggedSink : public TerminalByteSink
{
public:
    TekPlotterFlaggedSink(std::unique_ptr<TerminalByteSink> sink, std::chrono::milliseconds timeout)
        : sink(std::move(sink)), timeout(timeout) {}

    bool supportsRead() const override { return true; }

    TerminalWriteResult writeSome(std::string_view bytes) override
    {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        TerminalReadStatus status = collect(false);
        while (paused && status != TerminalReadStatus::Failed && status != TerminalReadStatus::Closed)
        {
            if (std::chrono::steady_clock::now() >= deadline)
            {
                return {0, true};
            }
            status = collect(true);
        }
        if (status == TerminalReadStatus::Failed || status == TerminalReadStatus::Closed)
        {
            return {0, true};
        }
        // Allow the plotter's documented 133-character stop margin.
        return sink->writeSome(bytes.substr(0, 64));
    }

    TerminalReadResult readSome(char *bytes, std::size_t capacity) override
    {
        return read(bytes, capacity, true);
    }

    TerminalReadResult pollSome(char *bytes, std::size_t capacity) override
    {
        return read(bytes, capacity, false);
    }

private:
    TerminalReadStatus collect(bool blocking)
    {
        std::array<char, 64> input{};
        const TerminalReadResult result = blocking ? sink->readSome(input.data(), input.size())
            : sink->pollSome(input.data(), input.size());
        if (result.status != TerminalReadStatus::Data)
        {
            return result.status;
        }
        if (!result.count || result.count > input.size() || buffered.size() + result.count > 4096)
        {
            return TerminalReadStatus::Failed;
        }
        for (std::size_t index = 0; index < result.count; ++index)
        {
            const char byte = input[index];
            if (byte == '\x11' || byte == '\x13')
            {
                paused = byte == '\x13';
            }
            else
            {
                buffered.push_back(byte);
            }
        }
        return TerminalReadStatus::Data;
    }

    TerminalReadResult read(char *bytes, std::size_t capacity, bool blocking)
    {
        if (buffered.empty())
        {
            const TerminalReadStatus status = collect(blocking);
            if (status != TerminalReadStatus::Data)
            {
                return {status, 0};
            }
        }
        const std::size_t count = std::min(capacity, buffered.size());
        std::copy_n(buffered.data(), count, bytes);
        buffered.erase(0, count);
        return {count ? TerminalReadStatus::Data : TerminalReadStatus::Timeout, count};
    }

    const std::unique_ptr<TerminalByteSink> sink;
    const std::chrono::milliseconds timeout;
    std::string buffered;
    bool paused = false;
};
} // namespace gks
