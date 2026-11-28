#include <gks/hpgl.h>

#include <cmath>

#include <utility>

namespace
{
class HpglProtocol : public gks::TerminalProtocol
{
public:
    void open(std::string &output) override { output.append("IN;PU;PA;"); }

    void polyline(const std::vector<Gpoint> &devicePoints, [[maybe_unused]] Gint lineType,
        [[maybe_unused]] Gint colorIndex, std::string &output,
        [[maybe_unused]] Gfloat widthScale) override
    {
        if (devicePoints.size() < 2)
        {
            return;
        }
        output.append("PA");
        appendPoint(devicePoints.front(), output);
        output.append(";PD");
        appendPoint(devicePoints[1], output);
        for (std::size_t index = 2; index < devicePoints.size(); ++index)
        {
            // Keep coordinate lists short without lifting the pen between them.
            output.append((index - 1) % 16 == 0 ? ";PA" : ",");
            appendPoint(devicePoints[index], output);
        }
        output.append(";PU;");
    }

    void clear([[maybe_unused]] std::string &output) override {}
    void close(std::string &output) override { output.append("PU;SP0;"); }
    void resynchronize(std::string &output) override { open(output); }

private:
    static void appendPoint(Gpoint point, std::string &output)
    {
        output.append(std::to_string(std::lround(point.x)));
        output.push_back(',');
        output.append(std::to_string(std::lround(point.y)));
    }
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
