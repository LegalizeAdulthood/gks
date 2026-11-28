#pragma once

#include <gks/character_terminal.h>

#include <algorithm>
#include <deque>
#include <utility>

struct Hp2393aStream : gks::TerminalByteSink
{
    std::string output;
    std::deque<std::string> replies;
    bool duplex = false;
    bool failNextWrite = false;
    std::size_t acceptedBeforeFailure = 3;

    bool supportsRead() const override { return duplex; }

    gks::TerminalReadResult pollSome(char *bytes, std::size_t capacity) override
    {
        return replies.empty() ? gks::TerminalReadResult{gks::TerminalReadStatus::Timeout, 0}
            : readSome(bytes, capacity);
    }

    gks::TerminalReadResult readSome(char *bytes, std::size_t capacity) override
    {
        if (replies.empty())
        {
            return {gks::TerminalReadStatus::Closed, 0};
        }
        std::string &reply = replies.front();
        const std::size_t count = std::min(capacity, reply.size());
        std::copy_n(reply.data(), count, bytes);
        reply.erase(0, count);
        if (reply.empty())
        {
            replies.pop_front();
        }
        return {gks::TerminalReadStatus::Data, count};
    }

    gks::TerminalWriteResult writeSome(std::string_view bytes) override
    {
        if (std::exchange(failNextWrite, false))
        {
            const std::size_t accepted = std::min(acceptedBeforeFailure, bytes.size());
            output.append(bytes.substr(0, accepted));
            return {accepted, true};
        }
        output.append(bytes);
        return {bytes.size(), false};
    }
};
