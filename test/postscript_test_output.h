#pragma once

#include <gks/postscript.h>

#include <algorithm>
#include <limits>
#include <ostream>
#include <streambuf>
#include <string>
#include <string_view>

namespace postscript_test
{
inline Gint setPageSize(Gint wsId, const Gpagesize &size)
{
    Gescin input{};
    input.workstation = {wsId, &size, sizeof(size)};
    return gescape(GESC_SET_PAGE_SIZE, &input, 0, nullptr, nullptr);
}

class OutputState : public std::streambuf
{
public:
    std::string bytes;
    std::streamsize remaining = std::numeric_limits<std::streamsize>::max();
    std::string_view failOnPrefix;
    bool failFlush = false;
    bool failClose = false;
    bool closed = false;

protected:
    std::streamsize xsputn(const char *data, std::streamsize size) override
    {
        if (!failOnPrefix.empty()
            && std::string_view(data, static_cast<std::size_t>(size)).substr(0, failOnPrefix.size())
                == failOnPrefix)
        {
            return 0;
        }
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
