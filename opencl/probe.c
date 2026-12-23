#ifdef __linux__
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <spawn.h>
#include <unistd.h>
#endif

#ifdef _WIN32
#include <windows.h>
#endif

#define CL_TARGET_OPENCL_VERSION 300
#include <CL/cl.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Exit 0 and print the device name when ggml's OpenCL backend would accept
// a device. The build enables the Adreno kernels, so only Adreno GPUs pass;
// other GPUs are left to the Vulkan build. The checks follow
// ggml_opencl_probe_devices and ggml_opencl_is_device_supported.

struct probe {
    cl_platform_id platform;
    cl_uint count;
    cl_device_id *devices;
};

static int
has_gpu(cl_device_id *devices, cl_uint count)
{
    for (cl_uint i = 0; i < count; i++) {
        cl_device_type type = 0;

        if (clGetDeviceInfo(devices[i], CL_DEVICE_TYPE, sizeof(type), &type, NULL) == CL_SUCCESS &&
            type == CL_DEVICE_TYPE_GPU)
            return 1;
    }
    return 0;
}

static int
get_devices(cl_platform_id platform, cl_device_id **devices, cl_uint *count)
{
    *devices = NULL;
    *count = 0;

    if (clGetDeviceIDs(platform, CL_DEVICE_TYPE_ALL, 0, NULL, count) != CL_SUCCESS || !*count)
        return 0;

    *devices = calloc(*count, sizeof(cl_device_id));

    if (!*devices || clGetDeviceIDs(platform, CL_DEVICE_TYPE_ALL, *count, *devices, NULL) != CL_SUCCESS) {
        free(*devices);
        *devices = NULL;
        *count = 0;
        return 0;
    }
    return 1;
}

// ggml uses the devices of the first platform that has a GPU.
static int
probe_setup(struct probe *p)
{
    cl_uint count = 0;

    if (clGetPlatformIDs(0, NULL, &count) != CL_SUCCESS || !count)
        return 1;

    cl_platform_id *platforms = calloc(count, sizeof(cl_platform_id));

    if (!platforms)
        return 3;

    if (clGetPlatformIDs(count, platforms, NULL) != CL_SUCCESS) {
        free(platforms);
        return 4;
    }

    for (cl_uint i = 0; !p->devices && i < count; i++) {
        if (!get_devices(platforms[i], &p->devices, &p->count))
            continue;

        if (has_gpu(p->devices, p->count)) {
            p->platform = platforms[i];
        } else {
            free(p->devices);
            p->devices = NULL;
            p->count = 0;
        }
    }
    free(platforms);
    return p->devices ? 0 : 5;
}

static void
probe_cleanup(struct probe *p)
{
    free(p->devices);
}

static char *
get_string(cl_device_id device, cl_device_info param)
{
    size_t size = 0;

    if (clGetDeviceInfo(device, param, 0, NULL, &size) != CL_SUCCESS || !size)
        return NULL;

    char *s = calloc(size + 1, 1);

    if (s && clGetDeviceInfo(device, param, size, s, NULL) != CL_SUCCESS) {
        free(s);
        return NULL;
    }
    return s;
}

static int
get_version_major(const char *s, const char *prefix)
{
    size_t len = strlen(prefix);

    if (!s || strncmp(s, prefix, len))
        return 0;
    return atoi(s + len);
}

static int
get_platform_version_major(cl_platform_id platform)
{
    char version[256] = { 0 };

    if (clGetPlatformInfo(platform, CL_PLATFORM_VERSION, sizeof(version) - 1, version, NULL) != CL_SUCCESS)
        return 0;
    return get_version_major(version, "OpenCL ");
}

// The OpenCL C version ggml compiles its kernels for.
static int
get_opencl_c_version_major(cl_platform_id platform, cl_device_id device)
{
    char *s = get_string(device, CL_DEVICE_VERSION);
    int device_major = get_version_major(s, "OpenCL ");
    int major = 0;

    free(s);

    if (get_platform_version_major(platform) >= 3 && device_major >= 3) {
        size_t size = 0;

        if (clGetDeviceInfo(device, CL_DEVICE_OPENCL_C_ALL_VERSIONS, 0, NULL, &size) == CL_SUCCESS && size) {
            cl_name_version *versions = calloc(1, size);

            if (versions &&
                clGetDeviceInfo(device, CL_DEVICE_OPENCL_C_ALL_VERSIONS, size, versions, NULL) == CL_SUCCESS) {
                for (size_t i = 0; i < size / sizeof(cl_name_version); i++) {
                    if ((int)CL_VERSION_MAJOR(versions[i].version) > major)
                        major = CL_VERSION_MAJOR(versions[i].version);
                }
                free(versions);
                return major;
            }
            free(versions);
        }
    }
    s = get_string(device, CL_DEVICE_OPENCL_C_VERSION);
    major = get_version_major(s, "OpenCL C ");
    free(s);
    return major;
}

static int
is_adreno(cl_device_id device)
{
    char *name = get_string(device, CL_DEVICE_NAME);
    char *version = get_string(device, CL_DEVICE_VERSION);
    int ret = (name && (strstr(name, "Adreno") || strstr(name, "Qualcomm"))) ||
              (version && strstr(version, "Adreno"));

    free(name);
    free(version);
    return ret;
}

static int
device_is_usable(cl_platform_id platform, cl_device_id device)
{
    if (!is_adreno(device))
        return 0;

    int major = get_opencl_c_version_major(platform, device);

    if (major < 2)
        return 0;

    char *ext = get_string(device, CL_DEVICE_EXTENSIONS);
    int ok = ext && strstr(ext, "cl_khr_fp16") &&
             (major != 3 || strstr(ext, "cl_khr_subgroups") || strstr(ext, "cl_intel_subgroups"));

    free(ext);

    if (!ok)
        return 0;

    cl_uint align = 0;

    if (clGetDeviceInfo(device, CL_DEVICE_MEM_BASE_ADDR_ALIGN, sizeof(align), &align, NULL) != CL_SUCCESS ||
        !align || align % 8)
        return 0;

    cl_ulong max_alloc = 0;

    if (clGetDeviceInfo(device, CL_DEVICE_MAX_MEM_ALLOC_SIZE, sizeof(max_alloc), &max_alloc, NULL) != CL_SUCCESS ||
        !max_alloc)
        return 0;

    return 1;
}

int
main(void)
{
#ifdef __linux__
    // Force GLIBC_2.29, waiting for a better solution
    if (getenv("_probe_glibc_floor")) {
        posix_spawn_file_actions_t a;
        if (posix_spawn_file_actions_init(&a) == 0) {
            (void)posix_spawn_file_actions_addchdir_np(&a, "");
            posix_spawn_file_actions_destroy(&a);
        }
    }
#endif

#ifdef _WIN32
    // Force Windows 8, waiting for a better solution
    if (getenv("_probe_win32_floor"))
        (void)CreateFile2(L"", 0, 0, 0, NULL);
#endif

    // Import the newest OpenCL entry points llama uses (2.1 and 3.0), so an
    // older loader fails here as it would for llama
    if (getenv("_probe_opencl_floor")) {
        (void)clGetKernelSubGroupInfo(NULL, NULL, 0, 0, NULL, 0, NULL, NULL);
        (void)clCreateBufferWithProperties(NULL, NULL, 0, 0, NULL, NULL);
    }

    struct probe p = { 0 };
    int ret = probe_setup(&p);

    if (!ret) {
        cl_context_properties props[] = { CL_CONTEXT_PLATFORM, (cl_context_properties)p.platform, 0 };
        cl_int err = CL_SUCCESS;
        cl_context context = clCreateContext(props, p.count, p.devices, NULL, NULL, &err);

        if (!context || err != CL_SUCCESS) {
            ret = 6;
        } else {
            clReleaseContext(context);
            ret = 5;

            for (cl_uint i = 0; ret && i < p.count; i++) {
                if (device_is_usable(p.platform, p.devices[i])) {
                    char *name = get_string(p.devices[i], CL_DEVICE_NAME);
                    printf("%s\n", name ? name : "");
                    free(name);
                    ret = 0;
                }
            }
        }
    }
    probe_cleanup(&p);
    return ret;
}
