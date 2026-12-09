#pragma once

#include <gks/gkserror.h>
#include <gks/terminal_escapes.h>

#include <string>

namespace gks
{
class TerminalByteSink;

class PhysicalHardcopy
{
public:
    virtual ~PhysicalHardcopy() = default;
    // Validate without issuing commands or consuming pending output.
    virtual GError validateHardcopy(const Ghardcopy &request) const = 0;
    virtual GError hardcopy(const Ghardcopy &request, Ghardcopyresult &result) = 0;
};

class TerminalHardcopy
{
public:
    virtual ~TerminalHardcopy() = default;
    virtual GError validateCopy(const TerminalByteSink &sink, const Ghardcopy &request) const = 0;
    virtual GError copyPicture(TerminalByteSink &sink, const Ghardcopy &request,
        Ghardcopyresult &result, std::string &queuedInput) = 0;
};
}
