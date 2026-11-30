#pragma once

#include <gks/character_terminal.h>

namespace gks
{
class Hp1350aSerialSink : public TerminalByteSink
{
public:
    virtual bool waitForMemoryCommand() = 0;
};

std::unique_ptr<Hp1350aSerialSink> openHp1350aSerialPort(std::string_view path);
bool writeHp1350aSerialCommands(Hp1350aSerialSink &port, std::string_view bytes);
}
