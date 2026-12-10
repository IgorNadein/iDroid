#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later

"""Stage trusted ARM64 Android Turnip and Khronos loader binaries for local APK builds.

Input is a directory containing a complete Bionic dependency closure, including
libvulkan.so.1 and libvulkan_freedreno.so. Nothing is downloaded by this script.
Patchelf renames private dependencies and removes host-specific search paths.
"""
import argparse
import os
import re
import shutil
import subprocess
from pathlib import Path

SYSTEM = {
    "libc.so", "libm.so", "libdl.so", "liblog.so", "libandroid.so",
    "libnativewindow.so", "libEGL.so", "libGLESv2.so", "libsync.so",
}


def run(*args):
    return subprocess.check_output(args, text=True, env={**os.environ, "LC_ALL": "C"})


def packaged_name(name):
    if name == "libvulkan.so.1":
        return "libidroid_vulkan_loader.so"
    if not re.fullmatch(r"lib[A-Za-z0-9_+.-]+\.so(?:\.[0-9]+)*", name):
        raise ValueError(f"unsupported library name: {name}")
    return "libidroid_turnip_" + name[3:].split(".so", 1)[0] + ".so"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("destination", type=Path)
    parser.add_argument("--patchelf", default="patchelf")
    args = parser.parse_args()
    source, dest = args.source.resolve(), args.destination.resolve()
    if source == dest or dest.exists() and any(dest.iterdir()):
        parser.error("destination must be a new or empty directory, separate from source")
    pending = ["libvulkan.so.1", "libvulkan_freedreno.so"]
    dependencies = {}
    while pending:
        name = pending.pop()
        if name in dependencies or name in SYSTEM:
            continue
        packaged_name(name)
        path = source / name
        if not path.is_file():
            raise SystemExit(f"missing dependency: {name}")
        header = run("readelf", "-h", str(path))
        if not re.search(r"Machine:\s+AArch64", header) or not re.search(r"Class:\s+ELF64", header):
            raise SystemExit(f"not an ARM64 ELF library: {name}")
        deps = run(args.patchelf, "--print-needed", str(path)).splitlines()
        dependencies[name] = deps
        pending.extend(deps)
    names = {name: packaged_name(name) for name in dependencies}
    if len(set(names.values())) != len(names):
        raise SystemExit("private library name collision")
    dest.mkdir(parents=True, exist_ok=True)
    for name, deps in sorted(dependencies.items()):
        path = dest / names[name]
        shutil.copyfile(source / name, path)
        for dep in deps:
            if dep in names:
                subprocess.check_call([args.patchelf, "--replace-needed", dep, names[dep], str(path)])
        subprocess.check_call([args.patchelf, "--set-soname", names[name],
                               "--set-rpath", "$ORIGIN", str(path)])
    print(f"Staged {len(names)} libraries in {dest}")


if __name__ == "__main__":
    main()
