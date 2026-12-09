#include <gks/calcomp_provider.h>

#include <stdio.h>
#include <string.h>

static int32_t GKS_CALCOMP_CALL fixture_open(const GcalcompDeviceV1 *device,
    const char *address, void **handle)
{
    static const char prefix[] = "record://";
    if (strncmp(address, prefix, sizeof(prefix) - 1) != 0)
    {
        return GKS_CALCOMP_ERROR;
    }
    FILE *stream = fopen(address + sizeof(prefix) - 1, "wb");
    if (!stream)
    {
        return GKS_CALCOMP_ERROR;
    }
    fprintf(stream, "open %u %u %u\n", (unsigned)device->model,
        (unsigned)device->step_micrometers, (unsigned)device->max_steps_per_second);
    fflush(stream);
    *handle = stream;
    return GKS_CALCOMP_OK;
}

static int32_t GKS_CALCOMP_CALL fixture_submit(void *handle,
    const GcalcompCommand *commands, uint32_t count, uint32_t *completed)
{
    FILE *stream = handle;
    *completed = 0;
    for (uint32_t index = 0; index < count; ++index)
    {
        if (fprintf(stream, "%u\n", (unsigned)commands[index]) < 0 || fflush(stream) != 0)
        {
            return GKS_CALCOMP_ERROR;
        }
        ++*completed;
    }
    return GKS_CALCOMP_OK;
}

static void GKS_CALCOMP_CALL fixture_close(void *handle)
{
    FILE *stream = handle;
    fputs("close\n", stream);
    fclose(stream);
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
