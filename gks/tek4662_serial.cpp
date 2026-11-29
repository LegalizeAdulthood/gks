#include <gks/tek4662_serial.h>

namespace
{
std::string_view terminator(gks::Tek4662ReplyEnd selection)
{
    switch (selection)
    {
    case gks::Tek4662ReplyEnd::None: return {};
    case gks::Tek4662ReplyEnd::CrEot: return "\r\x04";
    default: return "\r";
    }
}

gks::Tek4662Reply decodeData(std::string_view bytes)
{
    using gks::Tek4662ReplyKind;
    if (!std::all_of(bytes.begin(), bytes.begin() + 6,
            [](char value) { return (value & 0x60) == 0x20; })
        || (bytes[6] & 0x60) != 0x40)
    {
        return {Tek4662ReplyKind::Invalid};
    }
    const Gint tail = bytes[6] & 0x1f;
    const Gint first = ((bytes[0] & 31) << 11) | ((bytes[2] & 31) << 6)
        | ((bytes[4] & 31) << 1) | ((tail >> 4) & 1);
    const Gint second = ((bytes[1] & 31) << 11) | ((bytes[3] & 31) << 6)
        | ((bytes[5] & 31) << 1) | ((tail >> 3) & 1);
    switch (tail & 7)
    {
    case 0:
    case 4:
        if ((first & 15) == 0 && (second & 15) == 0)
        {
            return {Tek4662ReplyKind::Point, first >> 4, second >> 4, (tail & 4) != 0};
        }
        break;
    case 2: return {Tek4662ReplyKind::Status, first, second};
    case 3: return {Tek4662ReplyKind::Size, first, second};
    }
    return {Tek4662ReplyKind::Invalid};
}
} // namespace

std::optional<gks::Tek4662Reply> gks::takeTek4662Reply(
    std::string &bytes, const Tek4662Setup &setup)
{
    bytes.erase(std::remove_if(bytes.begin(), bytes.end(),
        [](char byte) { return byte == '\x11' || byte == '\x13'; }), bytes.end());
    if (bytes.size() > 4096)
    {
        bytes.clear();
        return Tek4662Reply{Tek4662ReplyKind::Invalid};
    }
    const std::size_t signature = setup.signature ? 1 : 0;
    if (bytes.size() <= signature)
    {
        return std::nullopt;
    }
    if (setup.signature && bytes.front() != setup.signature)
    {
        bytes.clear();
        return Tek4662Reply{Tek4662ReplyKind::Invalid};
    }
    const char first = bytes[signature];
    const bool control = first == 'A' || first == 'I';
    const std::size_t length = control ? 1 : 7;
    const std::size_t end = signature + length;
    if (bytes.size() < end || (bytes.size() == end && setup.replyEnd != Tek4662ReplyEnd::None))
    {
        return std::nullopt;
    }
    const std::string_view suffix = std::string_view(bytes).substr(end);
    const std::string_view ending = terminator(setup.replyEnd);
    const bool messageEnd = ending.empty() || (!suffix.empty() && suffix.front() == ending.front());
    if (messageEnd && suffix.size() < ending.size())
    {
        return std::nullopt;
    }
    if (messageEnd && suffix.substr(0, ending.size()) != ending)
    {
        bytes.clear();
        return Tek4662Reply{Tek4662ReplyKind::Invalid};
    }
    Tek4662Reply reply = control ? Tek4662Reply{
        first == 'A' ? Tek4662ReplyKind::Accepted : Tek4662ReplyKind::Rejected}
        : decodeData(std::string_view(bytes).substr(signature, length));
    reply.messageEnd = messageEnd;
    bytes.erase(0, end + (messageEnd ? ending.size() : 0));
    return reply;
}

std::optional<gks::Tek4662Reply> gks::readTek4662Reply(
    TerminalByteSink &sink, std::string &bytes, const Tek4662Setup &setup)
{
    if (setup.prompt && !writeTerminalBytes(sink, {&setup.prompt, 1}))
    {
        return std::nullopt;
    }
    const auto deadline = std::chrono::steady_clock::now() + setup.timeout;
    while (true)
    {
        if (const std::optional<Tek4662Reply> reply = takeTek4662Reply(bytes, setup))
        {
            return reply;
        }
        if (std::chrono::steady_clock::now() >= deadline)
        {
            return std::nullopt;
        }
        std::array<char, 64> incoming{};
        const TerminalReadResult result = sink.readSome(incoming.data(), incoming.size());
        if (result.status == TerminalReadStatus::Timeout)
        {
            continue;
        }
        if (result.status != TerminalReadStatus::Data || !result.count || result.count > incoming.size())
        {
            return std::nullopt;
        }
        bytes.append(incoming.data(), result.count);
    }
}
