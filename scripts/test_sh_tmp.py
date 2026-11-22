#!/usr/bin/env python3
"""Build and run the RAM scratch store tests under ASan and UBSan."""

import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent


def main():
    with tempfile.TemporaryDirectory() as directory:
        exe = Path(directory) / "test_sh_tmp"
        subprocess.run(
            [
                os.environ.get("CC", "cc"),
                "-std=gnu11",
                "-Wall",
                "-Wextra",
                "-Werror",
                "-g",
                "-fsanitize=address,undefined",
                "-I",
                ROOT / "include",
                ROOT / "scripts/test_sh_tmp.c",
                ROOT / "src/sh_tmp_store.c",
                "-o",
                exe,
            ],
            check=True,
        )
        subprocess.run(["timeout", "10", exe], check=True)


if __name__ == "__main__":
    main()
