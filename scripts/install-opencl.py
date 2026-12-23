import io
import shutil
import tarfile
import time
from functools import wraps
from pathlib import Path
from urllib.request import urlopen, Request

from versions import OPENCL_HEADERS_VERSION as VERSION

ROOT = Path.cwd() / "deps" / "opencl"
DEST = ROOT.with_suffix(".tmp")

URL = "https://github.com/KhronosGroup/OpenCL-Headers/archive/refs/tags"

def retry(func):
    @wraps(func)
    def wrapper(*args, **kwargs):
        for i in reversed(range(5)):
            try:
                return func(*args, **kwargs)
            except Exception:
                if not i:
                    raise
                time.sleep(10)
    return wrapper

@retry
def install():
    req = Request(f"{URL}/{VERSION}.tar.gz", headers={"User-Agent": "curl/8.0"})

    def members(tar):
        for member in tar:
            # OpenCL-Headers-<version>/CL/cl.h -> include/CL/cl.h
            parts = Path(member.name).parts
            if len(parts) > 2 and parts[1] == "CL":
                member.name = str(Path("include", *parts[1:]))
                yield member

    with urlopen(req, timeout=300) as r:
        data = io.BytesIO(r.read())
    with tarfile.open(fileobj=data, mode="r:gz") as tar:
        tar.extractall(DEST, members=members(tar), filter="tar")

def main():
    if (ROOT / "include/CL/cl.h").exists():
        print(f" - OpenCL headers {VERSION} found in {ROOT}")
        return

    print(f"Installing OpenCL headers {VERSION}...")
    shutil.rmtree(ROOT, ignore_errors=True)
    shutil.rmtree(DEST, ignore_errors=True)
    DEST.mkdir(parents=True)

    install()

    DEST.rename(ROOT)

    if not (ROOT / "include/CL/cl.h").exists():
        raise SystemExit("headers are missing - archive layout changed?")

    print(f" - OpenCL headers {VERSION}")

if __name__ == "__main__":
    main()
