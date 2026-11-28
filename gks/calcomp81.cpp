#include <gks/calcomp81.h>

#include <array>
#include <utility>

namespace
{
class Calcomp81Protocol : public gks::TerminalProtocol
{
public:
    void open(std::string &output) override { output.append("L0,5 H F0 0/0K "); }

    void polyline(const std::vector<Gpoint> &devicePoints, [[maybe_unused]] Gint lineType,
        [[maybe_unused]] Gint color, std::string &output, [[maybe_unused]] Gfloat width) override
    {
        if (devicePoints.size() < 2)
        {
            return;
        }
        move(devicePoints.front(), output);
        output.append("I ");
        for (std::size_t index = 1; index < devicePoints.size(); ++index)
        {
            move(devicePoints[index], output);
        }
        output.append("H ");
    }

    void outputCompleted([[maybe_unused]] bool written) override { position.reset(); }

    void clear([[maybe_unused]] std::string &output) override {}
    void close(std::string &output) override { output.append("H F0 "); }
    void resynchronize(std::string &output) override { open(output); }

private:
    void move(Gpoint point, std::string &output) const
    {
        const std::array<Gint, 2> address{static_cast<Gint>(point.x), static_cast<Gint>(point.y)};
        if (position == address)
        {
            return;
        }
        if (!position || (*position)[0] != address[0])
        {
            output.append(std::to_string(address[0]));
        }
        output.push_back('/');
        if (!position || (*position)[1] != address[1])
        {
            output.append(std::to_string(address[1]));
        }
        output.append("K ");
        position = address;
    }

    mutable std::optional<std::array<Gint, 2>> position;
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
