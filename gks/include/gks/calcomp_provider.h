#ifndef GKS_CALCOMP_PROVIDER_H
#define GKS_CALCOMP_PROVIDER_H

#include <stdint.h>

#if defined(_WIN32)
# define GKS_CALCOMP_CALL __cdecl
#else
# define GKS_CALCOMP_CALL
#endif

#if defined(GKS_CALCOMP_BUILD_PROVIDER) && defined(_WIN32)
# define GKS_CALCOMP_EXPORT __declspec(dllexport)
#elif defined(GKS_CALCOMP_BUILD_PROVIDER) && (defined(__GNUC__) || defined(__clang__))
# define GKS_CALCOMP_EXPORT __attribute__((visibility("default")))
#else
# define GKS_CALCOMP_EXPORT
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define GKS_CALCOMP_ABI_V1 1u
#define GKS_CALCOMP_PROVIDER_V1_SYMBOL "gks_calcomp_provider_v1"

typedef uint8_t GcalcompCommand;
enum
{
    GKS_CALCOMP_X_NEG_Y_NEG = 0,
    GKS_CALCOMP_X_NEG = 1,
    GKS_CALCOMP_X_NEG_Y_POS = 2,
    GKS_CALCOMP_Y_NEG = 3,
    GKS_CALCOMP_Y_POS = 4,
    GKS_CALCOMP_X_POS_Y_NEG = 5,
    GKS_CALCOMP_X_POS = 6,
    GKS_CALCOMP_X_POS_Y_POS = 7,
    GKS_CALCOMP_PEN_UP = 8,
    GKS_CALCOMP_PEN_DOWN = 9
};

enum
{
    GKS_CALCOMP_OK = 0,
    GKS_CALCOMP_ERROR = 1
};

typedef struct GcalcompDeviceV1
{
    uint32_t model;
    uint32_t step_micrometers;
    uint32_t max_steps_per_second;
} GcalcompDeviceV1;

typedef struct GcalcompProviderV1
{
    uint32_t abi_version;
    uint32_t struct_size;

    /* Returns OK with a non-null handle. On failure it releases its resources
       and leaves handle null. The address is an opaque, NUL-terminated string.
       Copy any inputs needed beyond the call. Do not move or home on open. */
    int32_t (GKS_CALCOMP_CALL *open)(const GcalcompDeviceV1 *device,
        const char *address, void **handle);

    /* Execute in order. A diagonal is one step. Store the length of the
       confirmed prefix in completed. OK requires completed == count.
       On error stop the batch. The first unconfirmed command may have run,
       so callers must stop motion on this handle. Do not retain commands.
       Pace at or below the requested rate and wait for completion before OK. */
    int32_t (GKS_CALCOMP_CALL *submit)(void *handle, const GcalcompCommand *commands,
        uint32_t count, uint32_t *completed);

    /* Attempt to idle the outputs and release the handle even after an error.
       Do not issue movement or home on close. Calls on a handle are serial. */
    void (GKS_CALCOMP_CALL *close)(void *handle);
} GcalcompProviderV1;

typedef const GcalcompProviderV1 *(GKS_CALCOMP_CALL *GcalcompProviderEntryV1)(void);

/* Export this function with C linkage. The table lives until library unload.
   Separate opens must return independent handles or reject an occupied port.
   Exceptions and provider-owned allocations must stay inside the library. */
GKS_CALCOMP_EXPORT const GcalcompProviderV1 *GKS_CALCOMP_CALL gks_calcomp_provider_v1(void);

#ifdef __cplusplus
}
#endif

#endif
