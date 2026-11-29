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
};

std::unique_ptr<TerminalByteSink> openTek4662GpibStream(
    std::unique_ptr<Tek4662GpibController> controller, Guint address, bool msa);
std::unique_ptr<Workstation> openTek4662WithController(
    std::unique_ptr<Tek4662GpibController> controller, Guint address, bool msa,
    Tek4662Setup setup = {});
} // namespace gks
