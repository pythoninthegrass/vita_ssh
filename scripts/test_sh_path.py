#!/usr/bin/env python3
"""Compiles scripts/test_sh_path.c against src/sh_path.c on the host and runs it.

Only the firmware calls the resolver makes are shimmed: sceIoGetstat, which
sh_device_present() uses to probe a removable device, and the sysinfo pair the
/etc/os-release pseudo-file renders through. Everything else -- the device table,
the normalizer, the scratch directory's mapping -- is the shipped code. The scratch
directory itself is RAM now, so the resolver makes no file call for it at all: the
test drives availability through sh_tmp_set_available().

Usage: python3 -I scripts/test_sh_path.py
"""

import os
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# Only what src/sh_path.c touches, so the two firmware surfaces are under the check's
# control and no host build needs the SDK's headers.
SHIM_IO_STAT = """/* Host shim for scripts/test_sh_path.py: the one sceIo call sh_device_present()
 * makes, and nothing else in src/sh_path.c. */
#ifndef HOST_PSP2_IO_STAT_H
#define HOST_PSP2_IO_STAT_H
#include <sys/stat.h>
/* Only the type has to exist: sh_device_present() looks at the return code, never
 * at a field. The names avoid st_* because host <sys/stat.h> macros take those. */
typedef struct SceIoStatHost {
    int host_only;
} SceIoStat;
int sceIoGetstat(const char *file, SceIoStat *stat);
#endif
"""

# A directory always exists, so a removable device that is present reports present.
SHIM_IO = """#include "psp2/io/stat.h"

int sceIoGetstat(const char *file, SceIoStat *st)
{
    (void)file;
    (void)st;
    return 0;
}
"""

# /etc/os-release renders through the sysinfo pair. The resolver only needs the two
# public functions, so the host check stands in for src/sshd_sysinfo.c rather than
# dragging its firmware headers onto the host; the values only need to render a file.
SHIM_SYSINFO = """/* Host shim for scripts/test_sh_path.py: stands in for src/sshd_sysinfo.c. */
#include "sshd_sysinfo.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

void sh_sysinfo_get(sh_sysinfo_t *info)
{
    strcpy(info->firmware, "3.74");
    strcpy(info->build_id, "0x03740000");
    info->known = 1;
    info->vitatv = 0;
}

int sh_sysinfo_os_release(const sh_sysinfo_t *info, char *dst, size_t dstlen)
{
    int wrote;

    wrote = snprintf(dst, dstlen, "NAME=\\"Sony PS Vita\\"\\nVERSION=\\"%s\\"\\n",
                     info->firmware);
    if (wrote < 0 || (size_t)wrote >= dstlen) {
        errno = ENAMETOOLONG;
        return -1;
    }
    return 0;
}
"""

def main() -> int:
    with tempfile.TemporaryDirectory(prefix="sh_path_") as out:
        include = os.path.join(out, "include")
        os.makedirs(os.path.join(include, "psp2", "io"), exist_ok=True)
        write = os.path.join(include, "psp2", "io", "stat.h")
        with open(write, "w") as fh:
            fh.write(SHIM_IO_STAT)
        shim_io = os.path.join(out, "shim_stat.c")
        with open(shim_io, "w") as fh:
            fh.write(SHIM_IO)
        shim_sys = os.path.join(out, "shim_sysinfo.c")
        with open(shim_sys, "w") as fh:
            fh.write(SHIM_SYSINFO)

        cc = os.environ.get("CC", "cc")
        binary = os.path.join(out, "test_sh_path")
        cmd = [
            cc,
            "-std=c99",
            "-D_POSIX_C_SOURCE=200809L",
            "-g",
            "-fsanitize=address,undefined",
            "-fno-omit-frame-pointer",
            f"-I{include}",
            f"-I{ROOT}/include",
            os.path.join(ROOT, "scripts", "test_sh_path.c"),
            os.path.join(ROOT, "src", "sh_path.c"),
            shim_io,
            shim_sys,
            "-o",
            binary,
        ]
        build = subprocess.run(cmd, capture_output=True, text=True)
        if build.returncode != 0:
            sys.stderr.write(build.stdout + build.stderr)
            print("host build failed", file=sys.stderr)
            return build.returncode

        run = subprocess.run([binary], capture_output=True, text=True)
        sys.stdout.write(run.stdout)
        sys.stderr.write(run.stderr)
        return run.returncode


if __name__ == "__main__":
    sys.exit(main())
