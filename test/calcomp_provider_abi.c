#include <gks/calcomp_provider.h>

#include <stdio.h>
#include <string.h>

int main(void)
{
    const GcalcompProviderV1 *provider = gks_calcomp_provider_v1();
    if (provider->abi_version != GKS_CALCOMP_ABI_V1 || provider->struct_size < sizeof(*provider))
    {
        return 1;
    }

    const char *address = "calcomp-provider-abi.txt";
    const GcalcompDeviceV1 device = {565, 100, 250};
    void *handle = NULL;
    if (provider->open(&device, "record://calcomp-provider-abi.txt", &handle) != GKS_CALCOMP_OK)
    {
        return 2;
    }
    const GcalcompCommand commands[] = {GKS_CALCOMP_X_POS_Y_POS, GKS_CALCOMP_PEN_UP};
    uint32_t completed = 0;

    const int32_t status = provider->submit(handle, commands, 2, &completed);

    provider->close(handle);
    FILE *stream = fopen(address, "rb");
    if (!stream)
    {
        return 3;
    }
    char output[120] = {0};
    fread(output, 1, sizeof(output) - 1, stream);
    fclose(stream);
    remove(address);
    return status == GKS_CALCOMP_OK && completed == 2
        && strcmp(output, "open 565 100 250\n7\n8\nclose\n") == 0 ? 0 : 4;
}
