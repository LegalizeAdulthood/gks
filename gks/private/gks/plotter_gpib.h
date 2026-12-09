#pragma once

#include <gks/character_terminal.h>

namespace gks
{
class GpibListener
{
public:
    virtual ~GpibListener() = default;
    virtual bool listen(Guint address, std::optional<Guint> secondary) = 0;
    virtual bool write(std::string_view data, bool eoi) = 0;
    virtual bool unaddress() = 0;
};

bool writeGpibRecord(GpibListener &controller, Guint address,
    std::optional<Guint> secondary, std::string_view bytes);

enum class HpglPaper;
struct Hp1351aOptions;
std::unique_ptr<Workstation> openHpglWithGpib(std::unique_ptr<GpibListener> controller,
    Guint address, HpglPaper paper);
std::unique_ptr<Workstation> openHp1350aWithGpib(std::unique_ptr<GpibListener> controller,
    Guint address, const Hp1351aOptions &options);
std::unique_ptr<Workstation> openHp1351aWithGpib(std::unique_ptr<GpibListener> controller,
    Guint address, const Hp1351aOptions &options);

// Format 1 channels as expressed in the Tektronix 4051 BASIC interface.
// The backend maps the function channels to its bus's addressing API.
enum class Tek4663GpibChannel { Text, Draw, Move, Command };

struct Tek4663GpibTransfer
{
    std::optional<Guint> secondary;
    bool eoi;
};

std::optional<Tek4663GpibTransfer> tek4663GpibTransfer(Guint address,
    Tek4663GpibChannel channel);
}
