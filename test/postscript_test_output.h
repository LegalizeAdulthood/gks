#pragma once

#include <gks/postscript.h>

#include <algorithm>
#include <limits>
#include <ostream>
#include <streambuf>
#include <string>

namespace postscript_test
{
class OutputState : public std::streambuf
{
public:
    std::string bytes;
    std::streamsize remaining = std::numeric_limits<std::streamsize>::max();
    bool failFlush = false;
    bool failClose = false;
    bool closed = false;

protected:
    std::streamsize xsputn(const char *data, std::streamsize size) override
    {
        const std::streamsize written = std::min(size, remaining);
        remaining -= written;
        bytes.append(data, static_cast<std::size_t>(written));
        return written;
    }

    int_type overflow(int_type data) override
    {
        if (traits_type::eq_int_type(data, traits_type::eof()))
        {
            return traits_type::not_eof(data);
        }
        const char value = traits_type::to_char_type(data);
        return xsputn(&value, 1) ? data : traits_type::eof();
    }

    int sync() override { return failFlush ? -1 : 0; }
};

class ScriptedOutput : public gks::PostScriptOutput
{
public:
    explicit ScriptedOutput(OutputState &state) : state(state), output(&state) {}

    std::ostream &stream() override { return output; }

    bool close() override
    {
        state.closed = true;
        return !state.failClose;
    }

private:
    OutputState &state;
    std::ostream output;
};
}
