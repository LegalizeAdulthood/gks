#include <gks/calcomp_drum.h>
#include <gks/calcomp_provider.h>

#include <algorithm>
#include <filesystem>
#include <limits>
#include <utility>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace
{
#ifdef _WIN32
using Module = HMODULE;

Module loadModule(const std::filesystem::path &path)
{
    return LoadLibraryExW(path.c_str(), nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
}

GcalcompProviderEntryV1 providerEntry(Module module)
{
    return reinterpret_cast<GcalcompProviderEntryV1>(
        GetProcAddress(module, GKS_CALCOMP_PROVIDER_V1_SYMBOL));
}

void unloadModule(Module module)
{
    FreeLibrary(module);
}
#else
using Module = void *;

Module loadModule(const std::filesystem::path &path)
{
    return dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
}

GcalcompProviderEntryV1 providerEntry(Module module)
{
    return reinterpret_cast<GcalcompProviderEntryV1>(dlsym(module, GKS_CALCOMP_PROVIDER_V1_SYMBOL));
}

void unloadModule(Module module)
{
    dlclose(module);
}
#endif

class ProviderStream : public gks::TerminalByteSink
{
public:
    explicit ProviderStream(const std::filesystem::path &path) : module(loadModule(path)) {}

    ~ProviderStream() override
    {
        closeDevice();
        if (module)
        {
            unloadModule(module);
        }
    }

    bool open(const GcalcompDeviceV1 &device, const char *address)
    {
        const GcalcompProviderEntryV1 entry = module ? providerEntry(module) : nullptr;
        provider = entry ? entry() : nullptr;
        if (!provider || provider->abi_version != GKS_CALCOMP_ABI_V1
            || provider->struct_size < sizeof(GcalcompProviderV1)
            || !provider->open || !provider->submit || !provider->close)
        {
            return false;
        }
        return provider->open(&device, address, &handle) == GKS_CALCOMP_OK && handle;
    }

    gks::TerminalWriteResult writeSome(std::string_view bytes) override
    {
        if (!handle)
        {
            return {0, true};
        }
        const uint32_t count = static_cast<uint32_t>(std::min<std::size_t>(
            bytes.size(), std::numeric_limits<uint32_t>::max()));
        const GcalcompCommand *commands = reinterpret_cast<const GcalcompCommand *>(bytes.data());
        uint32_t completed = 0;
        const int32_t status = provider->submit(handle, commands, count, &completed);
        if (status == GKS_CALCOMP_OK && completed == count)
        {
            return {completed, false};
        }

        // The first unconfirmed step may have occurred. Close now so the
        // provider can idle its outputs, and never send another command.
        closeDevice();
        return {completed <= count ? completed : 0, true};
    }

private:
    void closeDevice()
    {
        if (handle)
        {
            provider->close(std::exchange(handle, nullptr));
        }
    }

    const Module module;
    const GcalcompProviderV1 *provider = nullptr;
    void *handle = nullptr;
};
}

std::unique_ptr<gks::TerminalByteSink> gks::openCalcompProviderStream(
    std::string_view library, const char *address, const CalcompDrumModel &model)
{
    std::error_code error;
    const std::filesystem::path path = std::filesystem::absolute(std::filesystem::u8path(library), error);
    if (error)
    {
        return nullptr;
    }

    std::unique_ptr<ProviderStream> stream = std::make_unique<ProviderStream>(path);
    const GcalcompDeviceV1 device{static_cast<uint32_t>(model.number),
        static_cast<uint32_t>(model.stepMicrometers), static_cast<uint32_t>(model.maxStepsPerSecond)};
    if (!stream->open(device, address))
    {
        return nullptr;
    }
    return stream;
}
