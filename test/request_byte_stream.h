#pragma once

#include <gks/character_terminal.h>

#include <algorithm>
#include <deque>
#include <string>
#include <utility>

class RequestByteStream : public gks::TerminalByteSink
{
public:
    std::deque<std::string> reads;
    std::string output;
    bool failNextWrite = false;
    bool duplex = true;

    bool supportsRead() const override { return duplex; }

    gks::TerminalWriteResult writeSome(std::string_view bytes) override
    {
        if (std::exchange(failNextWrite, false))
        {
            const std::size_t prefix = std::min<std::size_t>(2, bytes.size());
            output.append(bytes.substr(0, prefix));
            return {prefix, true};
        }
        output.append(bytes);
        return {bytes.size(), false};
    }

    gks::TerminalReadResult pollSome(char *bytes, std::size_t capacity) override
    {
        return reads.empty() ? gks::TerminalReadResult{gks::TerminalReadStatus::Timeout, 0}
            : readSome(bytes, capacity);
    }

    gks::TerminalReadResult readSome(char *bytes, std::size_t capacity) override
    {
        if (reads.empty())
        {
            return {gks::TerminalReadStatus::Closed, 0};
        }
        std::string &chunk = reads.front();
        if (chunk.empty())
        {
            reads.pop_front();
            return {gks::TerminalReadStatus::Timeout, 0};
        }
        const std::size_t count = std::min(capacity, chunk.size());
        std::copy_n(chunk.data(), count, bytes);
        chunk.erase(0, count);
        if (chunk.empty())
        {
            reads.pop_front();
        }
        return {gks::TerminalReadStatus::Data, count};
    }
};
