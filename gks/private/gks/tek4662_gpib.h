#pragma once

#include <gks/tek4662.h>

namespace gks
{
class Tek4662GpibController
{
public:
    virtual ~Tek4662GpibController() = default;
    virtual bool listen(Guint address, std::optional<Guint> secondary) = 0;
    virtual bool write(std::string_view data, bool eoi) = 0;
    virtual bool unaddress() = 0;
    virtual bool talk(Guint address) = 0;
    virtual TerminalReadResult read(char *bytes, std::size_t capacity, bool wait) = 0;
    virtual bool servicePending(Guint address) = 0;
    virtual bool serialPoll(Guint address) = 0;
};

struct Tek4662GpibPoint
{
    Gpoint position;
    bool complete;
    bool valid;
    bool endOfCall;
};

Tek4662GpibPoint takeTek4662GpibPoint(std::string &bytes);

std::unique_ptr<TerminalByteSink> openTek4662GpibStream(
    std::unique_ptr<Tek4662GpibController> controller, Guint address, bool msa);
std::unique_ptr<Workstation> openTek4662WithController(
    std::unique_ptr<Tek4662GpibController> controller, Guint address, bool msa,
    Tek4662Setup setup = {});
} // namespace gks
