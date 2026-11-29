#pragma once

#include <gks/character_terminal.h>

namespace gks
{
enum class Tek4663ReplyKind { Data, Accepted, Rejected, Invalid };

struct Tek4663Reply
{
    Tek4663ReplyKind kind;
    double first = 0;
    double second = 0;
    Gint tag = 0;
};

std::optional<Tek4663Reply> takeTek4663Ascii(std::string &bytes, char signature,
    std::string_view ending);

std::unique_ptr<Workstation> openTek4663WithSink(std::unique_ptr<TerminalByteSink> sink,
    std::string_view options);
} // namespace gks
