#pragma once

#include <gks/request_input.h>

#include <ostream>

namespace gks
{
inline void PrintTo(InputEventKind kind, std::ostream *output)
{
    const char *name = "";
    switch (kind)
    {
    case InputEventKind::Position: name = "Position"; break;
    case InputEventKind::Key: name = "Key"; break;
    case InputEventKind::Choice: name = "Choice"; break;
    case InputEventKind::Valuator: name = "Valuator"; break;
    case InputEventKind::CursorLeft: name = "CursorLeft"; break;
    case InputEventKind::CursorRight: name = "CursorRight"; break;
    case InputEventKind::Trigger: name = "Trigger"; break;
    case InputEventKind::Break: name = "Break"; break;
    case InputEventKind::Closed: name = "Closed"; break;
    case InputEventKind::Failed: name = "Failed"; break;
    case InputEventKind::Idle: name = "Idle"; break;
    }
    *output << name;
}
}
