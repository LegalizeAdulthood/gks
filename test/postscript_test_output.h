#pragma once

#include <gks/file_escapes.h>
#include <gks/postscript.h>

#include <algorithm>
#include <limits>
#include <ostream>
#include <streambuf>
#include <string>
#include <string_view>

namespace postscript_test
{
template<typename Payload>
Gint fileEscape(Gint wsId, Gint function, const Payload &payload)
{
    Gescin input{};
    input.workstation = {wsId, &payload, sizeof(payload)};
    return gescape(function, &input, 0, nullptr, nullptr);
}

inline Gint setPageSize(Gint wsId, const Gpagesize &size)
{
    return fileEscape(wsId, GESC_SET_PAGE_SIZE, size);
}

inline Gint setOrientation(Gint wsId, Gpageorientation orientation)
{
    return fileEscape(wsId, GESC_SET_PAGE_ORIENTATION, orientation);
}

inline Gint setPlacement(Gint wsId, const Gpageplacement &placement)
{
    return fileEscape(wsId, GESC_SET_PAGE_PLACEMENT, placement);
}

inline Gint setBackground(Gint wsId, Gpagebackground background)
{
    return fileEscape(wsId, GESC_SET_PAGE_BACKGROUND, background);
}

inline Gint setLineCap(Gint wsId, Gfilelinecap cap)
{
    return fileEscape(wsId, GESC_SET_LINE_CAP, cap);
}

inline Gint setLineJoin(Gint wsId, Gfilelinejoin join)
{
    return fileEscape(wsId, GESC_SET_LINE_JOIN, join);
}

inline Gint setMiterLimit(Gint wsId, Gfilemiterlimit limit)
{
    return fileEscape(wsId, GESC_SET_MITER_LIMIT, limit);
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
