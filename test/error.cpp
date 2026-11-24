#include <error.h>

std::vector<Error> g_recordedErrors;
std::function<void()> g_errorObserver;

Gint gerrorhand(Gint errNum, Gint funcName, Gfile *errFile)
{
    g_recordedErrors.push_back({static_cast<GError>(errNum), static_cast<GFunction>(funcName)});
    if (g_errorObserver)
    {
        g_errorObserver();
    }
    return GERROR_NONE;
}
