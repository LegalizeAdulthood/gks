#include <gks/hpgl.h>

#include <cmath>

#include <utility>

namespace
{
Gint closestPen(const Gcobundl &color)
{
    Gint best = 1;
    Gfloat smallest = 4;
    for (Gint slot = 1; slot < static_cast<Gint>(gks::hpglColors.size()); ++slot)
    {
        const Gcobundl ink = gks::hpglColors[slot];
        const Gfloat red = ink.red - color.red;
        const Gfloat green = ink.green - color.green;
        const Gfloat blue = ink.blue - color.blue;
        const Gfloat distance = red * red + green * green + blue * blue;
        if (distance < smallest)
        {
            best = slot;
            smallest = distance;
        }
    }
    return best;
}

class HpglProtocol : public gks::TerminalProtocol
{
public:
    void open(std::string &output) override { output.append("IN;PU;PA;"); }

    void polyline(const std::vector<Gpoint> &devicePoints, [[maybe_unused]] Gint lineType,
        Gint colorIndex, std::string &output, [[maybe_unused]] Gfloat widthScale) override
    {
        if (devicePoints.size() < 2 || !preparePen(colorIndex, output))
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

    void setColor(Gint index, const Gcobundl &color,
        [[maybe_unused]] std::string &output) override
    {
        if (index > 0 && index < static_cast<Gint>(inkSlots.size()))
        {
            inkSlots[index] = closestPen(color);
        }
    }

    void outputCompleted(bool written) override { selectedPen.outputCompleted(written); }

    void clear([[maybe_unused]] std::string &output) override {}
    void close(std::string &output) override { output.append("PU;SP0;"); }
    void resynchronize(std::string &output) override { open(output); }

private:
    bool preparePen(Gint color, std::string &output) const
    {
        if (color <= 0 || color >= static_cast<Gint>(inkSlots.size()))
        {
            return false;
        }
        const Gint slot = inkSlots[color];
        if (selectedPen.select(slot))
        {
            output.append("SP").append(std::to_string(slot)).push_back(';');
        }
        return true;
    }

    std::array<Gint, gks::hpglColors.size()> inkSlots{0, 1, 2, 3, 4, 5, 6};
    mutable gks::TerminalAttribute<Gint> selectedPen;

    static void appendPoint(Gpoint point, std::string &output)
    {
        output.append(std::to_string(std::lround(point.x)));
        output.push_back(',');
        output.append(std::to_string(std::lround(point.y)));
    }
};
} // namespace

Gcobundl gks::realizeHpglInk(const Gcobundl &color)
{
    return hpglColors[closestPen(color)];
}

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
