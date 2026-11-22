#!/usr/bin/env python3
"""Compiles scripts/test_sh_fs.c against src/sh_fs.c, src/sh_path.c and
src/sh_tmp_store.c on the host and runs it.

Only the firmware surfaces those three files touch are shimmed: sceIoGetstat,
which sh_device_present() probes, and the sysinfo pair the /etc/os-release
pseudo-file renders through. Everything else -- the routing switch, the fd
encodings, the store and its quotas -- is the shipped code, compiled under
ASan and UBSan. The check's point is the routing rule: a /tmp name reaches
only the store, a device name only libc with the sce spelling, and neither
leaks into the other's filesystem.

Usage: python3 -I scripts/test_sh_fs.py
"""

import os
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# The two firmware surfaces, copied from scripts/test_sh_path.py: the type
# only needs to exist for the probe's return code, and the sysinfo pair only
# needs to render a file.
SHIM_IO_STAT = """/* Host shim for scripts/test_sh_fs.py: the one sceIo call sh_device_present()
 * makes, and nothing else in these three sources. */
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

SHIM_IO = """#include "psp2/io/stat.h"

int sceIoGetstat(const char *file, SceIoStat *st)
{
    (void)file;
    (void)st;
    return 0;
}
"""

SHIM_SYSINFO = """/* Host shim for scripts/test_sh_fs.py: stands in for src/sshd_sysinfo.c. */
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
    with tempfile.TemporaryDirectory(prefix="sh_fs_") as out:
        include = os.path.join(out, "include")
        os.makedirs(os.path.join(include, "psp2", "io"), exist_ok=True)
        with open(os.path.join(include, "psp2", "io", "stat.h"), "w") as fh:
            fh.write(SHIM_IO_STAT)
        shim_io = os.path.join(out, "shim_stat.c")
        with open(shim_io, "w") as fh:
            fh.write(SHIM_IO)
        shim_sys = os.path.join(out, "shim_sysinfo.c")
        with open(shim_sys, "w") as fh:
            fh.write(SHIM_SYSINFO)

        cc = os.environ.get("CC", "cc")
        binary = os.path.join(out, "test_sh_fs")
        cmd = [
            cc,
            "-std=gnu11",
            "-g",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-fsanitize=address,undefined",
            "-fno-omit-frame-pointer",
            f"-I{include}",
            f"-I{ROOT}/include",
            os.path.join(ROOT, "scripts", "test_sh_fs.c"),
            os.path.join(ROOT, "src", "sh_fs.c"),
            os.path.join(ROOT, "src", "sh_path.c"),
            os.path.join(ROOT, "src", "sh_tmp_store.c"),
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

        run = subprocess.run([binary], capture_output=True, text=True, cwd=out)
        sys.stdout.write(run.stdout)
        sys.stderr.write(run.stderr)
        return run.returncode


if __name__ == "__main__":
    sys.exit(main())
