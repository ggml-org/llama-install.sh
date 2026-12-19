#define CL_TARGET_OPENCL_VERSION 120
#include <CL/cl.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Exit 0 and print the device name when an Adreno GPU is usable through
// OpenCL: the OpenCL build of llama is tuned for it. Other GPUs are left
// to the Vulkan build.

static int
find_adreno(cl_platform_id platform, char *name, size_t size)
{
    cl_uint count = 0;

    if (clGetDeviceIDs(platform, CL_DEVICE_TYPE_GPU, 0, NULL, &count) != CL_SUCCESS || !count)
        return 0;

    cl_device_id *devices = calloc(count, sizeof(cl_device_id));

    if (!devices)
        return 0;

    int found = 0;

    if (clGetDeviceIDs(platform, CL_DEVICE_TYPE_GPU, count, devices, NULL) == CL_SUCCESS) {
        for (cl_uint i = 0; !found && i < count; i++) {
            memset(name, 0, size);
            if (clGetDeviceInfo(devices[i], CL_DEVICE_NAME, size - 1, name, NULL) == CL_SUCCESS)
                found = strstr(name, "Adreno") != NULL;
        }
    }
    free(devices);
    return found;
}

int
main(void)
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

    char name[256];
    int found = 0;

    for (cl_uint i = 0; !found && i < count; i++)
        found = find_adreno(platforms[i], name, sizeof(name));

    free(platforms);

    if (!found)
        return 5;

    printf("%s\n", name);
    return 0;
}
