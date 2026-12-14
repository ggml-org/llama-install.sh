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
#include <wchar.h>
#include <windows.h>
#endif

static int
supports(int arch, int device_arch)
{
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
#endif

    const int arch[] = { PROBE_ARCH };
    int version[] = { PROBE_VERSION };
    const int n_arch = sizeof(arch) / sizeof(arch[0]);

    int driver = 0;

    if (cuDriverGetVersion(&driver) != CUDA_SUCCESS)
        return 1;

    if (cuInit(0) != CUDA_SUCCESS)
        return 2;

    int count = 0;

    if (cuDeviceGetCount(&count) != CUDA_SUCCESS || !count)
        return 3;

    int min_arch = 0, max_arch = 0;

    for (int i = 0; i < count; i++) {
        CUdevice device;

        if (cuDeviceGet(&device, i) != CUDA_SUCCESS)
            continue;

        int major = 0, minor = 0;

        if (cuDeviceGetAttribute(&major, CU_DEVICE_ATTRIBUTE_COMPUTE_CAPABILITY_MAJOR, device) != CUDA_SUCCESS ||
            cuDeviceGetAttribute(&minor, CU_DEVICE_ATTRIBUTE_COMPUTE_CAPABILITY_MINOR, device) != CUDA_SUCCESS)
            continue;

        int device_arch = major * 10 + minor;

        if (!min_arch || device_arch < min_arch)
            min_arch = device_arch;

        if (device_arch > max_arch)
            max_arch = device_arch;
    }
    int status = 4;

    for (;;) {
        int best = -1;

        for (int i = 0; i < n_arch; i++) {
            int v = version[i];
            if (!v || driver < (v / 10) * 1000 + (v % 10) * 10)
                continue;
            if (!supports(arch[i], min_arch) || !supports(arch[i], max_arch))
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
        if (!LoadLibraryW(blas)) {
            for (int i = 0; i < n_arch; i++)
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
