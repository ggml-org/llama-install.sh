import os
import sys

ARCHS = {
    "75":  "128",
    "80":  "128",
    "86":  "128",
    "89":  "128",
    "90":  "128",
    "100": "128",
    "120": "128",
    "121": "129",
}

WINDOWS_ARM64 = {
    "121": "134", # N1X
}

PLATFORMS = {
    ("linux",   "aarch64"): (ARCHS,         [None]),
    ("linux",   "x86_64"):  (ARCHS,         [None]),
    ("windows", "aarch64"): (WINDOWS_ARM64, ["13"]),
    ("windows", "x86_64"):  (ARCHS,         ["12", "13"]),
}

CLANG_CUDA_MAX = {"128": "19", "129": "19", "130": "20", "134": "22"}

def builds(os_name, arch):
    archs, majors = PLATFORMS[os_name, arch]
    for major in majors:
        for sm, minimum in archs.items():
            if major:
                yield f"{major}/{sm}", sm, max(minimum, major + "0")
            else:
                yield sm, sm, minimum

def presets():
    for (os_name, arch), (archs, _) in PLATFORMS.items():
        prefix = f"{arch}-{os_name}-cuda-"
        yield prefix + "probe", max(archs.values())
        for name, _, version in builds(os_name, arch):
            yield prefix + name.replace("/", "-"), version

def code():
    preset = os.getenv("PRESET")
    if preset:
        for name, version in presets():
            if name == preset:
                return version
        sys.exit(f"Unknown CUDA preset '{preset}'")
    value = os.getenv("CUDA_CODE")
    if value not in CLANG_CUDA_MAX:
        sys.exit("Set PRESET to a CUDA preset or CUDA_CODE to one of: " + ", ".join(CLANG_CUDA_MAX))
    return value
