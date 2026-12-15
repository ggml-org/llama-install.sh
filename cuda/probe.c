#include <stdio.h>
#include <stdlib.h>
#include <cuda.h>

#ifndef PROBE_ARCH
#error "Please define PROBE_ARCH"
#endif

#ifndef PROBE_VERSION
#error "Please define PROBE_VERSION"
#endif

#ifdef __linux__
#include <sys/epoll.h>
#endif

#ifdef _WIN32
#include <cublas_v2.h>
#include <wchar.h>
#include <windows.h>
typedef cublasStatus_t (CUBLASWINAPI *cublas_create_fn)(cublasHandle_t *);
typedef cublasStatus_t (CUBLASWINAPI *cublas_destroy_fn)(cublasHandle_t);
#endif

#define MAX_DEVICES 16 // GGML_CUDA_MAX_DEVICES

static int
supports(int arch, int device_arch)
{
    // llama.cpp builds SM 12.x as architecture-specific 12xa.
    if (arch / 10 == 12)
        return arch == device_arch;
    return arch / 10 == device_arch / 10 && arch <= device_arch;
}

int
main(void)
{
#ifdef __linux__
    // Force GLIBC_2.35, waiting for a better solution
    if (getenv("_probe_glibc_floor"))
        (void)epoll_pwait2(-1, &(struct epoll_event){0}, 0, NULL, NULL);
#elif defined(_WIN32)
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
#endif

    const int arch[] = { PROBE_ARCH };
    int version[] = { PROBE_VERSION };
    const int n_builds = sizeof(arch) / sizeof(arch[0]);
    _Static_assert(sizeof(arch) == sizeof(version), "Missing CUDA build version");

    if (cuInit(0) != CUDA_SUCCESS)
        return 2;

    int driver = 0;
    if (cuDriverGetVersion(&driver) != CUDA_SUCCESS)
        return 1;

    int count = 0;
    if (cuDeviceGetCount(&count) != CUDA_SUCCESS || count <= 0)
        return 3;

    if (count > MAX_DEVICES)
        return 4;

    struct range {
        int min, max, count;
        CUdevice devices[MAX_DEVICES];
    } discrete = {0}, integrated = {0};

    for (int i = 0; i < count; i++) {
        CUdevice device;

        if (cuDeviceGet(&device, i) != CUDA_SUCCESS)
            return 4;

        int major, minor, igpu = 0;

        if (cuDeviceGetAttribute(&major, CU_DEVICE_ATTRIBUTE_COMPUTE_CAPABILITY_MAJOR, device) != CUDA_SUCCESS ||
            cuDeviceGetAttribute(&minor, CU_DEVICE_ATTRIBUTE_COMPUTE_CAPABILITY_MINOR, device) != CUDA_SUCCESS ||
            (count > 1 && cuDeviceGetAttribute(&igpu, CU_DEVICE_ATTRIBUTE_INTEGRATED, device) != CUDA_SUCCESS))
            return 4;

        struct range *r = igpu ? &integrated : &discrete;
        r->devices[r->count++] = device;
        int sm = major * 10 + minor;

        if (!r->min || sm < r->min)
            r->min = sm;
        if (sm > r->max)
            r->max = sm;
    }

    // llama.cpp uses integrated GPUs by default only when there are no discrete GPUs.
    const struct range gpus = discrete.max ? discrete : integrated;
    int status = 4;
    for (;;) {
        // Prefer the highest SM shared by the selected GPUs, then the newest toolkit.
        int best = -1;
        for (int i = 0; i < n_builds; i++) {
            int v = version[i];
            if (!v || driver < (v / 10) * 1000 + (v % 10) * 10)
                continue;
            if (!supports(arch[i], gpus.min) || !supports(arch[i], gpus.max))
                continue;
            if (best < 0 || arch[i] > arch[best] || (arch[i] == arch[best] && v > version[best]))
                best = i;
        }
        if (best < 0)
            return status;

#ifdef _WIN32
        int major = version[best] / 10;
        wchar_t blas[32];
        swprintf(blas, 32, L"cublas64_%d.dll", major);
        HMODULE lib = LoadLibraryW(blas);

        cublas_create_fn create = lib ? (cublas_create_fn)GetProcAddress(lib, "cublasCreate_v2") : NULL;
        cublas_destroy_fn destroy = lib ? (cublas_destroy_fn)GetProcAddress(lib, "cublasDestroy_v2") : NULL;
        int ok = create && destroy;

        for (int i = 0; ok && i < gpus.count; i++) {
            CUcontext ctx;
            if (cuDevicePrimaryCtxRetain(&ctx, gpus.devices[i]) != CUDA_SUCCESS ||
                cuCtxSetCurrent(ctx) != CUDA_SUCCESS)
                return 4;

            cublasHandle_t handle;
            cublasStatus_t res = create(&handle);
            if (res == CUBLAS_STATUS_SUCCESS)
                destroy(handle);

            cuCtxSetCurrent(NULL);
            cuDevicePrimaryCtxRelease(gpus.devices[i]);

            if (res == CUBLAS_STATUS_ALLOC_FAILED)
                return 4;
            ok = res == CUBLAS_STATUS_SUCCESS;
        }
        if (!ok) {
            // All builds of this CUDA major use the same cuBLAS DLL.
            for (int i = 0; i < n_builds; i++)
                if (version[i] / 10 == major)
                    version[i] = 0;
            status = 5;
            continue;
        }
        printf("%d %d\n", arch[best], major);
#else
        printf("%d\n", arch[best]);
#endif
        return 0;
    }
}
