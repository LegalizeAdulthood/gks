#include <calcomp_parallel.h>

#include <fcntl.h>
#include <linux/ppdev.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <thread>

namespace
{
class PpdevPort : public calcomp_sample::ParallelPort
{
public:
    ~PpdevPort() override
    {
        if (descriptor >= 0)
        {
            release();
        }
    }

    bool claim(const char *address) override
    {
        const int device = ::open(address, O_RDWR | O_CLOEXEC);
        if (device < 0)
        {
            return false;
        }
        if (ioctl(device, PPEXCL) != 0 || ioctl(device, PPCLAIM) != 0)
        {
            ::close(device);
            return false;
        }
        descriptor = device;
        return true;
    }

    bool dataForward() override
    {
        int direction = 0;
        return ioctl(descriptor, PPDATADIR, &direction) == 0;
    }

    bool write(unsigned char bits) override
    {
        return ioctl(descriptor, PPWDATA, &bits) == 0;
    }

    bool wait(std::chrono::microseconds time) override
    {
        std::this_thread::sleep_for(time);
        return true;
    }

    void release() override
    {
        ioctl(descriptor, PPRELEASE);
        ::close(descriptor);
        descriptor = -1;
    }

private:
    int descriptor = -1;
};

int32_t GKS_CALCOMP_CALL openPlotter(const GcalcompDeviceV1 *device,
    const char *address, void **handle)
{
    *handle = nullptr;
    try
    {
        *handle = calcomp_sample::ParallelPlotter::open(
            std::make_unique<PpdevPort>(), *device, address).release();
        return *handle ? GKS_CALCOMP_OK : GKS_CALCOMP_ERROR;
    }
    catch (...)
    {
        return GKS_CALCOMP_ERROR;
    }
}

int32_t GKS_CALCOMP_CALL submitPlotter(void *handle, const GcalcompCommand *commands,
    uint32_t count, uint32_t *completed)
{
    try
    {
        return static_cast<calcomp_sample::ParallelPlotter *>(handle)->submit(commands, count, *completed);
    }
    catch (...)
    {
        return GKS_CALCOMP_ERROR;
    }
}

void GKS_CALCOMP_CALL closePlotter(void *handle)
{
    delete static_cast<calcomp_sample::ParallelPlotter *>(handle);
}
}

const GcalcompProviderV1 *GKS_CALCOMP_CALL gks_calcomp_provider_v1(void)
{
    static const GcalcompProviderV1 provider{
        GKS_CALCOMP_ABI_V1, sizeof(GcalcompProviderV1), openPlotter, submitPlotter, closePlotter};
    return &provider;
}
