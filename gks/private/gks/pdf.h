#pragma once

#include <gks/file_escapes.h>
#include <gks/file_output.h>
#include <gks/file_stroke_style.h>
#include <gks/workstation.h>

namespace gks
{
std::optional<Glimit> setPdfPageSize(Workstation &workstation,
    const Gpagesize &size, const Glimit *viewport);
std::optional<Glimit> setPdfOrientation(Workstation &workstation,
    const Gpageorientation &orientation, const Glimit *viewport);
std::optional<Glimit> setPdfPlacement(Workstation &workstation,
    const Gpageplacement &placement, const Glimit *viewport);
bool setPdfBackground(Workstation &workstation, Gpagebackground background);
void selectPdfStrokeStyle(Workstation &workstation, const FileStrokeStyle &style);
std::unique_ptr<Workstation> openPdf(const Gconn *connection);
std::unique_ptr<Workstation> openPdfOutput(std::unique_ptr<FileOutput> output,
    bool landscape = false, bool grayscale = false, bool compression = false);
}
