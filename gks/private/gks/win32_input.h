#pragma once

#include <gks/display_projection.h>
#include <gks/win32_window.h>

#include <windowsx.h>

#include <chrono>
#include <thread>

namespace gks
{
class Win32Input : public RequestInput
{
public:
    explicit Win32Input(const HWND &window) : window(window) {}

    void setScale(double scale) { deviceScale = scale; }
    double scale() const { return deviceScale; }
    const InputEchoes &echoes() const { return inputEchoes; }

    std::optional<LRESULT> windowMessage(HWND handle, UINT message, LPARAM lParam)
    {
        if (requestingInput && (message == WM_KILLFOCUS || message == WM_CAPTURECHANGED))
        {
            interrupted = true;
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
        }
    }

    bool begin(const gks::InputPrompt &prompt) override
    {
        if (!window)
        {
            return false;
        }
        requestingInput = true;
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
                case WM_LBUTTONDOWN:
                case WM_MOUSEMOVE:
                {
                    pendingTrigger = message.message == WM_LBUTTONDOWN;
                    RECT client{};
                    GetClientRect(window, &client);
                    const Gpoint position{static_cast<Gfloat>(GET_X_LPARAM(message.lParam)),
                        static_cast<Gfloat>(client.bottom - 1 - GET_Y_LPARAM(message.lParam))};
                    return {InputEventKind::Position, gks::scaleDisplayPoint(position, 1 / deviceScale)};
                }
                case WM_RBUTTONDOWN: return {InputEventKind::Break, {}};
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
    double deviceScale = 1;

};
}
