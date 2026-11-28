#pragma once

#include <gks/aed_wire.h>
#include <gks/character_terminal.h>

#include <cmath>
#include <utility>

namespace gks::aed
{
class CursorInput
{
public:
    explicit CursorInput(Gipoint dimensions) : raster(dimensions) {}

    void begin(const InputPrompt &prompt, std::string &output)
    {
        graphics = usesGraphicsCursor(prompt.function);
        stroke = prompt.function == GFN_REQUEST_STROKE;
        echo = graphics && prompt.echo == GECHO;
        area = prompt.area;
        if (!graphics)
        {
            return;
        }
        if (echo && prompt.initialPosition && inRaster(*prompt.initialPosition))
        {
            output.push_back('p');
            appendPoint(output, {static_cast<Gint>(std::lround(prompt.initialPosition->x)),
                static_cast<Gint>(std::lround(prompt.initialPosition->y))});
        }
        armEcho(output);
    }

    std::optional<InputEvent> decode(std::string &bytes, std::string &output)
    {
        if (!graphics)
        {
            return decodeTerminalKey(bytes);
        }
        if (std::exchange(trigger, false))
        {
            return InputEvent{InputEventKind::Trigger, {}};
        }
        if (!key)
        {
            const std::optional<InputEvent> event = decodeTerminalKey(bytes);
            if (!event || (event->kind != InputEventKind::Trigger &&
                (event->kind != InputEventKind::Key || event->key < ' ' || event->key > '~')))
            {
                return event;
            }
            key = event->kind == InputEventKind::Trigger ? '.' : event->key;
            output.push_back(echo ? 'j' : 'q');
            return InputEvent{InputEventKind::Idle, {}};
        }
        if (bytes.size() < 3)
        {
            return std::nullopt;
        }
        const Gipoint device = *decodePoint(std::string_view(bytes).substr(0, 3));
        bytes.erase(0, 3);
        const Gchar selected = *std::exchange(key, std::nullopt);
        const std::optional<Gpoint> position = mapPosition(device);
        if (!position)
        {
            return InputEvent{InputEventKind::Failed, {}};
        }
        trigger = !stroke || selected == '.';
        return InputEvent{InputEventKind::Position, *position};
    }

    void end(std::string &output)
    {
        disarmEcho(output);
        graphics = false;
        echo = false;
        key.reset();
        trigger = false;
    }

    bool armEcho(std::string &output)
    {
        if (!echo || tracking)
        {
            return false;
        }
        output.push_back('U');
        tracking = true;
        return true;
    }

    bool disarmEcho(std::string &output)
    {
        if (!std::exchange(tracking, false))
        {
            return false;
        }
        output += "d5";
        return true;
    }

private:
    bool inRaster(Gpoint point) const
    {
        return point.x >= 0 && point.x <= raster.x - 1.0f
            && point.y >= 0 && point.y <= raster.y - 1.0f;
    }

    std::optional<Gpoint> mapPosition(Gipoint position) const
    {
        if (position.x > 511 || position.y > 511)
        {
            return std::nullopt;
        }
        const Gpoint point{static_cast<Gfloat>(position.x), static_cast<Gfloat>(position.y)};
        if (echo)
        {
            return Gpoint{point.x, std::min(point.y, raster.y - 1.0f)};
        }
        const Glimit bounds = area.xmax > area.xmin && area.ymax > area.ymin ? area
            : Glimit{0, raster.x - 1.0f, 0, raster.y - 1.0f};
        return Gpoint{bounds.xmin + point.x / 511 * (bounds.xmax - bounds.xmin),
            bounds.ymin + point.y / 511 * (bounds.ymax - bounds.ymin)};
    }

    Gipoint raster;
    Glimit area{};
    bool graphics = false;
    bool stroke = false;
    bool echo = false;
    bool tracking = false;
    bool trigger = false;
    std::optional<Gchar> key;
};
}
