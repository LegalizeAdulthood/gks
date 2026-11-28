#include <gks/character_terminal.h>
#include <gks/hp2623a.h>
#include <gks/hp_graphics.h>

namespace
{
class Hp2623aProtocol : public gks::TerminalProtocol
{
public:
    explicit Hp2623aProtocol(gks::hp2393a::StatusFormat format) : statusFormat(format) {}

    void open(std::string &output) override { output.append(gks::hp::showGraphics); }
    void clear(std::string &output) override { output.append(gks::hp::clearGraphics); }
    void close(std::string &output) override { output.append(gks::hp::hideGraphics); }

    void resynchronize(std::string &output) override { open(output); }

    void outputCompleted(bool written) override
    {
        pointBatch.reset();
        drawingMode.outputCompleted(written);
        linePattern.outputCompleted(written);
        labelSize.outputCompleted(written);
        labelDirection.outputCompleted(written);
        labelDefaults.outputCompleted(written);
    }

    void polyline(const std::vector<Gpoint> &devicePoints, Gint lineType, Gint colorIndex,
        std::string &output, [[maybe_unused]] Gfloat widthScale) override
    {
        pointBatch.reset();
        selectDrawing(colorIndex, gks::hp::linePattern(lineType) - '0', output);
        gks::hp::appendVector(devicePoints, output);
    }

    bool drawMarker(const Gpoint &deviceCenter, Gint type, Gint colorIndex,
        std::string &output) override
    {
        if (type != GMK_DOT)
        {
            return false;
        }
        appendDot(deviceCenter, colorIndex, output);
        return true;
    }

    bool supportsStrokeText() const override { return true; }

    bool graphicText(const gks::Text &text, const Gtran &transform, Gextent &extent,
        std::string *output) const override
    {
        const std::optional<gks::hp::NativeLabel> label = gks::hp::realizeLabel(text, transform, extent);
        if (!label)
        {
            return false;
        }
        if (output)
        {
            std::string parameters;
            selectMode(text.colorIndex == 0 ? '1' : '2', parameters);
            selectPattern(1, parameters);
            if (labelSize.select(label->size))
            {
                parameters.append(std::to_string(label->size)).push_back('m');
            }
            if (labelDirection.select(label->orientation))
            {
                parameters.append(std::to_string(label->orientation)).push_back('n');
            }
            if (labelDefaults.select(true))
            {
                parameters.append("p1q");
            }
            gks::hp::appendModeCommand(parameters, *output);
            gks::hp::appendLabel(label->origin, text.string, *output);
        }
        return true;
    }

private:
    void appendDot(const Gpoint &point, Gint colorIndex, std::string &output)
    {
        if (pointBatch && pointBatch->end == output.size() && pointBatch->color == colorIndex)
        {
            if (pointBatch->multiple)
            {
                output.back() = ' ';
            }
            else
            {
                output.resize(pointBatch->start);
                selectDrawing(colorIndex, 11, output);
                output.append("\x1b*pfb");
                gks::hp::appendPosition(pointBatch->first, output);
                output.push_back(' ');
                pointBatch->multiple = true;
            }
            gks::hp::appendPosition(point, output);
            output.push_back('Z');
            pointBatch->end = output.size();
            return;
        }

        selectDrawing(colorIndex, 1, output);
        const std::size_t start = output.size();
        output.append("\x1b*pfa");
        gks::hp::appendPosition(point, output);
        output.push_back('D');
        pointBatch = PointBatch{point, colorIndex, start, output.size(), false};
    }

    void selectDrawing(Gint colorIndex, int pattern, std::string &output) const
    {
        std::string parameters;
        selectMode(colorIndex == 0 ? '1' : '2', parameters);
        selectPattern(pattern, parameters);
        gks::hp::appendModeCommand(parameters, output);
    }

    void selectMode(char mode, std::string &parameters) const
    {
        if (drawingMode.select(mode))
        {
            parameters.push_back(mode);
            parameters.push_back('a');
        }
    }

    void selectPattern(int pattern, std::string &parameters) const
    {
        if (linePattern.select(pattern))
        {
            parameters.append(std::to_string(pattern)).push_back('b');
        }
    }

    const gks::hp2393a::StatusFormat statusFormat;
    mutable gks::TerminalAttribute<char> drawingMode;
    mutable gks::TerminalAttribute<int> linePattern;
    mutable gks::TerminalAttribute<int> labelSize;
    mutable gks::TerminalAttribute<int> labelDirection;
    mutable gks::TerminalAttribute<bool> labelDefaults;
    struct PointBatch
    {
        Gpoint first;
        Gint color;
        std::size_t start;
        std::size_t end;
        bool multiple;
    };
    std::optional<PointBatch> pointBatch;
};
}

bool gks::hp2623a::checkStatus(TerminalByteSink &sink, Report report, hp2393a::StatusFormat format)
{
    if (!sink.supportsRead())
    {
        return false;
    }
    const std::optional<std::string> reply =
        hp2393a::readStatus(sink, static_cast<int>(report), format, true);
    switch (report)
    {
    case Report::Identity: return reply == "2623A";
    case Report::Display: return reply == "+00000,+00000,+00511,+00389,00002.,00002.";
    case Report::Shading: return reply == "1,8,8";
    }
    return false;
}

std::unique_ptr<gks::Workstation> gks::openHp2623a(const Gconn *connection)
{
    const hp2393a::StatusFormat format = hp2393a::parseStatusFormat(connection);
    return openHp2623aWithSink(openTerminalByteStream(connection), format);
}

std::unique_ptr<gks::Workstation> gks::openHp2623aWithSink(std::unique_ptr<TerminalByteSink> sink,
    hp2393a::StatusFormat format)
{
    return openCharacterTerminal(std::move(sink), std::make_unique<Hp2623aProtocol>(format),
        Gipoint{hp2623aWidth, hp2623aHeight});
}
