#pragma once

#include <gks/hp1351a.h>
#include <gks/hp135x_markers.h>
#include <gks/terminal_escapes.h>
#include <gks/workstation.h>

#include <functional>

namespace gks
{
class TerminalByteSink;

inline constexpr Gipoint hp1350aRaster{1023, 1024};
inline constexpr Gipoint hp1351aRaster{1021, 1021};
inline constexpr Gint hp1350aMaxLineWidth = 8;

Gtxfac hp1351aTextFacilities();
Gcobundl realizeHp1350aColor(const Gcobundl &color);
Gcobundl realizeHp135xOpenColor(const Workstation &display, Gint index, const Gcobundl &color);
std::optional<Ghp135xpresentation> hp135xPresentation(const Workstation &display);
GError setHp135xPicture(Workstation &display, const Ghp135xpicture &request);
GError setHp135xPresentation(Workstation &display, const Ghp135xpresentation &presentation);

std::unique_ptr<Workstation> openHp1350a(const Gconn *connection);
std::unique_ptr<Workstation> openHp1351a(const Gconn *connection);
enum class Hp1351aRom { Standard, AlternateAscii, Unknown };
enum class Hp1351aIntensity { Monochrome, BinaryZ, AuxiliarySpeed, FileSpeed };
enum class Hp135xColorMode { Monochrome, File, Auxiliary };

struct Hp1351aOptions
{
    Hp1351aRom rom = Hp1351aRom::Standard;
    Hp1351aIntensity intensity = Hp1351aIntensity::Monochrome;
    Hp135xColorMode color = Hp135xColorMode::Monochrome;
    Gint blinkOutputs = 0;
    unsigned refreshLimitUs = 0;
    bool lineSync = false;
};

std::unique_ptr<Workstation> openHp1351aWithSink(std::unique_ptr<TerminalByteSink> sink,
    Hp1351aOptions options = {});
std::unique_ptr<Workstation> openHp1350aWithSink(std::unique_ptr<TerminalByteSink> sink,
    Hp1351aOptions options = {});

bool patchHp135xResidentImage(Workstation &display, Gint id,
    const std::function<void(Workstation &)> &draw);
}
