#pragma once

#include <gks/workstation.h>

#include <string>
#include <string_view>

namespace gks
{
class TerminalByteSink
{
public:
    virtual ~TerminalByteSink() = default;
    virtual bool write(std::string_view bytes) = 0;
};

class TerminalProtocol
{
public:
    virtual ~TerminalProtocol() = default;
    virtual void open(std::string &output) = 0;
    virtual void polyline(const std::vector<Gpoint> &devicePoints, Gint lineType,
        Gint colorIndex, std::string &output) = 0;
    virtual void clear(std::string &output) = 0;
    virtual void close(std::string &output) = 0;
};

std::unique_ptr<Workstation> openCharacterTerminal(
    std::unique_ptr<TerminalByteSink> sink, std::unique_ptr<TerminalProtocol> protocol);
std::unique_ptr<TerminalByteSink> openTerminalByteStream(const Gconn *connection);
}
