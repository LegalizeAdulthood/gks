#include <gks/character_terminal.h>
#include <gks/whizzard.h>
#include <gks/whizzard_wire.h>

#include <cmath>
#include <initializer_list>

namespace
{
using namespace gks::whizzard;

void command(std::string &output, std::initializer_list<unsigned> groups)
{
    std::string payload;
    for (unsigned group : groups)
    {
        appendGroup(payload, group);
    }
    appendCommand(output, payload);
}

class WhizzardProtocol : public gks::TerminalProtocol
{
public:
    explicit WhizzardProtocol(gks::WhizzardGeometry geometry) : geometry(geometry) {}

    void open(std::string &output) override
    {
        resynchronize(output);
        clear(output);
    }

    void resynchronize(std::string &output) override
    {
        output += terminalMode;
        command(output, {4, 0x3e, 0x1f, 2, 0x3e, 1, 1});
    }

    void clear(std::string &output) override
    {
        // Delete the display lists, then erase and repaint the now empty screen.
        command(output, {7, 0x3e, 0x18});
    }

    void close(std::string &output) override
    {
        command(output, {4});
    }

    void polyline([[maybe_unused]] const std::vector<Gpoint> &points,
        [[maybe_unused]] Gint lineType, [[maybe_unused]] Gint colorIndex,
        [[maybe_unused]] std::string &output, [[maybe_unused]] Gfloat widthScale) override
    {
    }

private:
    const gks::WhizzardGeometry geometry;
};
}

Gipoint gks::WhizzardGeometry::vectorAddress(Gpoint point) const
{
    return {(static_cast<Gint>(std::lround(point.x)) - width / 2) * pitch,
        (static_cast<Gint>(std::lround(point.y)) - height / 2) * pitch};
}

std::unique_ptr<gks::Workstation> gks::openWhizzard(const Gconn *connection)
{
    return openWhizzardWithSink(openTerminalByteStream(connection));
}

std::unique_ptr<gks::Workstation> gks::openWhizzard1280(const Gconn *connection)
{
    return openWhizzardWithSink(openTerminalByteStream(connection), whizzard1280);
}

std::unique_ptr<gks::Workstation> gks::openWhizzardWithSink(
    std::unique_ptr<gks::TerminalByteSink> sink, WhizzardGeometry geometry)
{
    return openCharacterTerminal(std::move(sink), std::make_unique<WhizzardProtocol>(geometry));
}
