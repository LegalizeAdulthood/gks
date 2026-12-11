#include <gks/character_terminal.h>
#include <gks/marker.h>
#include <gks/raster_cell.h>
#include <gks/resident_segment_edit.h>
#include <gks/terminal_control.h>
#include <gks/whizzard.h>
#include <gks/whizzard1645.h>
#include <gks/whizzard_wire.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <initializer_list>
#include <map>

namespace
{
using namespace gks::whizzard;

void command(std::string &output, std::initializer_list<unsigned> groups)
{
    std::string payload;
    for (unsigned group : groups)
    {
        appendGroup(payload, group);
    }
    appendCommand(output, payload);
}

void appendGroups(std::string &payload, std::initializer_list<unsigned> groups)
{
    for (unsigned group : groups)
    {
        appendGroup(payload, group);
    }
}

std::string shortRelativeVectors(const std::vector<Gipoint> &points)
{
    // The size group scales each signed seven-bit component by 1 to 8.
    std::string payload;
    for (Gint multiplier = 1; multiplier <= 8; ++multiplier)
    {
        payload.clear();
        appendGroups(payload, {0x19, static_cast<unsigned>(multiplier - 1)});
        for (std::size_t index = 1; index < points.size(); ++index)
        {
            const Gint dx = points[index].x - points[index - 1].x;
            const Gint dy = points[index].y - points[index - 1].y;
            const Gint x = dx / multiplier;
            const Gint y = dy / multiplier;
            if (dx % multiplier || dy % multiplier || x < -64 || x > 63 || y < -64 || y > 63)
            {
                break;
            }
            const unsigned draw = 8u | (x < 0 ? 4u : 0u) | (y < 0 ? 2u : 0u);
            appendGroups(payload, {draw, static_cast<unsigned>(x), static_cast<unsigned>(y)});
        }
        if (payload.size() == 2 + 3 * (points.size() - 1))
        {
            payload += graphicsMode;
            return payload;
        }
    }
    return {};
}

std::string fixedXVectors(const std::vector<Gipoint> &points)
{
    const Gint increment = points[1].x - points[0].x;
    if (increment <= 0 || increment > 2047)
    {
        return {};
    }

    // Plot as vectors, with a fixed X displacement and an absolute Y per point.
    std::string payload;
    appendGroups(payload, {0x1b, 0});
    appendCoordinate(payload, static_cast<unsigned>(increment));
    for (std::size_t index = 1; index < points.size(); ++index)
    {
        if (points[index].x - points[index - 1].x != increment)
        {
            return {};
        }
        appendGroup(payload, 1);
        appendCoordinate(payload, static_cast<unsigned>(points[index].y));
    }
    payload += graphicsMode;
    return payload;
}

std::uint16_t dashPattern(Gint lineType)
{
    switch (lineType)
    {
    case GLN_DASHED: return 0xf0f0;
    case GLN_DOTTED: return 0x8888;
    case GLN_DASHDOT: return 0xe8e8;
    case GLN_WHIZZARD_LONG_DASH: return 0xff00;
    case GLN_WHIZZARD_DASH_DOT_DOT: return 0xe880;
    default: return 0xffff;
    }
}

enum class Peripheral : unsigned { Keyboard = 0, Joystick = 2, Pick = 4, Valuator = 5, FunctionKeys = 6 };

Peripheral peripheralFor(GFunction function)
{
    switch (function)
    {
    case GFN_REQUEST_VALUATOR: return Peripheral::Valuator;
    case GFN_REQUEST_CHOICE: return Peripheral::FunctionKeys;
    case GFN_REQUEST_PICK: return Peripheral::Pick;
    case GFN_REQUEST_STRING: return Peripheral::Keyboard;
    default: return Peripheral::Joystick;
    }
}

Gint signedAddress(std::string_view bytes)
{
    const unsigned packed = (decodeGroup(bytes[0]) << 6) | decodeGroup(bytes[1]);
    return packed >= 2048 ? static_cast<Gint>(packed) - 4096 : static_cast<Gint>(packed);
}

Gint replyWord(std::string_view groups)
{
    return static_cast<Gint>(((decodeGroup(groups[0]) & 15) << 12)
        | (decodeGroup(groups[1]) << 6) | decodeGroup(groups[2]));
}

class WhizzardInput
{
public:
    WhizzardInput(gks::WhizzardGeometry geometry, ReplyTerminator terminator)
        : geometry(geometry), terminator(terminator) {}

    void begin(const gks::InputPrompt &prompt, std::string &output)
    {
        function = prompt.function;
        device = peripheralFor(function);
        echo = prompt.echo == GECHO ? 1u : 0u;
        queued.clear();
        mode = prompt.mode;
        usePickIdentity = prompt.residentPick;
        queryPending = false;
        strokeButton = false;
        if (mode == GSAMPLE && !eventEcho(device))
        {
            enable(output, device, echo, false);
        }
        else if (mode == GREQUEST)
        {
            request(output);
        }
    }

    void poll(std::string &output)
    {
        if (mode == GREQUEST || queryPending || !queued.empty())
        {
            return;
        }
        if (mode == GEVENT)
        {
            command(output, {0x2a, 0x20, 0, 0});
            queryPending = true;
            return;
        }
        const unsigned kind = static_cast<unsigned>(device);
        if (device == Peripheral::Valuator || device == Peripheral::Pick)
        {
            command(output, {0x32, kind, 0});
        }
        else
        {
            command(output, {0x32, kind});
        }
        queryPending = true;
    }

    void end(std::string &output)
    {
        if (mode != GEVENT)
        {
            if (const std::optional<unsigned> previous = eventEcho(device))
            {
                if (mode == GREQUEST)
                {
                    enable(output, device, *previous, true);
                }
            }
            else
            {
                disable(output, device);
            }
        }
        if (queryPending)
        {
            ++obsoleteReplies;
            queryPending = false;
        }
        queued.clear();
    }

    void changeMode(GFunction request, Gimode newMode, Gesw newEcho, std::string &output)
    {
        const auto found = std::find(gks::inputRequests.begin(), gks::inputRequests.end(), request);
        if (found == gks::inputRequests.end())
        {
            return;
        }
        const std::size_t index = static_cast<std::size_t>(found - gks::inputRequests.begin());
        const Peripheral target = peripheralFor(request);
        const std::optional<unsigned> before = eventEcho(target);
        eventSubscriptions[index] = newMode == GEVENT
            ? std::optional<unsigned>{newEcho == GECHO ? 1u : 0u} : std::nullopt;
        const std::optional<unsigned> after = eventEcho(target);
        if (after && after != before)
        {
            enable(output, target, *after, true);
        }
        else if (before && !after)
        {
            disable(output, target);
        }
    }

    void stop(std::string &output)
    {
        bool hadEvents = false;
        for (Peripheral target : {Peripheral::Joystick, Peripheral::Valuator,
                Peripheral::FunctionKeys, Peripheral::Pick, Peripheral::Keyboard})
        {
            if (eventEcho(target))
            {
                disable(output, target);
                hadEvents = true;
            }
        }
        eventSubscriptions = {};
        if (hadEvents)
        {
            command(output, {0x3e, 0});
        }
    }

    std::optional<gks::InputEvent> decode(std::string &bytes, std::string &output)
    {
        using gks::InputEvent;
        using gks::InputEventKind;
        if (!queued.empty())
        {
            const InputEvent event = queued.front();
            queued.pop_front();
            return event;
        }
        if (!bytes.empty() && (bytes.front() == '\x03' || bytes.front() == '\x1b'))
        {
            return gks::decodeTerminalKey(bytes);
        }
        std::string reply;
        const ReplyState status = takeReply(bytes, terminator, reply);
        if (status == ReplyState::Incomplete)
        {
            return std::nullopt;
        }
        if (status == ReplyState::Invalid)
        {
            return InputEvent{InputEventKind::Failed, {}};
        }
        if (obsoleteReplies)
        {
            --obsoleteReplies;
            return InputEvent{InputEventKind::Idle, {}};
        }
        if (mode != GREQUEST)
        {
            queryPending = false;
            if (!(mode == GEVENT ? decodeEvent(reply) : decodeSample(reply, output)))
            {
                return InputEvent{InputEventKind::Failed, {}};
            }
            if (queued.empty())
            {
                return InputEvent{InputEventKind::Idle, {}};
            }
            const InputEvent event = queued.front();
            queued.pop_front();
            return event;
        }
        if (reply.empty())
        {
            return InputEvent{function == GFN_REQUEST_STROKE ? InputEventKind::Trigger
                : InputEventKind::Break, {}};
        }
        if (device == Peripheral::Pick && reply.size() == 1 && decodeGroup(reply[0]) == 0x20)
        {
            // With the optional pick module disabled, use joystick position and host picking.
            device = Peripheral::Joystick;
            request(output);
            return InputEvent{InputEventKind::Idle, {}};
        }
        if (!decodeMeasure(reply))
        {
            return InputEvent{InputEventKind::Failed, {}};
        }
        if (function == GFN_REQUEST_STROKE)
        {
            request(output);
        }
        else
        {
            queued.push_back({InputEventKind::Trigger, {}});
        }
        const InputEvent event = queued.front();
        queued.pop_front();
        return event;
    }

private:
    static void enable(std::string &output, Peripheral target, unsigned echo, bool eventMode)
    {
        const unsigned kind = static_cast<unsigned>(target);
        const unsigned eventFlag = eventMode ? 4u : 0u;
        switch (target)
        {
        case Peripheral::Valuator:
            command(output, {0x30, kind, eventFlag, 0});
            break;
        case Peripheral::Keyboard:
            command(output, {0x30, kind, eventMode ? eventFlag | echo : 2u | echo});
            break;
        case Peripheral::FunctionKeys:
            command(output, {0x30, kind, eventFlag});
            break;
        default:
            command(output, {0x30, kind, eventFlag | echo});
            break;
        }
    }

    static void disable(std::string &output, Peripheral target)
    {
        const unsigned kind = static_cast<unsigned>(target);
        if (target == Peripheral::Valuator)
        {
            command(output, {0x31, kind, 0});
        }
        else
        {
            command(output, {0x31, kind});
        }
    }

    std::optional<unsigned> eventEcho(Peripheral target) const
    {
        std::optional<unsigned> result;
        for (std::size_t index = 0; index < eventSubscriptions.size(); ++index)
        {
            if (eventSubscriptions[index] && peripheralFor(gks::inputRequests[index]) == target)
            {
                result = result.value_or(0) | *eventSubscriptions[index];
            }
        }
        return result;
    }

    bool decodeEvent(std::string_view reply)
    {
        using gks::InputEventKind;
        if (reply.empty() || !isGroup(reply.front()))
        {
            return false;
        }
        if ((decodeGroup(reply[0]) & 0x20) != 0)
        {
            return reply.size() == 1;
        }
        if (reply.size() < 4 || !isGroup(reply[1]) || !isGroup(reply[2]))
        {
            return false;
        }

        const unsigned physicalDevice = decodeGroup(reply[1]) & 15;
        device = static_cast<Peripheral>(physicalDevice);
        unsigned targets = 0;
        for (std::size_t index = 0; index < eventSubscriptions.size(); ++index)
        {
            if (eventSubscriptions[index] && peripheralFor(gks::inputRequests[index]) == device)
            {
                targets |= 1u << index;
            }
        }
        if (!targets)
        {
            return true;
        }

        const std::string_view measure = reply.substr(3);
        if (device == Peripheral::FunctionKeys)
        {
            if (measure.size() != 10 || !std::all_of(measure.begin(), measure.end(), isGroup))
            {
                return false;
            }
            queued.push_back({InputEventKind::Choice, {}, {}, {},
                static_cast<Gint>((decodeGroup(reply[2]) & 15) + 1)});
        }
        else if (!decodeMeasure(measure))
        {
            return false;
        }
        if (device != Peripheral::Keyboard || (decodeGroup(measure.front()) & 16) != 0)
        {
            queued.push_back({InputEventKind::Trigger, {}});
        }
        for (gks::InputEvent &event : queued)
        {
            event.targets = targets;
        }
        return true;
    }

    bool decodeSample(std::string_view reply, std::string &output)
    {
        if (reply.empty() || !isGroup(reply.front()))
        {
            return false;
        }
        const unsigned status = decodeGroup(reply.front());
        if (device != Peripheral::Joystick && reply.size() == 1 && (status & 0x20) != 0)
        {
            if (device == Peripheral::Pick)
            {
                device = Peripheral::Joystick;
                if (!eventEcho(device))
                {
                    enable(output, device, echo, false);
                }
            }
            return true;
        }
        if (device == Peripheral::Joystick && function == GFN_REQUEST_STROKE)
        {
            const bool pressed = (status & 1) != 0;
            const bool capture = pressed && !strokeButton;
            strokeButton = pressed;
            return capture ? decodeMeasure(reply) : reply.size() == 6
                && std::all_of(reply.begin(), reply.end(), isGroup);
        }
        if (device != Peripheral::FunctionKeys)
        {
            return decodeMeasure(reply);
        }
        if (reply.size() != 10 || !std::all_of(reply.begin(), reply.end(), isGroup))
        {
            return false;
        }
        const unsigned pressed = ((decodeGroup(reply[1]) & 15) << 12)
            | (decodeGroup(reply[2]) << 6) | decodeGroup(reply[3]);
        Gint choice = 0;
        for (unsigned index = 0; index < 16; ++index)
        {
            if ((pressed & (1u << index)) != 0)
            {
                choice = static_cast<Gint>(index) + 1;
                break;
            }
        }
        queued.push_back({gks::InputEventKind::Choice, {}, {}, {}, choice});
        return true;
    }

    void request(std::string &output) const
    {
        const unsigned kind = static_cast<unsigned>(device);
        if (device == Peripheral::Pick)
        {
            command(output, {0x33, kind, echo, usePickIdentity ? 0u : 1u});
        }
        else
        {
            const unsigned flag = device == Peripheral::Keyboard || device == Peripheral::Joystick ? echo : 0;
            command(output, {0x33, kind, flag});
        }
    }

    bool decodeMeasure(std::string_view reply)
    {
        using gks::InputEventKind;
        if (!isGroup(reply.front()))
        {
            return false;
        }
        if (device == Peripheral::Keyboard)
        {
            if (reply.size() < 2 || !isGroup(reply[1]) || (decodeGroup(reply[0]) & 0x20) != 0)
            {
                return false;
            }
            const std::size_t count = ((decodeGroup(reply[0]) & 3) << 6) | decodeGroup(reply[1]);
            if (reply.size() != count + 2)
            {
                return false;
            }
            for (char ch : reply.substr(2))
            {
                if (ch < ' ' || ch > '~')
                {
                    return false;
                }
            }
            for (char ch : reply.substr(2))
            {
                queued.push_back({InputEventKind::Key, {}, ch});
            }
            return true;
        }
        if (!std::all_of(reply.begin(), reply.end(), isGroup))
        {
            return false;
        }
        switch (device)
        {
        case Peripheral::Joystick:
        case Peripheral::Pick:
            return decodePosition(reply);
        case Peripheral::Valuator:
            return decodeValuator(reply);
        case Peripheral::FunctionKeys:
            if (reply.size() != 10 || (decodeGroup(reply[0]) & 0x20) != 0)
            {
                return false;
            }
            queued.push_back({InputEventKind::Choice, {}, {}, {},
                static_cast<Gint>((decodeGroup(reply[0]) & 15) + 1)});
            return true;
        default:
            return false;
        }
    }

    bool queuePosition(std::string_view x, std::string_view y,
        std::optional<gks::ResidentPick> picked = std::nullopt)
    {
        const Gpoint position{
            static_cast<Gfloat>(signedAddress(x)) / geometry.pitch + geometry.width / 2.0f,
            static_cast<Gfloat>(signedAddress(y)) / geometry.pitch + geometry.height / 2.0f};
        if (position.x < 0 || position.y < 0 || position.x >= geometry.width || position.y >= geometry.height)
        {
            return false;
        }
        gks::InputEvent event{gks::InputEventKind::Position, position};
        event.residentPick = picked;
        queued.push_back(event);
        return true;
    }

    bool decodePosition(std::string_view reply)
    {
        if (device != Peripheral::Pick)
        {
            return reply.size() == 6 && queuePosition(reply.substr(1, 2), reply.substr(3, 2));
        }
        constexpr std::size_t pickBlockSize = 60;
        if (reply.size() == pickBlockSize + 1)
        {
            unsigned sum = 0;
            for (const char group : reply.substr(0, pickBlockSize))
            {
                sum += decodeGroup(group);
            }
            if (sum % 63 != decodeGroup(reply.back()))
            {
                return false;
            }
            // The second and third words carry segment and subsegment labels.
            // The ninth word carries the crosshair position.
            const Gint segment = replyWord(reply.substr(6, 3));
            const Gint label = replyWord(reply.substr(12, 3));
            const gks::ResidentPick picked{segment, label > 0 ? std::optional<Gint>{label} : std::nullopt};
            return queuePosition(reply.substr(49, 2), reply.substr(52, 2), picked);
        }
        if (reply.size() != 7 || (decodeGroup(reply[0]) & 0x20) != 0)
        {
            return false;
        }
        const Gint segment = replyWord(reply.substr(0, 3));
        const std::optional<gks::ResidentPick> picked = segment > 0
            ? std::optional<gks::ResidentPick>{{segment, std::nullopt}} : std::nullopt;
        return queuePosition(reply.substr(3, 2), reply.substr(5, 2), picked);
    }

    bool decodeValuator(std::string_view reply)
    {
        if (reply.size() != 3 || (decodeGroup(reply[0]) & 0x20) != 0)
        {
            return false;
        }
        const unsigned packed = static_cast<unsigned>(replyWord(reply));
        const unsigned biased = packed ^ 0x8000;
        queued.push_back({gks::InputEventKind::Valuator, {}, {}, {}, 0,
            static_cast<Gfloat>(biased) / 65535.0f});
        return true;
    }

    const gks::WhizzardGeometry geometry;
    const ReplyTerminator terminator;
    GFunction function = GFN_REQUEST_LOCATOR;
    Peripheral device = Peripheral::Joystick;
    unsigned echo = 0;
    bool usePickIdentity = false;
    Gimode mode = GREQUEST;
    bool queryPending = false;
    unsigned obsoleteReplies = 0;
    std::array<std::optional<unsigned>, gks::inputRequests.size()> eventSubscriptions{};
    bool strokeButton = false;
    std::deque<gks::InputEvent> queued;
};

class WhizzardProtocol : public gks::TerminalProtocol
{
public:
    WhizzardProtocol(gks::WhizzardGeometry geometry, ReplyTerminator terminator, bool interactive)
        : geometry(geometry), terminator(terminator), interactive(interactive),
          raster(geometry.width, geometry.height), input(geometry, terminator) {}

    GError setViewport(const Gwhizzardviewport &view, std::string &output)
    {
        if (preserving || activeResidentId || hasImmediatePixels)
        {
            return GERROR_ESCAPE_NOT_SUPPORTED;
        }
        if ((view.enabled != 0 && view.enabled != 1) || (view.repaint != 0 && view.repaint != 1))
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }
        const Viewport full = fullViewport();
        const Viewport desired = view.enabled
            ? Viewport{view.lowerLeft.x, view.lowerLeft.y, view.upperRight.x, view.upperRight.y} : full;
        if (desired[0] < 0 || desired[1] < 0 || desired[2] < desired[0] || desired[3] < desired[1]
            || desired[2] > full[2] || desired[3] > full[3])
        {
            return GERROR_INVALID_ESCAPE_DATA;
        }

        const Viewport current = viewport.value_or(full);
        if (current == desired)
        {
            if (view.repaint)
            {
                repaintViewport(desired, 0x28, output);
                raster.invalidate();
            }
            return GERROR_NONE;
        }
        repaintViewport(current, 0x20, output);
        setSegmentViewport(0, desired, !viewport, output);
        for (const std::pair<const Gint, bool> &entry : residentIds)
        {
            setSegmentViewport(entry.first, desired, !viewport, output);
        }
        repaintViewport(desired, 0x28, output);
        pendingViewport = desired;
        raster.invalidate();
        return GERROR_NONE;
    }

    bool supportsRequests() const override { return true; }
    bool supportsContinuousInput() const override { return true; }
    bool pollsNativeEvents() const override { return true; }

    void changeContinuousInput(GFunction function, Gimode mode, Gesw echo, std::string &output) override
    {
        input.changeMode(function, mode, echo, output);
    }

    void stopContinuousInput(std::string &output) override
    {
        input.stop(output);
    }

    void pollInput(std::string &output) override { input.poll(output); }

    void beginInput(const gks::InputPrompt &prompt, std::string &output) override
    {
        if (prompt.function == GFN_REQUEST_PICK && prompt.echo == GECHO && prompt.residentPick)
        {
            for (const std::pair<const Gint, bool> &resident : residentIds)
            {
                if (resident.second)
                {
                    pickEchoSegments.push_back(resident.first);
                    setPickEchoLevel(resident.first, 1, output);
                }
            }
        }
        input.begin(prompt, output);
    }

    std::optional<gks::InputEvent> decodeInput(std::string &bytes, std::string &output) override
    {
        return input.decode(bytes, output);
    }

    void endInput(std::string &output) override
    {
        input.end(output);
        for (Gint id : pickEchoSegments)
        {
            setPickEchoLevel(id, 0, output);
        }
        pickEchoSegments.clear();
    }

    std::optional<gks::ResidentSegmentIdRange> residentSegmentIds() const override
    {
        if (preserving)
        {
            return std::nullopt;
        }
        return gks::ResidentSegmentIdRange{1, 2047};
    }

    Gint residentPickIdLimit() const override { return interactive && !preserving ? 65535 : 0; }

    void selectResidentPickId(Gint id, std::string &output) override
    {
        if (!activeResidentId || id == residentPickId)
        {
            return;
        }
        const unsigned label = static_cast<unsigned>(id);
        std::string payload;
        appendGroups(payload, {0x0c, 0x10u | (label >> 12)});
        appendCoordinate(payload, label);
        appendCommand(output, payload);
        residentPickId = id;
    }

    bool beginResidentSegment(const Gsegattr &attributes, std::string &output) override
    {
        const std::optional<gks::ResidentSegmentIdRange> range = residentSegmentIds();
        const Gint id = attributes.seg;
        if (!range || activeResidentId || id < range->first || id > range->last
            || (!residentIds.empty() && id <= residentIds.rbegin()->first) || hasImmediatePixels)
        {
            return false;
        }
        if (!residentOutputOffset)
        {
            residentOutputOffset = output.size();
            residentVectorBytesSaved = 0;
        }
        if (interactive && residentDetectability.select(attributes.det))
        {
            command(output, {0x0e, attributes.det == GDETECTABLE ? 0x21u : 0x20u, 0});
        }
        std::string payload;
        appendGroups(payload, {0, attributes.vis == GVISIBLE ? 1u : 0u});
        appendCoordinate(payload, static_cast<unsigned>(id));
        appendCommand(output, payload);
        activeResidentId = id;
        residentPickId = 0;
        activeResidentVisible = attributes.vis == GVISIBLE;
        resetSegmentAttributes();
        return true;
    }

    bool endResidentSegment(std::string &output) override
    {
        if (!activeResidentId || hasImmediatePixels)
        {
            return false;
        }
        // Keep the absolute-vector estimate for display-list capacity, since
        // short strings use fewer wire bytes for the same number of vertices.
        constexpr std::size_t residentWordBudget = 16 * 1024;
        constexpr std::size_t headerWords = 32;
        if (output.size() + residentVectorBytesSaved + (residentIds.size() + 1) * headerWords
            > residentWordBudget)
        {
            return false;
        }
        command(output, {4});
        residentIds.emplace(activeResidentId, activeResidentVisible);
        activeResidentId = 0;
        resetSegmentAttributes();
        return true;
    }

    bool redisplayResidentSegments(std::string &output) override
    {
        if (residentIds.empty() || hasImmediatePixels)
        {
            return false;
        }
        if (viewport)
        {
            repaintViewport(*viewport, 0x28, output);
        }
        else if (residentIds.size() == 1 && residentIds.begin()->second)
        {
            repaintSegment(output, residentIds.begin()->first);
        }
        else
        {
            repaintResidentPicture(output);
        }
        return true;
    }

    bool editResidentSegment(const gks::ResidentSegmentEdit &edit, std::string &output) override
    {
        const std::map<Gint, bool>::iterator segment = residentIds.find(edit.id);
        if (segment == residentIds.end() || hasImmediatePixels)
        {
            return false;
        }

        std::string payload;
        switch (edit.kind)
        {
        case gks::ResidentSegmentEditKind::Delete:
            appendGroup(payload, 3);
            appendCoordinate(payload, static_cast<unsigned>(edit.id));
            residentIds.erase(segment);
            break;
        case gks::ResidentSegmentEditKind::Visibility:
            segment->second = edit.visibility == GVISIBLE;
            appendGroup(payload, 8);
            appendCoordinate(payload, static_cast<unsigned>(edit.id));
            appendGroup(payload, segment->second ? 0x39 : 0x38);
            break;
        case gks::ResidentSegmentEditKind::Transform:
            if (!appendResidentOrigin(payload, edit))
            {
                return false;
            }
            break;
        case gks::ResidentSegmentEditKind::Priority:
            return std::equal(residentIds.begin(), residentIds.end(),
                edit.priorityOrder.begin(), edit.priorityOrder.end(),
                [](const std::pair<const Gint, bool> &resident, Gint id) { return resident.first == id; });
        case gks::ResidentSegmentEditKind::Highlighting:
        case gks::ResidentSegmentEditKind::Copy:
            return false;
        case gks::ResidentSegmentEditKind::Detectability:
            if (!interactive)
            {
                return false;
            }
            appendGroup(payload, 9);
            appendCoordinate(payload, static_cast<unsigned>(edit.id));
            appendGroups(payload, {0x10, edit.detectability == GDETECTABLE ? 0x21u : 0x20u, 0});
            appendCommand(output, payload);
            return true;
        }
        appendCommand(output, payload);
        repaintResidentPicture(output);
        raster.invalidate();
        return true;
    }

    void open(std::string &output) override
    {
        resynchronize(output);
        clear(output);
    }

    bool openPreserving(std::string &output) override
    {
        preserving = true;
        resynchronize(output);
        return true;
    }

    void resynchronize(std::string &output) override
    {
        output += terminalMode;
        command(output, {4, 0x3e, 0x1f, 2, 0x3e, 1, 1, 0x3e, 0x1d, 0});
        if (viewport)
        {
            setSegmentViewport(0, *viewport, true, output);
        }
    }

    void clear(std::string &output) override
    {
        raster.clear();
        if (residentOutputOffset)
        {
            output.resize(*residentOutputOffset);
            residentOutputOffset.reset();
        }
        residentIds.clear();
        residentDetectability = {};
        activeResidentId = 0;
        hasImmediatePixels = false;
        resetSegmentAttributes();
        std::string payload;
        appendGroup(payload, 7);
        if (background.select(colors[0]))
        {
            appendGroups(payload, {0x3e, 0x1a, static_cast<unsigned>(colors[0])});
        }
        appendGroups(payload, {0x3e, 0x18});
        appendCommand(output, payload);
        if (viewport)
        {
            setSegmentViewport(0, *viewport, true, output);
        }
    }

    void close(std::string &output) override
    {
        command(output, {4});
    }

    void outputCompleted(bool written) override
    {
        residentOutputOffset.reset();
        if (pendingViewport && written)
        {
            viewport = pendingViewport;
        }
        pendingViewport.reset();
        if (!written)
        {
            residentIds.clear();
            activeResidentId = 0;
        }
        raster.outputCompleted(written);
        residentDetectability.outputCompleted(written);
        drawColor.outputCompleted(written);
        dashEnabled.outputCompleted(written);
        pattern.outputCompleted(written);
        background.outputCompleted(written);
        markerGlyph.outputCompleted(written);
        replacePixels.outputCompleted(written);
    }

    void setColor(Gint index, const Gcobundl &color, [[maybe_unused]] std::string &output) override
    {
        colors[index] = static_cast<Gint>(gks::realizeWhizzardColor(color).green);
    }

    void polyline(const std::vector<Gpoint> &points, Gint lineType, Gint colorIndex,
        std::string &output, [[maybe_unused]] Gfloat widthScale) override
    {
        std::string payload;
        raster.invalidate();
        selectAttributes(payload, lineType, colorIndex);
        appendVectorPoint(payload, 0x10, points.front());
        if (!appendPackedVectors(payload, points, lineType))
        {
            for (std::size_t i = 1; i < points.size(); ++i)
            {
                appendVectorPoint(payload, 0x11, points[i]);
            }
        }
        appendCommand(output, payload);
    }

    bool drawMarker(const Gpoint &point, Gint type, Gint colorIndex, std::string &output) override
    {
        char glyph;
        switch (type)
        {
        case GMK_PLUS: glyph = '+'; break;
        case GMK_STAR: glyph = '*'; break;
        default: return false;
        }

        raster.invalidate();
        std::string payload;
        selectAttributes(payload, GLN_SOLID, colorIndex);
        if (markerGlyph.select(glyph))
        {
            // Set Marker carries the glyph as seven-bit ASCII.
            appendGroups(payload, {0x3e, 0x0a, 0});
            payload += glyph;
        }
        // Absolute marker position with the connecting vector disabled.
        appendGroups(payload, {0x1c, 0});
        appendPosition(payload, point);
        appendCommand(output, payload);
        return true;
    }

    void drawCellArray(const gks::CellArray &array, const Gtran &transform,
        std::string &output) override
    {
        // Direct pixel writes are outside the vector display list.
        hasImmediatePixels = true;
        if (activeResidentId)
        {
            return;
        }
        const Gfloat scale = gks::workstationScale(transform);
        if (!(scale > 0) || !std::isfinite(scale))
        {
            return;
        }
        const Gint topRow = geometry.height - 1;
        gks::MarkerPixelClip clip = gks::markerPixelClip(transform,
            array.clip ? &*array.clip : nullptr, scale, geometry.width, geometry.height);
        if (viewport)
        {
            clip.left = std::max<double>(clip.left, (*viewport)[0]);
            clip.right = std::min<double>(clip.right, (*viewport)[2]);
            clip.top = std::max<double>(clip.top, topRow - (*viewport)[3]);
            clip.bottom = std::min<double>(clip.bottom, topRow - (*viewport)[1]);
        }
        for (Guint row = 0; row < array.dimensions.y_dim; ++row)
        {
            for (Guint column = 0; column < array.dimensions.x_dim; ++column)
            {
                if (const std::optional<gks::CellPixelRect> cell = gks::mapCellToPixels(
                        array.cellRectangle(column, row), transform, scale, topRow, clip))
                {
                    const Gint bottom = geometry.height - cell->bottom;
                    const Gint index = array.colorAt(column, row);
                    writeCell(output, *cell, bottom, colors[index] != 0);
                    raster.fill(cell->left, bottom, cell->right, bottom + cell->height(), index);
                }
            }
        }
    }

    bool supportsDevicePixelReadback(Gpixelformat format) const override
    {
        return format == GPIXEL_INDEX;
    }

    bool supportsPixelReadback() const override { return true; }

    bool readPixels(Gipoint upperLeft, Gipoint dimensions, Gint *indices, std::size_t stride) const override
    {
        return raster.read(upperLeft, dimensions, indices, stride);
    }

    bool readPixelsFromStream(gks::TerminalByteSink &sink, Gipoint upperLeft, Gipoint dimensions,
        Gint *indices, std::size_t stride) const override
    {
        if (upperLeft.x < 0 || upperLeft.y >= geometry.height || dimensions.x <= 0 || dimensions.y <= 0
            || dimensions.x > geometry.width - upperLeft.x || upperLeft.y < dimensions.y - 1)
        {
            return false;
        }
        const Gint bottom = upperLeft.y - dimensions.y + 1;
        const Gint maxExtent = 2047 / geometry.pitch;
        std::vector<Gint> pixels(static_cast<std::size_t>(dimensions.x) * dimensions.y);
        for (Gint row = 0; row < dimensions.y; row += maxExtent)
        {
            for (Gint col = 0; col < dimensions.x; col += maxExtent)
            {
                const Gipoint size{std::min(maxExtent, dimensions.x - col),
                    std::min(maxExtent, dimensions.y - row)};
                if (!readPixelTile(sink, {upperLeft.x + col, bottom + row}, size,
                        pixels.data() + static_cast<std::size_t>(row) * dimensions.x + col, dimensions.x))
                {
                    return false;
                }
            }
        }
        for (Gint row = 0; row < dimensions.y; ++row)
        {
            std::copy_n(pixels.data() + static_cast<std::size_t>(dimensions.y - 1 - row) * dimensions.x,
                dimensions.x, indices + row * stride);
        }
        return true;
    }

    bool supportsVectorFill() const override { return true; }

    bool nativeFillArea(const gks::FillArea &area, const Gtran &transform, std::string &output) override
    {
        constexpr std::size_t maxNativeVertices = 600;
        if (area.indexedPattern || (area.interior != GSOLID && area.interior != GHATCH)
            || area.points.size() < 3 || area.points.size() >= maxNativeVertices
            || !std::all_of(area.points.begin(), area.points.end(), [&](Gpoint point) {
                return contains(transform.w, point) && (!area.clip || contains(*area.clip, point));
            }) || !isConvex(area.points))
        {
            return false;
        }

        if (area.interior == GHATCH)
        {
            return appendHatchRectangle(area, transform, output);
        }

        std::string payload;
        raster.invalidate();
        selectAttributes(payload, GLN_SOLID, area.colorIndex);
        const Gfloat scale = gks::workstationScale(transform);
        if (const std::optional<Glimit> rectangle = fillRectangle(area.points))
        {
            appendGroups(payload, {0x3e, 0x0e, 0x20});
            appendPosition(payload, gks::mapWorkstationPoint({rectangle->xmin, rectangle->ymax}, transform, scale));
            appendPosition(payload, gks::mapWorkstationPoint({rectangle->xmax, rectangle->ymin}, transform, scale));
            appendFillSettings(payload, area.colorIndex);
        }
        else
        {
            appendGroups(payload, {0x3e, 8, 0});
            appendFillSettings(payload, area.colorIndex);
            const Gpoint first = gks::mapWorkstationPoint(area.points.front(), transform, scale);
            appendVectorPoint(payload, 0x10, first);
            for (std::size_t index = 1; index < area.points.size(); ++index)
            {
                appendVectorPoint(payload, 0x11, gks::mapWorkstationPoint(area.points[index], transform, scale));
            }
            appendVectorPoint(payload, 0x11, first);
            appendGroups(payload, {0x3e, 9});
        }
        appendCommand(output, payload);
        return true;
    }

    bool supportsStrokeText() const override { return true; }

    bool graphicText(const gks::Text &text, const Gtran &transform, Gextent &extent,
        std::string *output) const override
    {
        if (text.font.font != 1 || text.font.prec != GP_STRING || text.path != GTP_RIGHT
            || text.alignment.ver != GAV_BOTTOM || text.expansion != 1 || text.spacing != 0
            || text.string.empty() || !std::all_of(text.string.begin(), text.string.end(),
                [](char letter) { return letter >= ' ' && letter <= '~'; }))
        {
            return false;
        }

        const Gfloat scale = gks::workstationScale(transform);
        const Gfloat length = std::hypot(text.up.x, text.up.y);
        const Gfloat size = length * scale * geometry.pitch / 18.0f;
        if (!(size >= 0.9999f && size <= 8.0001f)
            || std::abs(size - std::round(size)) > 0.0001f)
        {
            return false;
        }
        const unsigned sizeCode = static_cast<unsigned>(std::lround(size)) - 1;
        const unsigned rotation = textRotation(text, length);
        if (rotation >= textAxes.size())
        {
            return false;
        }

        const Gpoint axis = textAxes[rotation];
        const Gpoint up{-axis.y, axis.x};
        const Gfloat width = (12.0f * (sizeCode + 1) / geometry.pitch)
            * static_cast<Gfloat>(text.string.size());
        const Gfloat height = 18.0f * (sizeCode + 1) / geometry.pitch;
        const Gfloat offset = text.alignment.hor == GAH_CENTER ? width / 2
            : text.alignment.hor == GAH_RIGHT ? width : 0;
        const Gpoint anchor = gks::mapWorkstationPoint(text.anchor, transform, scale);
        const Gpoint origin{std::round(anchor.x - axis.x * offset),
            std::round(anchor.y - axis.y * offset)};

        const auto toNdc = [&](Gfloat along, Gfloat above) -> Gpoint {
            return {transform.w.xmin + (origin.x + axis.x * along + up.x * above - transform.v.xmin) / scale,
                transform.w.ymin + (origin.y + axis.y * along + up.y * above - transform.v.ymin) / scale};
        };
        const std::array<Gpoint, 4> corners{toNdc(0, 0), toNdc(width, 0),
            toNdc(width, height), toNdc(0, height)};
        if (!std::all_of(corners.begin(), corners.end(), [&](const Gpoint &point) {
                return contains(transform.w, point) && (!text.clip || contains(*text.clip, point));
            }))
        {
            return false;
        }

        extent = {corners[1], corners[0], corners[1], corners[2], corners[3]};
        if (output)
        {
            std::string payload;
            raster.invalidate();
            selectAttributes(payload, GLN_SOLID, text.colorIndex);
            appendVectorPoint(payload, 0x10, origin);
            appendGroups(payload, {0x18, sizeCode, rotation});
            appendGraphicsString(payload, text.string);
            appendCommand(*output, payload);
        }
        return true;
    }

private:
    using Viewport = std::array<Gint, 4>;

    Viewport fullViewport() const
    {
        return {0, 0, geometry.width - 1, geometry.height - 1};
    }

    void appendViewport(const Viewport &bounds, std::string &payload) const
    {
        appendPosition(payload, {static_cast<Gfloat>(bounds[0]), static_cast<Gfloat>(bounds[1])});
        appendPosition(payload, {static_cast<Gfloat>(bounds[2]), static_cast<Gfloat>(bounds[3])});
    }

    void repaintViewport(const Viewport &bounds, unsigned mode, std::string &output) const
    {
        std::string payload;
        appendGroups(payload, {0x3e, 0x19, mode});
        appendViewport(bounds, payload);
        appendCommand(output, payload);
    }

    void setSegmentViewport(Gint id, const Viewport &bounds, bool enable, std::string &output) const
    {
        std::string payload;
        if (enable)
        {
            appendGroup(payload, 0x08);
            appendCoordinate(payload, static_cast<unsigned>(id));
            appendGroup(payload, 0x31);
            appendCommand(output, payload);
            payload.clear();
        }
        appendGroup(payload, 0x0a);
        appendCoordinate(payload, static_cast<unsigned>(id));
        appendGroup(payload, 0x06);
        appendViewport(bounds, payload);
        appendCommand(output, payload);
    }

    static void repaintSegment(std::string &output, Gint id)
    {
        std::string payload;
        appendGroups(payload, {0x3e, 0x19, 0x09});
        appendCoordinate(payload, static_cast<unsigned>(id));
        appendCommand(output, payload);
    }

    void repaintResidentPicture(std::string &output) const
    {
        if (viewport)
        {
            repaintViewport(*viewport, 0x28, output);
            return;
        }
        // Erase without deleting memory, then paint in the host priority order.
        std::string payload;
        appendGroups(payload, {0x3e, 0x19, 0x20});
        appendPosition(payload, {0, 0});
        appendPosition(payload, {static_cast<Gfloat>(geometry.width - 1),
            static_cast<Gfloat>(geometry.height - 1)});
        appendCommand(output, payload);
        repaintSegment(output, 0);
        for (const auto &[id, visible] : residentIds)
        {
            if (visible)
            {
                repaintSegment(output, id);
            }
        }
    }

    bool appendResidentOrigin(std::string &payload, const gks::ResidentSegmentEdit &edit) const
    {
        const gks::ResidentImageTransform &transform = edit.imageTransform;
        // Exact whole-pixel shifts commute with the rounding of vector endpoints.
        if (transform.xx != 1 || transform.yy != 1 || transform.xy != 0 || transform.yx != 0
            || !std::isfinite(transform.tx) || !std::isfinite(transform.ty)
            || std::round(transform.tx) != transform.tx || std::round(transform.ty) != transform.ty)
        {
            return false;
        }
        const double x = transform.tx * geometry.pitch;
        const double y = transform.ty * geometry.pitch;
        if (x < -2048 || x > 2047 || y < -2048 || y > 2047)
        {
            return false;
        }
        appendGroup(payload, 0x0a);
        appendCoordinate(payload, static_cast<unsigned>(edit.id));
        appendGroup(payload, 0);
        appendCoordinate(payload, static_cast<unsigned>(static_cast<Gint>(x)));
        appendCoordinate(payload, static_cast<unsigned>(static_cast<Gint>(y)));
        return true;
    }

    void resetSegmentAttributes()
    {
        drawColor = {};
        dashEnabled = {};
        pattern = {};
        markerGlyph = {};
    }

    static constexpr std::array<Gpoint, 4> textAxes{{{1, 0}, {0, 1}, {-1, 0}, {0, -1}}};

    static unsigned textRotation(const gks::Text &text, Gfloat length)
    {
        for (unsigned rotation = 0; rotation < textAxes.size(); ++rotation)
        {
            const Gpoint axis = textAxes[rotation];
            if (text.base.x == length * axis.x && text.base.y == length * axis.y
                && text.up.x == -length * axis.y && text.up.y == length * axis.x)
            {
                return rotation;
            }
        }
        return static_cast<unsigned>(textAxes.size());
    }

    bool readPixelTile(gks::TerminalByteSink &sink, Gipoint lowerLeft, Gipoint dimensions,
        Gint *indices, Gint stride) const
    {
        std::string payload;
        std::string output;
        appendPixelWindow(payload, lowerLeft, dimensions);
        appendGroups(payload, {0x3e, 0x31, 0x21});
        appendCommand(output, payload);
        if (!gks::writeTerminalBytes(sink, output))
        {
            gks::writeTerminalBytes(sink, std::string_view(&terminalMode, 1));
            return false;
        }

        std::string pending;
        const Gint pixelCount = dimensions.x * dimensions.y;
        Gint index = 0;
        for (;;)
        {
            std::string record;
            const ReplyState state = takeReply(pending, terminator, record);
            if (state == ReplyState::Incomplete)
            {
                char buffer[80];
                const gks::TerminalReadResult result = sink.readSome(buffer, sizeof(buffer));
                if (result.status != gks::TerminalReadStatus::Data || !result.count
                    || result.count > sizeof(buffer) || pending.size() + result.count > 162)
                {
                    return false;
                }
                pending.append(buffer, result.count);
                continue;
            }
            if (state != ReplyState::Ready || record.empty() || !isGroup(record.front()))
            {
                return false;
            }
            const unsigned flag = decodeGroup(record.front());
            const std::size_t groups = record.size() - 1;
            const std::size_t remaining = (pixelCount - index + 5) / 6;
            if ((flag == 0 && (groups != 79 || groups > remaining))
                || (flag == 2 && (groups != remaining || groups > 79))
                || (flag != 0 && flag != 2))
            {
                return false;
            }
            for (std::size_t group = 1; group < record.size(); ++group)
            {
                const char byte = record[group];
                if (!isGroup(byte) && byte != '\x7f')
                {
                    return false;
                }
                const unsigned bits = decodeGroup(byte);
                for (unsigned bit = 0; bit < 6 && index < pixelCount; ++bit, ++index)
                {
                    const Gint intensity = (bits >> bit) & 1;
                    if (intensity != colors[0] && intensity != colors[1])
                    {
                        return false;
                    }
                    indices[(index / dimensions.x) * stride + index % dimensions.x]
                        = intensity == colors[0] ? 0 : 1;
                }
            }
            if (flag == 2)
            {
                return index == pixelCount;
            }
        }
    }

    void appendPixelWindow(std::string &payload, Gipoint lowerLeft, Gipoint dimensions) const
    {
        appendGroups(payload, {0x3e, 0x30, 6});
        appendCoordinate(payload, static_cast<unsigned>(lowerLeft.x * geometry.pitch));
        appendCoordinate(payload, static_cast<unsigned>(lowerLeft.y * geometry.pitch));
        appendCoordinate(payload, static_cast<unsigned>(dimensions.x * geometry.pitch));
        appendCoordinate(payload, static_cast<unsigned>(dimensions.y * geometry.pitch));
    }

    void writeCell(std::string &output, const gks::CellPixelRect &cell, Gint bottom, bool on)
    {
        const Gint maxExtent = 2047 / geometry.pitch;
        for (Gint row = 0; row < cell.height(); row += maxExtent)
        {
            for (Gint col = 0; col < cell.width(); col += maxExtent)
            {
                const Gipoint size{std::min(maxExtent, cell.width() - col),
                    std::min(maxExtent, cell.height() - row)};
                std::string payload;
                if (replacePixels.select(true))
                {
                    appendGroups(payload, {0x3e, 0x1e, 0});
                }
                appendPixelWindow(payload, {cell.left + col, bottom + row}, size);
                appendGroups(payload, {0x3e, 0x31, 1});
                const Gint pixelCount = size.x * size.y;
                payload.append(pixelCount / 6, encodeGroup(on ? 63u : 0u));
                if (const Gint tail = pixelCount % 6)
                {
                    appendGroup(payload, on ? (1u << tail) - 1 : 0u);
                }
                appendCommand(output, payload);
            }
        }
    }

    bool appendHatchRectangle(const gks::FillArea &area, const Gtran &transform,
        std::string &output)
    {
        if ((area.styleIndex != -2 && area.styleIndex != -8) || !fillRectangle(area.points))
        {
            return false;
        }

        const Gfloat scale = gks::workstationScale(transform);
        if (!(scale > 0 && std::isfinite(scale)))
        {
            return false;
        }

        // Use the vector renderer's first and last rows to preserve the hatch phase.
        std::vector<std::array<Gipoint, 2>> spans;
        const Glimit *clip = area.clip ? &*area.clip : nullptr;
        gks::forEachGliHatchSpan(area.points, transform.w, clip, area.styleIndex,
            [&](const std::vector<Gpoint> &points)
            {
                spans.push_back({geometry.vectorAddress(gks::mapWorkstationPoint(points[0], transform, scale)),
                    geometry.vectorAddress(gks::mapWorkstationPoint(points[1], transform, scale))});
            });
        if (spans.size() < 2)
        {
            return false;
        }

        const Gipoint lower = spans.front()[0];
        const Gipoint upper = spans.back()[1];
        const Gint spacing = spans[1][0].y - lower.y;
        if (lower.x >= upper.x || spacing < geometry.pitch || spacing > 128
            || (spacing & (spacing - 1)) != 0)
        {
            return false;
        }
        for (std::size_t i = 0; i < spans.size(); ++i)
        {
            if (spans[i][0].x != lower.x || spans[i][1].x != upper.x
                || spans[i][0].y != lower.y + static_cast<Gint>(i) * spacing)
            {
                return false;
            }
        }

        std::string payload;
        raster.invalidate();
        selectAttributes(payload, GLN_SOLID, area.colorIndex);
        appendGroups(payload, {0x3e, 0x0e, 0x20});
        appendAddress(payload, {lower.x, upper.y});
        appendAddress(payload, {upper.x, lower.y});
        appendGroup(payload, static_cast<unsigned>(colors[area.colorIndex]));
        appendCoordinate(payload, static_cast<unsigned>(spacing));
        appendCommand(output, payload);
        return true;
    }

    void appendFillSettings(std::string &payload, Gint colorIndex) const
    {
        appendGroup(payload, static_cast<unsigned>(colors[colorIndex]));
        appendCoordinate(payload, static_cast<unsigned>(geometry.pitch));
    }

    static bool isConvex(const std::vector<Gpoint> &points)
    {
        bool positive = false;
        bool negative = false;
        for (std::size_t index = 0; index < points.size(); ++index)
        {
            const Gpoint start = points[index];
            const Gpoint end = points[(index + 1) % points.size()];
            for (const Gpoint &point : points)
            {
                const Gfloat cross = (end.x - start.x) * (point.y - start.y)
                    - (end.y - start.y) * (point.x - start.x);
                positive = positive || cross > 0;
                negative = negative || cross < 0;
                if (positive && negative)
                {
                    return false;
                }
            }
        }
        return positive || negative;
    }

    static std::optional<Glimit> fillRectangle(const std::vector<Gpoint> &points)
    {
        if (points.size() != 4)
        {
            return std::nullopt;
        }
        Glimit bounds{points[0].x, points[0].x, points[0].y, points[0].y};
        for (const Gpoint &point : points)
        {
            bounds.xmin = std::min(bounds.xmin, point.x);
            bounds.xmax = std::max(bounds.xmax, point.x);
            bounds.ymin = std::min(bounds.ymin, point.y);
            bounds.ymax = std::max(bounds.ymax, point.y);
        }
        unsigned corners = 0;
        for (const Gpoint &point : points)
        {
            if ((point.x != bounds.xmin && point.x != bounds.xmax)
                || (point.y != bounds.ymin && point.y != bounds.ymax))
            {
                return std::nullopt;
            }
            corners |= 1u << ((point.x == bounds.xmax ? 1 : 0) + (point.y == bounds.ymax ? 2 : 0));
        }
        return corners == 15 ? std::optional<Glimit>{bounds} : std::nullopt;
    }

    static bool contains(const Glimit &bounds, Gpoint point)
    {
        return point.x >= bounds.xmin && point.x <= bounds.xmax
            && point.y >= bounds.ymin && point.y <= bounds.ymax;
    }

    bool appendPackedVectors(std::string &payload, const std::vector<Gpoint> &points, Gint lineType)
    {
        if (lineType != GLN_SOLID || points.size() < 3)
        {
            return false;
        }

        std::vector<Gipoint> addresses;
        addresses.reserve(points.size());
        for (const Gpoint &point : points)
        {
            addresses.push_back(geometry.vectorAddress(point));
        }
        // Both strings use three groups per vertex. The relative header
        // is smaller, so only try fixed X when short relative cannot fit.
        std::string packed = shortRelativeVectors(addresses);
        if (packed.empty() && points.size() >= 4)
        {
            packed = fixedXVectors(addresses);
        }
        if (packed.empty())
        {
            return false;
        }
        if (activeResidentId)
        {
            residentVectorBytesSaved += 5 * (points.size() - 1) - packed.size();
        }
        payload.append(packed);
        return true;
    }

    void appendVectorPoint(std::string &payload, unsigned opcode, Gpoint point) const
    {
        appendGroup(payload, opcode);
        appendPosition(payload, point);
    }

    void appendPosition(std::string &payload, Gpoint point) const
    {
        appendAddress(payload, geometry.vectorAddress(point));
    }

    static void appendAddress(std::string &payload, Gipoint address)
    {
        appendCoordinate(payload, static_cast<unsigned>(address.x));
        appendCoordinate(payload, static_cast<unsigned>(address.y));
    }

    void selectAttributes(std::string &payload, Gint lineType, Gint colorIndex) const
    {
        const Gint intensity = colors[colorIndex];
        if (drawColor.select(intensity))
        {
            appendGroups(payload, {0x0b, static_cast<unsigned>(intensity)});
        }
        const bool dashed = lineType != GLN_SOLID;
        if (dashEnabled.select(dashed))
        {
            appendGroups(payload, {0x0b, dashed ? 0x29u : 0x28u});
        }
        if (dashed)
        {
            const std::uint16_t desired = dashPattern(lineType);
            if (pattern.select(desired))
            {
                appendGroups(payload, {0x0c, 0x20u | (desired >> 12)});
                appendCoordinate(payload, desired);
            }
        }
    }

    static void setPickEchoLevel(Gint id, unsigned level, std::string &output)
    {
        // Change the screen echo level while retaining the detectability bit.
        std::string payload;
        appendGroup(payload, 9);
        appendCoordinate(payload, static_cast<unsigned>(id));
        appendGroups(payload, {0x10, 0x10, level});
        appendCommand(output, payload);
    }

    const gks::WhizzardGeometry geometry;
    const ReplyTerminator terminator;
    const bool interactive;
    mutable gks::TerminalRasterShadow raster;
    WhizzardInput input;
    std::array<Gint, 2> colors{0, 1};
    mutable gks::TerminalAttribute<Gint> drawColor;
    mutable gks::TerminalAttribute<bool> dashEnabled;
    mutable gks::TerminalAttribute<std::uint16_t> pattern;
    gks::TerminalAttribute<Gint> background;
    gks::TerminalAttribute<char> markerGlyph;
    gks::TerminalAttribute<bool> replacePixels;
    std::map<Gint, bool> residentIds;
    std::vector<Gint> pickEchoSegments;
    gks::TerminalAttribute<Gsegdet> residentDetectability;
    Gint residentPickId = 0;
    std::optional<std::size_t> residentOutputOffset;
    std::size_t residentVectorBytesSaved = 0;
    Gint activeResidentId = 0;
    bool activeResidentVisible = false;
    bool hasImmediatePixels = false;
    std::optional<Viewport> viewport;
    std::optional<Viewport> pendingViewport;
    bool preserving = false;
};
}

Gcobundl gks::realizeWhizzardColor(const Gcobundl &color)
{
    const Gfloat luminance = 0.2126f * color.red + 0.7152f * color.green + 0.0722f * color.blue;
    const Gfloat level = luminance >= 0.5f ? 1.0f : 0.0f;
    return {level, level, level};
}

Gintlist gks::whizzardLineTypes()
{
    static Gint types[]{GLN_SOLID, GLN_DASHED, GLN_DOTTED, GLN_DASHDOT,
        GLN_WHIZZARD_LONG_DASH, GLN_WHIZZARD_DASH_DOT_DOT};
    return {static_cast<Gint>(std::size(types)), types};
}

Gipoint gks::WhizzardGeometry::vectorAddress(Gpoint point) const
{
    return {(static_cast<Gint>(std::lround(point.x)) - width / 2) * pitch,
        (static_cast<Gint>(std::lround(point.y)) - height / 2) * pitch};
}

static std::unique_ptr<gks::Workstation> openWhizzardWithMode(
    std::unique_ptr<gks::TerminalByteSink> sink, gks::WhizzardGeometry geometry,
    gks::whizzard::ReplyTerminator terminator, gks::TerminalOpenMode mode)
{
    const bool interactive = sink && sink->supportsRead();
    return gks::openCharacterTerminal(std::move(sink),
        std::make_unique<WhizzardProtocol>(geometry, terminator, interactive), std::nullopt, mode);
}

static std::unique_ptr<gks::Workstation> openNativeWhizzard(const Gconn *connection,
    gks::WhizzardGeometry geometry, gks::TerminalOpenMode mode = gks::TerminalOpenMode::Standard)
{
    constexpr std::array<std::pair<std::string_view, ReplyTerminator>, 3> options{{
        {"crlf:", ReplyTerminator::CrLf},
        {"creot:", ReplyTerminator::CrEot},
        {"cretx:", ReplyTerminator::CrEtx}
    }};
    if (connection)
    {
        for (const std::pair<std::string_view, ReplyTerminator> &option : options)
        {
            if (std::string_view(connection).substr(0, option.first.size()) == option.first)
            {
                return openWhizzardWithMode(gks::openTerminalByteStream(connection + option.first.size()),
                    geometry, option.second, mode);
            }
        }
    }
    return openWhizzardWithMode(gks::openTerminalByteStream(connection), geometry, ReplyTerminator::Cr, mode);
}

GError gks::setWhizzardViewport(Workstation &workstation, const Gwhizzardviewport &view)
{
    WhizzardProtocol *protocol = dynamic_cast<WhizzardProtocol *>(characterTerminalProtocol(workstation));
    return protocol ? writeCharacterTerminalControl(workstation, [&](std::string &output)
    {
        return protocol->setViewport(view, output);
    }) : GERROR_ESCAPE_NOT_SUPPORTED;
}

std::unique_ptr<gks::Workstation> gks::openWhizzard(const Gconn *connection)
{
    return openNativeWhizzard(connection, whizzard1024);
}

std::unique_ptr<gks::Workstation> gks::openWhizzard1280(const Gconn *connection)
{
    return openNativeWhizzard(connection, whizzard1280);
}

std::unique_ptr<gks::Workstation> gks::openWhizzardPreserving(const Gconn *connection, Gwstype type)
{
    const WhizzardGeometry geometry = type == GWSTYPE_WHIZZARD1645_1280 ? whizzard1280 : whizzard1024;
    return openNativeWhizzard(connection, geometry, TerminalOpenMode::PreservePicture);
}

std::unique_ptr<gks::Workstation> gks::openWhizzardWithSink(
    std::unique_ptr<gks::TerminalByteSink> sink, WhizzardGeometry geometry,
    whizzard::ReplyTerminator terminator)
{
    return openWhizzardWithMode(std::move(sink), geometry, terminator, TerminalOpenMode::Standard);
}
