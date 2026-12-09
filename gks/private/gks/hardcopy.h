#pragma once

#include <gks/gkserror.h>
#include <gks/terminal_escapes.h>

namespace gks
{
class PhysicalHardcopy
{
public:
    virtual ~PhysicalHardcopy() = default;
    // Validate without issuing commands or consuming pending output.
    virtual GError validateHardcopy(const Ghardcopy &request) const = 0;
    virtual GError hardcopy(const Ghardcopy &request, Ghardcopyresult &result) = 0;
};
}
