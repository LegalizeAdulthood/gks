#include <gks/gks.h>
#include <gks/gkserror.h>

static Gint last_error = GERROR_NONE;

Gint gerrorhand(Gint error, Gint function, Gfile *log)
{
    (void)function;
    (void)log;
    last_error = error;
    return GERROR_NONE;
}

int main(void)
{
    gclosegks();

    return last_error == GERROR_NOT_STATE_GKOP ? 0 : 1;
}
