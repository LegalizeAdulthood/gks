#pragma once

#include <gks/workstation.h>

#include <cgm/reader.h>

namespace gks
{
struct CgmReadDiagnostic
{
    cgm::ReadErrorKind kind;
    cgm::ReadLocation location;
    std::optional<cgm::ElementId> element;
};

std::optional<CgmReadDiagnostic> cgmReadDiagnostic(const Workstation &workstation);
std::unique_ptr<Workstation> openCgmInputStream(std::unique_ptr<std::istream> stream,
    cgm::Encoding encoding, const cgm::ReadLimits &limits = {});
std::unique_ptr<Workstation> openCgmBinaryInput(const Gconn *connection);
std::unique_ptr<Workstation> openCgmClearTextInput(const Gconn *connection);
}
