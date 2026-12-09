#include <gks/calcomp_provider.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct FixtureHandle
{
    FILE *stream;
    int fail;
} FixtureHandle;

static int32_t GKS_CALCOMP_CALL fixture_open(const GcalcompDeviceV1 *device,
    const char *address, void **handle)
{
    static const char prefix[] = "record://";
    if (strncmp(address, prefix, sizeof(prefix) - 1) != 0)
    {
        return GKS_CALCOMP_ERROR;
    }
    address += sizeof(prefix) - 1;
    static const char fault[] = "fault|";
    const int fail = strncmp(address, fault, sizeof(fault) - 1) == 0;
    FILE *stream = fopen(address + (fail ? sizeof(fault) - 1 : 0), "wb");
    if (!stream)
    {
        return GKS_CALCOMP_ERROR;
    }
    FixtureHandle *state = malloc(sizeof(*state));
    if (!state)
    {
        fclose(stream);
        return GKS_CALCOMP_ERROR;
    }
    state->stream = stream;
    state->fail = fail;
    fprintf(stream, "open %u %u %u\n", (unsigned)device->model,
        (unsigned)device->step_micrometers, (unsigned)device->max_steps_per_second);
    fflush(stream);
    *handle = state;
    return GKS_CALCOMP_OK;
}

static int32_t GKS_CALCOMP_CALL fixture_submit(void *handle,
    const GcalcompCommand *commands, uint32_t count, uint32_t *completed)
{
    FixtureHandle *state = handle;
    *completed = 0;
    for (uint32_t index = 0; index < count; ++index)
    {
        if (state->fail && index == 1)
        {
            fprintf(state->stream, "uncertain %u\n", (unsigned)commands[index]);
            fflush(state->stream);
            return GKS_CALCOMP_ERROR;
        }
        if (fprintf(state->stream, "%u\n", (unsigned)commands[index]) < 0
            || fflush(state->stream) != 0)
        {
            return GKS_CALCOMP_ERROR;
        }
        ++*completed;
    }
    return GKS_CALCOMP_OK;
}

static void GKS_CALCOMP_CALL fixture_close(void *handle)
{
    FixtureHandle *state = handle;
    fputs("close\n", state->stream);
    fclose(state->stream);
    free(state);
}

#if !defined(FIXTURE_NO_ENTRY)
const GcalcompProviderV1 *GKS_CALCOMP_CALL gks_calcomp_provider_v1(void)
{
    static const GcalcompProviderV1 provider = {
#if defined(FIXTURE_BAD_VERSION)
        2,
#else
        GKS_CALCOMP_ABI_V1,
#endif
        sizeof(GcalcompProviderV1), fixture_open, fixture_submit, fixture_close
    };
    return &provider;
}
#endif
