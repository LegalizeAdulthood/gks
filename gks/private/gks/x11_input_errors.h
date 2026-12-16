#pragma once

#include <X11/Xlib.h>

#include <atomic>
#include <mutex>

namespace gks
{
// libXi reports stale device IDs through Xlib's error handler, sometimes
// after the request returns. Keep the handler scoped to these operations.
class X11InputErrors
{
public:
    explicit X11InputErrors(Display *connection) : display(connection)
    {
        XSync(display, False);
        current = this;
        previous = XSetErrorHandler(onError);
    }

    ~X11InputErrors()
    {
        XSetErrorHandler(previous.load());
        current = nullptr;
    }

    X11InputErrors(const X11InputErrors &) = delete;
    X11InputErrors &operator=(const X11InputErrors &) = delete;

    bool checked()
    {
        XSync(display, False);
        return !failed;
    }

private:
    static int onError(Display *connection, XErrorEvent *error)
    {
        if (current && current->display == connection)
        {
            current->failed = true;
            return 0;
        }
        const XErrorHandler handler = previous.load();
        return handler ? handler(connection, error) : 0;
    }

    inline static std::mutex handlerMutex;
    inline static thread_local X11InputErrors *current = nullptr;
    inline static std::atomic<XErrorHandler> previous = nullptr;

    const std::lock_guard<std::mutex> lock{handlerMutex};
    Display *display;
    bool failed = false;
};
}
