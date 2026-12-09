#pragma once

#include <gks/tek.h>
#include <gks/workstation.h>

namespace gks
{
class TerminalByteSink;

enum class TekGinDevice { Keyboard, Thumbwheels, Tablet0, Tablet1, Mouse };

Gintlist tekColorLineTypes(Gwstype type);
Gintlist tekColorMarkerTypes(Gwstype type);
Gtxfac tekColorTextFacilities(Gwstype type);
GError copyTekPixels(Workstation &display, const Gpixelcopy &request, bool &changed);
GError setTekNativeView(Workstation &workstation, const Gteknativeview &view);
GError setTekGinControls(Workstation &workstation, const Gtekgincontrols &controls);
bool tekSupportsNativeRubberBand(Gwstype type);
bool tekSupportsSegmentHighlighting(Gwstype type);
bool tekSupportsSegmentCopy(Gwstype type);
std::unique_ptr<Workstation> openTekColorWithGinDevice(
    std::unique_ptr<TerminalByteSink> sink, Gwstype type, TekGinDevice device);

std::unique_ptr<Workstation> openTekColorForModel(const Gconn *connection, Gwstype type);
std::unique_ptr<Workstation> openTekColorPreservingWithSink(
    std::unique_ptr<TerminalByteSink> sink, Gwstype type);
}
