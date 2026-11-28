#include <gks/calcomp81.h>

#include <utility>

namespace
{
class Calcomp81Protocol : public gks::TerminalProtocol
{
public:
    void open(std::string &output) override { output.append("L0,5 H F0 0/0K "); }

    void polyline([[maybe_unused]] const std::vector<Gpoint> &devicePoints,
        [[maybe_unused]] Gint lineType, [[maybe_unused]] Gint color,
        [[maybe_unused]] std::string &output, [[maybe_unused]] Gfloat width) override {}

    void clear([[maybe_unused]] std::string &output) override {}
    void close(std::string &output) override { output.append("H F0 "); }
    void resynchronize(std::string &output) override { open(output); }
};
} // namespace

std::unique_ptr<gks::Workstation> gks::openCalcomp81(const Gconn *connection)
{
    if (!connection)
    {
        return nullptr;
    }
    constexpr std::string_view prefix = "paper=";
    const std::string_view address(connection);
    Calcomp81Media media = Calcomp81Media::SheetA4;
    if (address.substr(0, prefix.size()) == prefix)
    {
        const std::size_t separator = address.find(':');
        if (separator == std::string_view::npos)
        {
            return nullptr;
        }
        const std::string_view paper = address.substr(prefix.size(), separator - prefix.size());
        if (paper == "A3") { media = Calcomp81Media::SheetA3; }
        else if (paper == "roll-A4") { media = Calcomp81Media::RollA4; }
        else if (paper == "roll-A3") { media = Calcomp81Media::RollA3; }
        else if (paper == "roll-viewport") { media = Calcomp81Media::RollViewport; }
        else if (paper != "A4") { return nullptr; }
        connection += separator + 1;
    }
    return openCalcomp81WithSink(openTerminalByteStream(connection), media);
}

std::unique_ptr<gks::Workstation> gks::openCalcomp81WithSink(
    std::unique_ptr<TerminalByteSink> sink, Calcomp81Media media)
{
    return openCharacterTerminal(std::move(sink), std::make_unique<Calcomp81Protocol>(),
        calcomp81Grid(media));
}
