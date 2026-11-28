#include <gks/aed512.h>
#include <gks/aed_wire.h>
#include <gks/character_terminal.h>

namespace
{
class Aed512Protocol : public gks::TerminalProtocol
{
public:
    explicit Aed512Protocol(Gint rasterHeight) : height(rasterHeight) {}

    void open(std::string &output) override
    {
        output += "\x1bG1888NHS";
        output.append("-\0&E\x01\x01g", 7);
        gks::aed::appendPoint(output, {0, height - 1});
    }

    void resynchronize(std::string &output) override { open(output); }
    void close(std::string &output) override { output.push_back('\r'); }
    void clear([[maybe_unused]] std::string &output) override {}
    void polyline([[maybe_unused]] const std::vector<Gpoint> &points,
        [[maybe_unused]] Gint lineType, [[maybe_unused]] Gint color,
        [[maybe_unused]] std::string &output, [[maybe_unused]] Gfloat widthScale) override {}

private:
    Gint height;
};

class AedStream : public gks::TerminalByteSink
{
public:
    explicit AedStream(std::unique_ptr<gks::TerminalByteSink> stream) : sink(std::move(stream)) {}

    bool supportsRead() const override { return sink->supportsRead(); }

    gks::TerminalReadResult readSome(char *bytes, std::size_t capacity) override
    {
        return sink->readSome(bytes, capacity);
    }

    gks::TerminalReadResult pollSome(char *bytes, std::size_t capacity) override
    {
        return sink->pollSome(bytes, capacity);
    }

    gks::TerminalWriteResult writeSome(std::string_view bytes) override
    {
        // Finish a previously interrupted command before writing a new one.
        while (!remaining.empty())
        {
            const gks::TerminalWriteResult result = sink->writeSome(remaining);
            if (result.count > remaining.size())
            {
                return {0, true};
            }
            remaining.erase(0, result.count);
            if (result.failed || result.count == 0)
            {
                return {0, true};
            }
        }
        const gks::TerminalWriteResult result = sink->writeSome(bytes);
        if (result.count <= bytes.size() && (result.failed || result.count == 0))
        {
            remaining.assign(bytes.substr(result.count));
        }
        return result;
    }

private:
    std::unique_ptr<gks::TerminalByteSink> sink;
    std::string remaining;
};
}

std::unique_ptr<gks::Workstation> gks::openAed512(const Gconn *connection)
{
    constexpr std::string_view prefix = "ccir:";
    const bool ccir = connection && std::string_view(connection).substr(0, prefix.size()) == prefix;
    return openAed512WithSink(openTerminalByteStream(ccir ? connection + prefix.size() : connection),
        ccir ? aed512CcirHeight : aed512NtscHeight);
}

std::unique_ptr<gks::Workstation> gks::openAed512WithSink(
    std::unique_ptr<TerminalByteSink> sink, Gint height)
{
    if (!sink)
    {
        return nullptr;
    }
    return openCharacterTerminal(std::make_unique<AedStream>(std::move(sink)),
        std::make_unique<Aed512Protocol>(height), Gipoint{aed512Width, height});
}
