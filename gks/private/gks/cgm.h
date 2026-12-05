#pragma once

#include <gks/file_output.h>
#include <gks/workstation.h>

#include <cgm/cgm.h>

namespace gks
{
constexpr Gint cgmExtent = 32767;
constexpr Gint cgmColorCount = 256;
Gcobundl realizeCgmColor(const Gcobundl &color);
bool nameNextCgmPicture(Workstation &workstation, const Gchar *name);
std::unique_ptr<Workstation> openCgmBinary(const Gconn *connection);
std::unique_ptr<Workstation> openCgmClearText(const Gconn *connection);
std::unique_ptr<Workstation> openCgmOutput(std::unique_ptr<FileOutput> output,
    cgm::Encoding encoding);
}
