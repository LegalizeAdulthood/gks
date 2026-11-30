#pragma once

#include <gks/character_terminal.h>

namespace gks
{
class Hp1350aSerialSink : public TerminalByteSink
{
public:
    virtual bool waitForMemoryCommand() = 0;
};

class Hp1351aSerialSink : public Hp1350aSerialSink
{
public:
    virtual bool resetInterface() = 0;
    virtual bool waitForCts() = 0;
};

std::unique_ptr<Hp1350aSerialSink> openHp1350aSerialPort(std::string_view path);
std::unique_ptr<Hp1351aSerialSink> openHp1351aSerialPort(std::string_view path);
bool writeHp1351aSerialCommands(Hp1351aSerialSink &port, std::string_view bytes);
bool writeHp1350aSerialCommands(Hp1350aSerialSink &port, std::string_view bytes);
}
