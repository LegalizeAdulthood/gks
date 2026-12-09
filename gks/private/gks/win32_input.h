#pragma once

#include <gks/display_projection.h>
#include <gks/win32_window.h>

#include <windowsx.h>

#include <chrono>
#include <deque>
#include <thread>

namespace gks
{
using Win32PenHistory = std::vector<POINTER_PEN_INFO> (*)(UINT32 pointerId);

inline std::vector<POINTER_PEN_INFO> readWin32PenHistory(UINT32 pointerId)
{
    POINTER_PEN_INFO latest{};
    if (!GetPointerPenInfo(pointerId, &latest))
    {
        return {};
    }
    const UINT32 count = latest.pointerInfo.historyCount;
    if (count > 1 && count <= 512)
    {
        std::vector<POINTER_PEN_INFO> frames(count);
        UINT32 size = count;
        if (GetPointerPenInfoHistory(pointerId, &size, frames.data()) && size > 0 && size <= count)
        {
            frames.resize(size);
            return frames;
        }
    }
    return {latest};
}

inline bool isPromotedWin32PenMouse(LPARAM extraInfo)
{
    return (static_cast<ULONG_PTR>(extraInfo) & 0xffffff80) == 0xff515700;
}

class Win32Input : public RequestInput
{
public:
    explicit Win32Input(const HWND &window, Win32PenHistory penHistory = readWin32PenHistory)
        : window(window), penHistory(penHistory) {}

    void setScale(double scale) { deviceScale = scale; }
    double scale() const { return deviceScale; }
    const InputEchoes &echoes() const { return inputEchoes; }

    std::optional<LRESULT> windowMessage(HWND handle, UINT message, WPARAM wParam, LPARAM lParam)
    {
        if ((requestingInput || continuousModes.active())
            && (message == WM_POINTERDOWN || message == WM_POINTERUPDATE || message == WM_POINTERUP)
            && queuePenMessage(wParam))
        {
            PostMessageW(handle, WM_NULL, 0, 0);
            return 0;
        }
        if (message == WM_POINTERCAPTURECHANGED && activePen
            && *activePen == GET_POINTERID_WPARAM(wParam))
        {
            activePen.reset();
            penEvents.clear();
            penEvents.push_back({InputEventKind::Break, {}});
            PostMessageW(handle, WM_NULL, 0, 0);
            return 0;
        }
        if (requestingInput && (message == WM_KILLFOCUS || message == WM_CAPTURECHANGED))
        {
            interrupted = true;
            activePen.reset();
            penEvents.clear();
            pendingTrigger = false;
            PostMessageW(handle, WM_NULL, 0, 0);
        }
        if (message == WM_SETCURSOR && LOWORD(lParam) == HTCLIENT
            && (requestCursor || continuousModes.echoed()))
        {
            SetCursor(requestCursor ? requestCursor : LoadCursor(nullptr, IDC_CROSS));
            return TRUE;
        }
        return std::nullopt;
    }

    void dispatchPending()
    {
        MSG message{};
        while (window && !requestingInput && !continuousModes.active()
            && PeekMessageW(&message, window, 0, 0, PM_REMOVE))
        {
            if (message.message == WM_QUIT)
            {
                PostQuitMessage(static_cast<int>(message.wParam));
                return;
            }
            DispatchMessageW(&message);
        }
    }

    GError changeMode(GFunction function, [[maybe_unused]] Gint device,
        Gimode mode, Gesw echo) override
    {
        if (!window)
        {
            return GERROR_IO_ERROR_WHILE_READING_WS;
        }
        continuousModes.set(function, mode, echo);
        if (!continuousModes.echoed() && !requestingInput)
        {
            restoreInputTitle();
        }
        return GERROR_NONE;
    }

    void waitForEcho() override
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(80));
    }

    void setEcho(GFunction request, std::optional<gks::InputEcho> echo) override
    {
        if (inputEchoes.set(request, std::move(echo)) && window)
        {
            InvalidateRect(window, nullptr, FALSE);
            UpdateWindow(window);
        }
    }

    void stopContinuousInput() override
    {
        continuousModes = {};
        for (GFunction request : gks::inputRequests)
        {
            setEcho(request, std::nullopt);
        }
        if (!requestingInput)
        {
            restoreInputTitle();
            pendingTrigger = false;
            activePen.reset();
            penEvents.clear();
        }
    }

    bool begin(const gks::InputPrompt &prompt) override
    {
        if (!window)
        {
            return false;
        }
        requestingInput = true;
        requestFunction = prompt.function;
        SetCapture(window);
        if (prompt.echo == GECHO)
        {
            requestCursor = LoadCursor(nullptr, IDC_CROSS);
            previousCursor = SetCursor(requestCursor);
            if (!prompt.initialText.empty())
            {
                echoText(prompt.initialText, prompt.initialText.size());
            }
        }
        return true;
    }

    gks::InputEvent read() override { return nextInput(true); }
    gks::InputEvent poll() override { return nextInput(false); }

    gks::InputEvent nextInput(bool blocking)
    {
        using gks::InputEventKind;
        if (const std::optional<InputEvent> pen = takePenEvent())
        {
            return *pen;
        }
        if (pendingTrigger)
        {
            pendingTrigger = false;
            return {InputEventKind::Trigger, {}};
        }
        while (window && !interrupted)
        {
            MSG message{};
            if (blocking)
            {
                const BOOL received = GetMessageW(&message, window, 0, 0);
                if (received == -1)
                {
                    return {InputEventKind::Failed, {}};
                }
                if (!received)
                {
                    PostQuitMessage(static_cast<int>(message.wParam));
                    return {InputEventKind::Closed, {}};
                }
            }
            else if (!PeekMessageW(&message, window, 0, 0, PM_REMOVE))
            {
                return {InputEventKind::Idle, {}};
            }
            else if (message.message == WM_QUIT)
            {
                PostQuitMessage(static_cast<int>(message.wParam));
                return {InputEventKind::Closed, {}};
            }
            if (interrupted || !window)
            {
                break;
            }
            if (message.hwnd == window)
            {
                switch (message.message)
                {
                case WM_POINTERDOWN:
                case WM_POINTERUPDATE:
                case WM_POINTERUP:
                    if (queuePenMessage(message.wParam))
                    {
                        if (const std::optional<InputEvent> pen = takePenEvent())
                        {
                            return *pen;
                        }
                        continue;
                    }
                    break;
                case WM_LBUTTONDOWN:
                case WM_MOUSEMOVE:
                {
                    if (handledPen && isPromotedWin32PenMouse(GetMessageExtraInfo()))
                    {
                        continue;
                    }
                    pendingTrigger = message.message == WM_LBUTTONDOWN;
                    RECT client{};
                    GetClientRect(window, &client);
                    const Gpoint position{static_cast<Gfloat>(GET_X_LPARAM(message.lParam)),
                        static_cast<Gfloat>(client.bottom - 1 - GET_Y_LPARAM(message.lParam))};
                    return {InputEventKind::Position, gks::scaleDisplayPoint(position, 1 / deviceScale)};
                }
                case WM_RBUTTONDOWN:
                    if (handledPen && isPromotedWin32PenMouse(GetMessageExtraInfo()))
                    {
                        continue;
                    }
                    return {InputEventKind::Break, {}};
                case WM_KEYDOWN:
                    switch (message.wParam)
                    {
                    case VK_RETURN: return {InputEventKind::Trigger, {}};
                    case VK_ESCAPE: return {InputEventKind::Break, {}};
                    case VK_LEFT: return {InputEventKind::CursorLeft, {}};
                    case VK_RIGHT: return {InputEventKind::CursorRight, {}};
                    }
                    break;
                case WM_CHAR:
                    if (message.wParam == '\r')
                    {
                        return {InputEventKind::Trigger, {}};
                    }
                    if (message.wParam <= 127)
                    {
                        return {InputEventKind::Key, {}, static_cast<Gchar>(message.wParam)};
                    }
                    break;
                }
            }
            TranslateMessage(&message);
            DispatchMessageW(&message);
            if (const std::optional<InputEvent> pen = takePenEvent())
            {
                return *pen;
            }
        }
        return {window ? InputEventKind::Break : InputEventKind::Closed, {}};
    }

    void echoText(std::string_view text, std::size_t cursor) override
    {
        if (!window)
        {
            return;
        }
        if (!savedTitle)
        {
            const int length = GetWindowTextLengthW(window);
            std::wstring original(static_cast<std::size_t>(length) + 1, L'\0');
            const int copied = GetWindowTextW(window, original.data(), length + 1);
            original.resize(static_cast<std::size_t>(copied));
            savedTitle = std::move(original);
        }
        std::string title(text);
        title.insert(cursor, 1, '|');
        SetWindowTextA(window, title.c_str());
    }

    void end() override
    {
        requestingInput = false;
        requestFunction.reset();
        activePen.reset();
        penEvents.clear();
        if (window && GetCapture() == window)
        {
            ReleaseCapture();
        }
        restoreInputTitle();
        if (requestCursor)
        {
            SetCursor(previousCursor);
        }
        savedTitle.reset();
        requestCursor = nullptr;
        previousCursor = nullptr;
        interrupted = false;
        pendingTrigger = false;
    }

private:
    std::optional<InputEvent> takePenEvent()
    {
        if (penEvents.empty())
        {
            return std::nullopt;
        }
        const InputEvent result = penEvents.front();
        penEvents.pop_front();
        return result;
    }

    bool queuePenMessage(WPARAM wParam)
    {
        const UINT32 pointer = GET_POINTERID_WPARAM(wParam);
        if (activePen && activePen != pointer)
        {
            return false;
        }
        const std::vector<POINTER_PEN_INFO> frames = penHistory(pointer);
        if (frames.empty())
        {
            return false;
        }
        handledPen = true;
        RECT client{};
        if (!GetClientRect(window, &client))
        {
            return false;
        }
        for (auto frame = frames.crbegin(); frame != frames.crend(); ++frame)
        {
            if (queuePenFrame(*frame, pointer, client.bottom))
            {
                break;
            }
        }
        return true;
    }

    bool queuePenFrame(const POINTER_PEN_INFO &frame, UINT32 pointer, LONG clientBottom)
    {
        const POINTER_INFO &info = frame.pointerInfo;
        if ((info.pointerFlags & POINTER_FLAG_CANCELED)
            || info.ButtonChangeType == POINTER_CHANGE_SECONDBUTTON_DOWN
            || ((info.pointerFlags & POINTER_FLAG_DOWN) && (frame.penFlags & PEN_FLAG_BARREL)))
        {
            penEvents.clear();
            penEvents.push_back({InputEventKind::Break, {}});
            activePen.reset();
            return true;
        }
        POINT point = info.ptPixelLocation;
        if (!ScreenToClient(window, &point))
        {
            return false;
        }
        const bool down = (info.pointerFlags & POINTER_FLAG_DOWN) != 0;
        const bool up = (info.pointerFlags & POINTER_FLAG_UP) != 0;
        if (down)
        {
            activePen = pointer;
        }
        const Gpoint position{static_cast<Gfloat>(point.x), static_cast<Gfloat>(clientBottom - 1 - point.y)};
        InputEvent moved{InputEventKind::Position, gks::scaleDisplayPoint(position, 1 / deviceScale)};
        if (frame.penMask & PEN_MASK_PRESSURE)
        {
            moved.pressure = static_cast<Gfloat>(std::min<UINT32>(frame.pressure, 1024)) / 1024.0f;
        }
        constexpr unsigned strokeTarget = 1u << 1; // Stroke is second in inputRequests.
        const bool stroke = requestFunction == GFN_REQUEST_STROKE;
        if (!requestingInput && !activePen)
        {
            moved.targets = ((1u << inputRequests.size()) - 1u) & ~strokeTarget;
        }
        if (!stroke || activePen)
        {
            penEvents.push_back(moved);
        }
        if ((down && !stroke) || (up && activePen))
        {
            InputEvent trigger{InputEventKind::Trigger, {}};
            if (!requestingInput)
            {
                if (up)
                {
                    trigger.target = GFN_REQUEST_STROKE;
                }
                else
                {
                    trigger.targets = ((1u << inputRequests.size()) - 1u) & ~strokeTarget;
                }
            }
            if (!up || stroke || !requestingInput)
            {
                penEvents.push_back(trigger);
            }
        }
        if (up)
        {
            activePen.reset();
        }
        return false;
    }

    std::optional<std::wstring> savedTitle;
    HCURSOR requestCursor = nullptr;
    HCURSOR previousCursor = nullptr;
    void restoreInputTitle()
    {
        if (window && savedTitle)
        {
            SetWindowTextW(window, savedTitle->c_str());
        }
        savedTitle.reset();
    }

    gks::InputEchoes inputEchoes;
    gks::ContinuousInputModes continuousModes;
    bool requestingInput = false;
    bool interrupted = false;
    bool pendingTrigger = false;
    const HWND &window;
    Win32PenHistory penHistory;
    std::optional<GFunction> requestFunction;
    std::optional<UINT32> activePen;
    std::deque<InputEvent> penEvents;
    bool handledPen = false;
    double deviceScale = 1;

};
}
