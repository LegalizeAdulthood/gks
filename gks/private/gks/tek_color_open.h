#pragma once

#include <gks/workstation.h>

namespace gks
{
class TerminalByteSink;

bool tekSupportsNativeRubberBand(Gwstype type);

std::unique_ptr<Workstation> openTekColorForModel(const Gconn *connection, Gwstype type);
std::unique_ptr<Workstation> openTekColorPreservingWithSink(
    std::unique_ptr<TerminalByteSink> sink, Gwstype type);
}
