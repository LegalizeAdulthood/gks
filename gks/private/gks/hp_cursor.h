#pragma once

#include <gks/character_terminal.h>
#include <gks/hp2393a.h>
#include <gks/hp_graphics.h>

#include <utility>

namespace gks::hp
{
class CursorProtocol : public TerminalProtocol
{
public:
    CursorProtocol(Gipoint dimensions, hp2393a::StatusFormat statusFormat)
        : dimensions(dimensions), statusFormat(statusFormat) {}

    bool supportsRequests() const override { return true; }

    void pollInput(std::string &output) override
    {
        if (!graphicsInput || queuedTrigger || cursorReadPending)
        {
            return;
        }
        if (samplingCursor || hostCursorEcho || keyForPosition)
        {
            requestCursor(3, output);
        }
        else if (!keyDrivenCursor)
        {
            requestCursor(accessoryTrigger ? 33 : 4, output);
        }
    }

    void beginInput(const gks::InputPrompt &prompt, std::string &output) override
    {
        graphicsInput = gks::usesGraphicsCursor(prompt.function);
        strokeInput = prompt.function == GFN_REQUEST_STROKE;
        samplingCursor = prompt.continuous && prompt.mode == GSAMPLE;
        cursorEcho = prompt.echo == GECHO;
        accessoryTrigger = waitForAccessory(prompt);
        hostCursorEcho = tracksCursorWithoutTrigger(prompt);
        lastHostPosition.reset();
        keyDrivenCursor = !samplingCursor && (!cursorEcho || hostCursorEcho);
        cursorReadPending = false;
        queuedTrigger = false;
        keyForPosition.reset();
        if (!graphicsInput)
        {
            return;
        }
        if (prompt.initialPosition && hasPosition(*prompt.initialPosition))
        {
            output.append("\x1b*d");
            gks::hp::appendPosition(*prompt.initialPosition, output);
            output.push_back('O');
        }
        if (samplingCursor || keyDrivenCursor)
        {
            output.append(cursorEcho ? "\x1b*dK" : "\x1b*dL");
            if (hostCursorEcho && !samplingCursor)
            {
                requestCursor(3, output);
            }
        }
        else
        {
            requestCursor(accessoryTrigger ? 33 : 4, output);
        }
    }

    std::optional<gks::InputEvent> decodeInput(std::string &bytes, std::string &output) override
    {
        using gks::InputEventKind;
        if (!graphicsInput || (!bytes.empty() && (bytes.front() == '\x03' || bytes.front() == '\x1b')))
        {
            return gks::decodeTerminalKey(bytes);
        }
        if (std::exchange(queuedTrigger, false))
        {
            return gks::InputEvent{InputEventKind::Trigger, {}};
        }
        const bool pendingHostReport = hostCursorEcho && cursorReadPending && !bytes.empty()
            && (bytes.front() == '+' || bytes.front() == '-');
        if (keyDrivenCursor && !keyForPosition && !pendingHostReport)
        {
            return requestKeyPosition(bytes, output);
        }
        const std::optional<std::string> frame = gks::hp2393a::takeStatus(bytes, statusFormat);
        if (!frame)
        {
            return std::nullopt;
        }
        cursorReadPending = false;
        gks::hp2393a::releaseStatusEcho(output);
        const std::optional<gks::hp2393a::CursorStatus> cursor =
            gks::hp2393a::decodeCursorStatus(*frame, !samplingCursor && !keyDrivenCursor);
        if (!cursor || !hasPosition(cursor->position))
        {
            return gks::InputEvent{InputEventKind::Failed, {}};
        }

        if (samplingCursor || (hostCursorEcho && !keyForPosition))
        {
            if (!samplingCursor && lastHostPosition && (lastHostPosition->x == cursor->position.x
                    && lastHostPosition->y == cursor->position.y))
            {
                return gks::InputEvent{InputEventKind::Idle, {}};
            }
            lastHostPosition = cursor->position;
            return gks::InputEvent{InputEventKind::Position, cursor->position};
        }

        const Gint key = keyDrivenCursor ? *std::exchange(keyForPosition, std::nullopt) : cursor->key;
        if (key == 128 && !supportsExtendedSelect())
        {
            requestCursor(accessoryTrigger ? 33 : 4, output);
            return gks::InputEvent{InputEventKind::Idle, {}};
        }
        queuedTrigger = !strokeInput || key == '.';
        if (!queuedTrigger && !keyDrivenCursor)
        {
            requestCursor(accessoryTrigger ? 33 : 4, output);
        }
        return gks::InputEvent{InputEventKind::Position, cursor->position};
    }

    void endInput(std::string &output) override
    {
        if (graphicsInput && (cursorEcho || cursorReadPending))
        {
            output.append("\x1b*dL");
        }
        graphicsInput = false;
        cursorReadPending = false;
        keyForPosition.reset();
        queuedTrigger = false;
    }

protected:
    hp2393a::StatusFormat commandStatusFormat() const { return statusFormat; }
    virtual bool supportsExtendedSelect() const { return true; }
    virtual bool waitForAccessory([[maybe_unused]] const InputPrompt &prompt) const
    {
        return false;
    }
    virtual bool tracksCursorWithoutTrigger([[maybe_unused]] const InputPrompt &prompt) const
    {
        return false;
    }

    void interruptCursorRead() const
    {
        // Graphics and palette escape sequences cancel an armed cursor wait.
        cursorReadPending = false;
    }

    const Gipoint dimensions;

private:
    bool accessoryTrigger = false;
    void requestCursor(int parameter, std::string &output)
    {
        gks::hp2393a::appendStatusRequest(parameter, statusFormat, output);
        cursorReadPending = true;
    }

    bool hasPosition(const Gpoint &position) const
    {
        return position.x >= 0 && position.x <= dimensions.x - 1.0f
            && position.y >= 0 && position.y <= dimensions.y - 1.0f;
    }

    std::optional<gks::InputEvent> requestKeyPosition(std::string &bytes, std::string &output)
    {
        using gks::InputEventKind;
        const std::optional<gks::InputEvent> event = gks::decodeTerminalKey(bytes);
        if (!event || (event->kind != InputEventKind::Trigger
            && (event->kind != InputEventKind::Key || event->key < ' ' || event->key > '~')))
        {
            return event;
        }
        keyForPosition = event->kind == InputEventKind::Trigger ? '.' : event->key;
        if (!cursorReadPending)
        {
            requestCursor(3, output);
        }
        return gks::InputEvent{InputEventKind::Idle, {}};
    }

    const gks::hp2393a::StatusFormat statusFormat;
    bool graphicsInput = false;
    bool strokeInput = false;
    bool keyDrivenCursor = false;
    bool samplingCursor = false;
    bool cursorEcho = false;
    bool hostCursorEcho = false;
    std::optional<Gpoint> lastHostPosition;
    bool queuedTrigger = false;
    mutable bool cursorReadPending = false;
    std::optional<Gchar> keyForPosition;
};
}
