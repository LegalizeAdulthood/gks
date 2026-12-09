#pragma once

#include <gks/aed_tablet.h>
#include <gks/aed_wire.h>
#include <gks/character_terminal.h>
#include <gks/display_escapes.h>

#include <cmath>
#include <utility>

namespace gks::aed
{
class CursorInput
{
public:
    CursorInput(Gipoint dimensions, Gipoint memorySize, std::optional<TabletMapping> mapping,
        bool useKeyboardCursor, std::optional<TabletMode> mode)
        : raster(dimensions), memory(memorySize), tablet(mapping), tabletMode(mode),
          keyboardCursor(useKeyboardCursor) {}

    void setLocatorPromptEchoType(Gint type) { locatorPromptEchoType = type; }

    void setDisplayView(const Gdisplayview &view)
    {
        if (view.upperLeft.x == 0 && view.upperLeft.y == raster.y - 1
            && view.zoom.x == 1 && view.zoom.y == 1)
        {
            displayView.reset();
        }
        else
        {
            displayView = view;
        }
    }

    void begin(const InputPrompt &prompt, std::string &output)
    {
        graphics = usesGraphicsCursor(prompt.function);
        stroke = prompt.function == GFN_REQUEST_STROKE;
        sampling = graphics && prompt.continuous && prompt.mode == GSAMPLE;
        echo = graphics && prompt.echo == GECHO;
        area = prompt.area;
        if (!graphics)
        {
            return;
        }
        if (echo)
        {
            activeShape = prompt.function == GFN_REQUEST_LOCATOR
                && locatorPromptEchoType == 3 ? '+' : 'X';
            selectCursorShape(activeShape, output);
        }
        if (tablet)
        {
            if (tabletMode && tabletSettings.select(tabletSetting()))
            {
                appendByte(output, 0x86); // STP selects the accessory and hit policy.
                appendByte(output, *tabletSettings.current());
            }
            if (tabletCalibration.select(true))
            {
                output.push_back('2');
                appendWord(output, tablet->xOrigin);
                appendWord(output, tablet->yOrigin);
                appendByte(output, tablet->xScale);
                appendByte(output, tablet->yScale);
            }
            appendByte(output, sampling ? 0x85 : '3');
            output.push_back(tabletId);
            return;
        }
        if (usesMemoryPosition() && prompt.initialPosition && inRaster(*prompt.initialPosition))
        {
            output.push_back(echo ? 'p' : 'Q');
            appendPoint(output, {static_cast<Gint>(std::lround(prompt.initialPosition->x)),
                static_cast<Gint>(std::lround(prompt.initialPosition->y))});
        }
        armEcho(output);
    }

    void poll(std::string &output)
    {
        armEcho(output);
        if (sampling && !waiting)
        {
            requestPosition(output);
        }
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
        if (tablet)
        {
            return decodeTablet(bytes, output);
        }
        if (!waiting)
        {
            const std::optional<InputEvent> event = decodeTerminalKey(bytes);
            if (!event || (event->kind != InputEventKind::Trigger &&
                (event->kind != InputEventKind::Key || event->key < ' ' || event->key > '~')))
            {
                return event;
            }
            key = event->kind == InputEventKind::Trigger ? '.' : event->key;
            requestPosition(output);
            return InputEvent{InputEventKind::Idle, {}};
        }
        if (bytes.size() < 3)
        {
            return std::nullopt;
        }
        const Gipoint device = *decodePoint(std::string_view(bytes).substr(0, 3));
        bytes.erase(0, 3);
        waiting = false;
        const std::optional<Gchar> selected = std::exchange(key, std::nullopt);
        const std::optional<Gpoint> position = mapPosition(device);
        if (!position)
        {
            return InputEvent{InputEventKind::Failed, {}};
        }
        trigger = selected && (!stroke || *selected == '.');
        return InputEvent{InputEventKind::Position, *position};
    }

    void end(std::string &output)
    {
        if (tablet && graphics)
        {
            if (sampling)
            {
                output.append("\x85\0", 2);
            }
            output.append("3\0", 2);
        }
        disarmEcho(output);
        if (echo)
        {
            selectCursorShape('X', output);
        }
        graphics = false;
        echo = false;
        key.reset();
        pointerPressed = false;
        trigger = false;
        waiting = false;
        sampling = false;
    }

    void outputCompleted(bool written)
    {
        tabletCalibration.outputCompleted(written);
        tabletSettings.outputCompleted(written);
        cursorShape.outputCompleted(written);
    }

    void setConstraint(Gint mask, std::string &output)
    {
        if (mask != cursorConstraint)
        {
            cursorShapeUsed = true;
            cursorConstraint = mask;
        }
        selectCursorShape(echo ? activeShape : 'X', output);
    }

    bool controlsGraphicsCursor() const { return graphics; }

    bool canReadPixels() const
    {
        return !waiting && (!tablet || !graphics);
    }

    bool armEcho(std::string &output)
    {
        if (!echo || tracking || tablet)
        {
            return false;
        }
        selectCursorShape(activeShape, output);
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
        if (tablet)
        {
            output.push_back('5');
        }
        else
        {
            output += "d5";
        }
        return true;
    }

private:
    void selectCursorShape(Gchar shape, std::string &output)
    {
        cursorShapeUsed = cursorShapeUsed || shape != 'X';
        if (cursorShapeUsed && cursorShape.select({shape, cursorConstraint}))
        {
            output.push_back(']');
            output.push_back(shape);
            appendByte(output, cursorConstraint);
            output.push_back('\xff');
        }
    }

    static constexpr char tabletId = '\x1d';

    std::optional<InputEvent> decodeTablet(std::string &bytes, std::string &output)
    {
        if (bytes.empty() || bytes.front() != tabletId)
        {
            return decodeTerminalKey(bytes);
        }
        if (bytes.size() < 6)
        {
            return std::nullopt;
        }
        const unsigned int status = byte(bytes[1]);
        const Gpoint point{static_cast<Gfloat>(word(std::string_view(bytes).substr(2, 2))),
            static_cast<Gfloat>(word(std::string_view(bytes).substr(4, 2)))};
        bytes.erase(0, 6);
        waiting = false;
        const bool pressed = (status & 15) != 0;
        if ((status & 16) != 0 || !inRaster(point))
        {
            // Preserve the hit policy without publishing an out-of-window position.
            if (tabletMode && tabletMode->multipleHits && !pressed)
            {
                const bool released = std::exchange(pointerPressed, false);
                if (released && stroke && !sampling)
                {
                    return InputEvent{InputEventKind::Trigger, {}};
                }
            }
            return InputEvent{InputEventKind::Idle, {}};
        }
        if (tabletMode && tabletMode->multipleHits)
        {
            trigger = !sampling && (stroke ? pointerPressed && !pressed
                : !pointerPressed && pressed);
            pointerPressed = pressed;
        }
        else
        {
            trigger = !sampling && !stroke && pressed;
        }
        if (echo)
        {
            selectCursorShape(activeShape, output);
            output.push_back('p');
            appendPoint(output, {static_cast<Gint>(point.x), static_cast<Gint>(point.y)});
            tracking = true;
        }
        return InputEvent{InputEventKind::Position, point};
    }

    unsigned int tabletSetting() const
    {
        const unsigned int source = tabletMode->source == TabletSource::Mouse ? 2 : 0;
        return source | (tabletMode->multipleHits ? 1u : 0u);
    }

    void requestPosition(std::string &output)
    {
        output.push_back(tablet ? '|' : usesMemoryPosition() ? 'j' : 'q');
        waiting = true;
    }

    bool inRaster(Gpoint point) const
    {
        const Gipoint bounds = displayView ? memory : raster;
        return point.x >= 0 && point.x <= bounds.x - 1.0f
            && point.y >= 0 && point.y <= bounds.y - 1.0f;
    }

    bool usesMemoryPosition() const { return echo || keyboardCursor; }

    std::optional<Gpoint> mapPosition(Gipoint position) const
    {
        const Gpoint point{static_cast<Gfloat>(position.x), static_cast<Gfloat>(position.y)};
        if (usesMemoryPosition())
        {
            if (position.x >= memory.x || position.y >= memory.y)
            {
                return std::nullopt;
            }
            // RCP already reports memory coordinates.
            return displayView ? point
                : Gpoint{std::min(point.x, raster.x - 1.0f), std::min(point.y, raster.y - 1.0f)};
        }
        if (position.x > 511 || position.y > 511)
        {
            return std::nullopt;
        }
        if (displayView)
        {
            const Gint x = static_cast<Gint>(std::lround(point.x * (raster.x - 1) / 511));
            const Gint y = static_cast<Gint>(std::lround((511 - point.y) * (raster.y - 1) / 511));
            return Gpoint{static_cast<Gfloat>(displayView->upperLeft.x + x / displayView->zoom.x),
                static_cast<Gfloat>(displayView->upperLeft.y - y / displayView->zoom.y)};
        }
        const Glimit bounds = area.xmax > area.xmin && area.ymax > area.ymin ? area
            : Glimit{0, raster.x - 1.0f, 0, raster.y - 1.0f};
        return Gpoint{bounds.xmin + point.x / 511 * (bounds.xmax - bounds.xmin),
            bounds.ymin + point.y / 511 * (bounds.ymax - bounds.ymin)};
    }

    Gipoint raster;
    Gipoint memory;
    std::optional<Gdisplayview> displayView;
    std::optional<TabletMapping> tablet;
    std::optional<TabletMode> tabletMode;
    TerminalAttribute<bool> tabletCalibration;
    TerminalAttribute<unsigned int> tabletSettings;
    TerminalAttribute<std::pair<Gchar, Gint>> cursorShape;
    Gint cursorConstraint = 0;
    bool cursorShapeUsed = false;
    Gchar activeShape = 'X';
    Gint locatorPromptEchoType = 1;
    Glimit area{};
    const bool keyboardCursor;
    bool graphics = false;
    bool waiting = false;
    bool sampling = false;
    bool stroke = false;
    bool echo = false;
    bool tracking = false;
    bool pointerPressed = false;
    bool trigger = false;
    std::optional<Gchar> key;
};
}
