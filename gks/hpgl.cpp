#include <gks/hpgl.h>

#include <utility>

namespace
{
class HpglProtocol : public gks::TerminalProtocol
{
public:
    void open(std::string &output) override { output.append("IN;PU;PA;"); }

    void polyline([[maybe_unused]] const std::vector<Gpoint> &devicePoints,
        [[maybe_unused]] Gint lineType, [[maybe_unused]] Gint colorIndex,
        [[maybe_unused]] std::string &output, [[maybe_unused]] Gfloat widthScale) override {}

    void clear([[maybe_unused]] std::string &output) override {}
    void close(std::string &output) override { output.append("PU;SP0;"); }
    void resynchronize(std::string &output) override { open(output); }
};
} // namespace

std::unique_ptr<gks::Workstation> gks::openHpgl(const Gconn *connection)
{
    if (!connection)
    {
        return nullptr;
    }
    constexpr std::string_view prefix = "paper=";
    const std::string_view selection(connection);
    HpglPaper paper = HpglPaper::A;
    if (selection.substr(0, prefix.size()) == prefix)
    {
        const std::size_t separator = selection.find(':');
        const std::string_view name = selection.substr(prefix.size(), separator - prefix.size());
        if (separator == std::string_view::npos)
        {
            return nullptr;
        }
        if (name == "A4") { paper = HpglPaper::A4; }
        else if (name == "B") { paper = HpglPaper::B; }
        else if (name == "A3") { paper = HpglPaper::A3; }
        else if (name != "A") { return nullptr; }
        connection += separator + 1;
    }
    return openHpglWithSink(openTerminalByteStream(connection), paper);
}

std::unique_ptr<gks::Workstation> gks::openHpglWithSink(
    std::unique_ptr<TerminalByteSink> sink, HpglPaper paper)
{
    return openCharacterTerminal(std::move(sink), std::make_unique<HpglProtocol>(), hpglRaster(paper));
}
