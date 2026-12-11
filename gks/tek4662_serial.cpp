#include <gks/tek4662_serial.h>

namespace
{
constexpr std::size_t maxPayload = 113;

std::size_t graphicAddressSize(std::string_view bytes)
{
    for (std::size_t index = 0; index < bytes.size(); ++index)
    {
        const char value = bytes[index];
        if (value == '\x1b' && bytes.substr(index, 2) == "\x1b?")
        {
            ++index;
        }
        else if (value >= '@' && value <= '_')
        {
            return index + 1;
        }
        else if (value < ' ')
        {
            break;
        }
    }
    return 0;
}

std::size_t graphicCommandSize(std::string_view bytes, std::size_t prefix)
{
    const std::size_t address = graphicAddressSize(bytes.substr(prefix));
    return address ? prefix + address : 0;
}

std::size_t commandSize(std::string_view bytes, bool &graph, char argumentEnd)
{
    switch (bytes.front())
    {
    case '\x1b':
        if (graph && bytes.substr(0, 2) == "\x1b?")
        {
            return graphicAddressSize(bytes);
        }
        if (bytes.size() < 3)
        {
            return 0;
        }
        if (std::string_view("EFLKMQ").find(bytes[2]) != std::string_view::npos)
        {
            return 3;
        }
        if (bytes.substr(2, 2) == "BC" || bytes.substr(2, 2) == "CV")
        {
            return 4;
        }
        if (const std::size_t end = bytes.find(argumentEnd, 3); end != std::string_view::npos)
        {
            return end + 1;
        }
        return 0;
    case '\x1d':
        graph = true;
        return graphicCommandSize(bytes, bytes.size() > 1 && bytes[1] == '\x07' ? 2 : 1);
    case '\x1f':
        graph = false;
        return 1;
    default:
        return graph ? graphicAddressSize(bytes) : 1;
    }
}
} // namespace

std::string gks::frameTekPlotterBlock(char address, std::string_view payload,
    std::size_t payloadLimit, bool ignoreDel)
{
    if (payload.size() > payloadLimit || address < 'A' || address > 'H')
    {
        return {};
    }
    std::string block{'\x1b', address, '('};
    block.append(payload);
    block.append({'\x1b', address, ')'});
    unsigned checksum = 0;
    for (unsigned char value : std::string_view(block).substr(2))
    {
        // Ignore NUL, SYN, and DEL with the plotter's DEL-ignore option.
        if (value != 0 && value != 0x16 && (!ignoreDel || value != 0x7f))
        {
            checksum += value & 0x7f;
            if (checksum > 4095)
            {
                checksum -= 4095;
            }
        }
    }
    return block + std::to_string(checksum) + '\r';
}

std::string gks::frameTek4662Block(char address, std::string_view payload, bool ignoreDel)
{
    return address <= 'D' ? frameTekPlotterBlock(address, payload, maxPayload, ignoreDel) : std::string{};
}

std::optional<std::vector<std::string>> gks::splitTek4662Blocks(std::string_view bytes, bool &graph)
{
    return splitTekPlotterBlocks(bytes, graph, maxPayload, '\x1a');
}

std::optional<std::vector<std::string>> gks::splitTekPlotterBlocks(std::string_view bytes,
    bool &graph, std::size_t payloadLimit, char argumentEnd)
{
    std::vector<std::string> payloads;
    bool nextGraph = graph;
    while (!bytes.empty())
    {
        const std::size_t count = commandSize(bytes, nextGraph, argumentEnd);
        if (!count || count > payloadLimit || count > bytes.size())
        {
            return std::nullopt;
        }
        if (payloads.empty() || payloads.back().size() + count > payloadLimit)
        {
            payloads.emplace_back();
        }
        payloads.back().append(bytes.substr(0, count));
        bytes.remove_prefix(count);
    }
    graph = nextGraph;
    return payloads;
}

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
