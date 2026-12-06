#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace gks
{
inline HWND createDisplayWindow(const wchar_t *className, WNDPROC procedure, void *owner,
    int width, int height)
{
    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW definition{};
    definition.lpfnWndProc = procedure;
    definition.hInstance = instance;
    definition.lpszClassName = className;
    if (!RegisterClassW(&definition) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
    {
        return nullptr;
    }

    constexpr DWORD style = WS_OVERLAPPEDWINDOW;
    RECT bounds{0, 0, width, height};
    if (!AdjustWindowRect(&bounds, style, FALSE))
    {
        return nullptr;
    }
    return CreateWindowExW(0, className, L"GKS", style, CW_USEDEFAULT, CW_USEDEFAULT,
        bounds.right - bounds.left, bounds.bottom - bounds.top, nullptr, nullptr, instance, owner);
}
}
