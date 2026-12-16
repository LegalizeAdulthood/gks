#pragma once

#include <gks/dial_input.h>
#include <gks/gks.h>
#include <gks/gkserror.h>

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gks
{
enum class InputEventKind
{
    Position, Key, Choice, Valuator, CursorLeft, CursorRight, Trigger, Break, Closed, Failed, Idle, DialMotion
};
enum class RequestResult { Completed, Break, Closed, Failed };

struct InputPrompt
{
    Gesw echo;
    Glimit area;
    std::string_view initialText{};
    GFunction function = GFN_REQUEST_LOCATOR;
    bool continuous = false;
    Gimode mode = GREQUEST;
    std::optional<Gpoint> initialPosition;
    Gint pointLimit = 0;
    Gint promptEchoType = 1;
    std::optional<Glnbundl> locatorEchoLine;
    Gint nativeStrokeDistance = 0;
    bool residentPick = false;
    Gint device = 1;
};

struct ResidentPick
{
    Gint segment;
    std::optional<Gint> identifier;
};

struct InputEvent
{
    InputEventKind kind;
    Gpoint position;
    Gchar key{};
    std::optional<GFunction> target;
    Gint choice{};
    Gfloat fraction{};
    unsigned targets{};
    std::optional<ResidentPick> residentPick;
    std::optional<Gfloat> pressure;
    char32_t unicode = 0;
    Gint valuatorDevice = 1;
    DialReport dials;
};

class StringMeasure
{
public:
    StringMeasure(std::string_view initial, std::size_t cursor, std::size_t limit)
        : value(initial), cursorPosition(cursor), capacity(limit) {}

    const std::string &text() const { return value; }
    std::size_t cursor() const { return cursorPosition; }
    void update(const InputEvent &event);

private:
    std::string value;
    std::size_t cursorPosition;
    std::size_t capacity;
};

inline bool usesGraphicsCursor(GFunction function)
{
    return function == GFN_REQUEST_LOCATOR || function == GFN_REQUEST_STROKE ||
        function == GFN_REQUEST_PICK;
}

// Device coordinates use the same upward axis as workstation output.
Gloc mapInputPosition(Gint wsId, const Gpoint &position);
std::optional<Gpick> pickInputGeometry(Gint wsId, const Gpoint &position);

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

inline constexpr std::array<GFunction, 6> inputRequests{
    GFN_REQUEST_LOCATOR, GFN_REQUEST_STROKE, GFN_REQUEST_VALUATOR,
    GFN_REQUEST_CHOICE, GFN_REQUEST_PICK, GFN_REQUEST_STRING
};

struct EchoPath
{
    std::vector<Gpoint> points;
    Glnbundl line;
    bool filled = false;
};

struct IndexedPattern;

struct EchoRectangle
{
    Grect rectangle;
    Gflbundl fill;
    std::shared_ptr<const IndexedPattern> pattern;
};

struct EchoLabel
{
    Gpoint anchor;
    std::string text;
};

struct InputEcho
{
    Glimit area;
    std::vector<EchoPath> paths;
    std::vector<EchoRectangle> rectangles;
    std::vector<EchoLabel> labels;
};

class InputEchoes
{
public:
    bool set(GFunction request, std::optional<InputEcho> echo)
    {
        const auto slot = std::find(inputRequests.begin(), inputRequests.end(), request);
        if (slot == inputRequests.end())
        {
            return false;
        }
        std::optional<InputEcho> &current = frames[slot - inputRequests.begin()];
        if (!echo && !current)
        {
            return false;
        }
        current = std::move(echo);
        return true;
    }

    const std::array<std::optional<InputEcho>, inputRequests.size()> &values() const
    {
        return frames;
    }

private:
    std::array<std::optional<InputEcho>, inputRequests.size()> frames;
};

class ContinuousInputModes
{
public:
    void set(GFunction function, Gimode mode, Gesw echo)
    {
        modes[function - GFN_SET_LOCATOR_MODE] =
            mode == GREQUEST ? std::nullopt : std::optional<Gesw>{echo};
    }

    bool active() const
    {
        return std::any_of(modes.begin(), modes.end(),
            [](const std::optional<Gesw> &mode) { return mode.has_value(); });
    }

    bool echoed() const
    {
        return std::find(modes.begin(), modes.end(), GECHO) != modes.end();
    }

private:
    std::array<std::optional<Gesw>, GFN_SET_STRING_MODE - GFN_SET_LOCATOR_MODE + 1> modes{};
};

class RequestInput
{
public:
    virtual ~RequestInput() = default;
    virtual bool begin(const InputPrompt &prompt) = 0;
    virtual InputEvent read() = 0;
    virtual InputEvent poll() { return {InputEventKind::Idle, {}}; }
    virtual void setContinuousPrompt([[maybe_unused]] const InputPrompt &prompt) {}
    virtual void stopContinuousInput() {}
    virtual void selectPollDevice([[maybe_unused]] std::optional<GFunction> request,
        [[maybe_unused]] Gint device) {}
    virtual GError changeMode([[maybe_unused]] GFunction function,
        [[maybe_unused]] Gint device, [[maybe_unused]] Gimode mode,
        [[maybe_unused]] Gesw echo)
    {
        return GERROR_EVENT_SAMPLE_MODE_NOT_AVAILABLE;
    }
    virtual void setEcho([[maybe_unused]] GFunction request,
        [[maybe_unused]] std::optional<InputEcho> echo) {}
    virtual void setDeviceEcho(GFunction request, Gint device, std::optional<InputEcho> echo)
    {
        if (device == 1)
        {
            setEcho(request, std::move(echo));
        }
    }
    void flashEcho(GFunction request, InputEcho echo)
    {
        setEcho(request, std::move(echo));
        waitForEcho();
        setEcho(request, std::nullopt);
    }
    virtual void waitForEcho() {}
    virtual void echoText([[maybe_unused]] std::string_view text,
        [[maybe_unused]] std::size_t cursor) {}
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
