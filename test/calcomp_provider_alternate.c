#include <gks/calcomp_provider.h>

#include <stdio.h>
#include <string.h>

static int32_t GKS_CALCOMP_CALL open_raw(const GcalcompDeviceV1 *device,
    const char *address, void **handle)
{
    static const char prefix[] = "raw://";
    if (device->model != 565 || strncmp(address, prefix, sizeof(prefix) - 1) != 0)
    {
        return GKS_CALCOMP_ERROR;
    }
    *handle = fopen(address + sizeof(prefix) - 1, "wb");
    return *handle ? GKS_CALCOMP_OK : GKS_CALCOMP_ERROR;
}

static int32_t GKS_CALCOMP_CALL submit_raw(void *handle, const GcalcompCommand *commands,
    uint32_t count, uint32_t *completed)
{
    FILE *stream = handle;
    *completed = (uint32_t)fwrite(commands, sizeof(*commands), count, stream);
    if (fflush(stream) != 0)
    {
        *completed = 0;
    }
    return *completed == count ? GKS_CALCOMP_OK : GKS_CALCOMP_ERROR;
}

static void GKS_CALCOMP_CALL close_raw(void *handle)
{
    fclose(handle);
}

const GcalcompProviderV1 *GKS_CALCOMP_CALL gks_calcomp_provider_v1(void)
{
    static const GcalcompProviderV1 provider = {
        GKS_CALCOMP_ABI_V1, sizeof(GcalcompProviderV1), open_raw, submit_raw, close_raw
    };
    return &provider;
}
