#pragma once

#include <gks/gks.h>
#include <gks/gkserror.h>

namespace gks
{
enum class InputEventKind { Position, Key, Trigger, Break, Closed, Failed };
enum class RequestResult { Completed, Break, Closed, Failed };

struct InputPrompt
{
    Gesw echo;
    Glimit area;
};

struct InputEvent
{
    InputEventKind kind;
    Gpoint position;
    Gchar key{};
};

// Device coordinates use the same upward axis as workstation output.
Gloc mapInputPosition(Gint wsId, const Gpoint &position);

class InputInteraction
{
public:
    InputInteraction(Gint wsId, GFunction function);
    ~InputInteraction();

    InputInteraction(const InputInteraction &) = delete;
    InputInteraction &operator=(const InputInteraction &) = delete;

    Gint status() const { return result; }

private:
    Gint previous;
    Gint result = GERROR_NONE;
};

class RequestInput
{
public:
    virtual ~RequestInput() = default;
    virtual bool begin(const InputPrompt &prompt) = 0;
    virtual InputEvent read() = 0;
    virtual void end() = 0;
};

template<typename Reset, typename Accept>
RequestResult runInputRequest(RequestInput &input, const InputPrompt &prompt,
    const Reset &reset, const Accept &accept)
{
    reset();
    struct Cleanup
    {
        RequestInput &input;
        ~Cleanup() { input.end(); }
    } cleanup{input};
    if (!input.begin(prompt))
    {
        return RequestResult::Failed;
    }
    for (;;)
    {
        const InputEvent event = input.read();
        switch (event.kind)
        {
        case InputEventKind::Break: return RequestResult::Break;
        case InputEventKind::Closed: return RequestResult::Closed;
        case InputEventKind::Failed: return RequestResult::Failed;
        default: break;
        }
        if (accept(event))
        {
            return RequestResult::Completed;
        }
    }
}
}
