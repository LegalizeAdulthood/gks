#pragma once

#include <gks/character_terminal.h>

namespace gks
{
enum class PrinterFlow { None, XonXoff, RtsCts };

using PrinterSerialOpener = std::function<std::unique_ptr<TerminalByteSink>(
    std::string_view port, PrinterFlow flow, bool eightBit)>;

std::unique_ptr<TerminalByteSink> openPrinterSerialPort(std::string_view path,
    PrinterFlow flow, bool eightBit);
std::unique_ptr<TerminalByteSink> openPrinterByteStream(const Gconn *connection,
    const PrinterSerialOpener &openSerial, bool eightBit);
}
