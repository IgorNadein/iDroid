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


ROOTS = {"libidroid_vulkan_loader.so", "libidroid_turnip_vulkan_freedreno.so"}


def elf_header(path):
    header = run("readelf", "-h", str(path))
    if (not re.search(r"Machine:\s+AArch64", header)
            or not re.search(r"Class:\s+ELF64", header)
            or not re.search(r"Type:\s+DYN\b", header)):
        raise ValueError(f"not an ARM64 ELF shared library: {path.name}")


def verify(directory):
    """Check the exact private dependency graph and ELF search paths."""
    libs = {p.name: p for p in directory.glob("*.so")}
    if not ROOTS <= libs.keys():
        raise ValueError("staged loader or Turnip ICD missing")
    graph = {}
    for name, path in sorted(libs.items()):
        if not (name in ROOTS or re.fullmatch(r"libidroid_turnip_[A-Za-z0-9_+.-]+\.so", name)):
            raise ValueError(f"unexpected library: {name}")
        if path.is_symlink() or not path.is_file():
            raise ValueError(f"not a regular staged file: {name}")
        elf_header(path)
        dynamic = run("readelf", "-d", str(path))

        def entries(tag):
            return re.findall(r"\(" + tag + r"\).*?\[(.*?)\]", dynamic)

        if entries("SONAME") != [name]:
            raise ValueError(f"wrong SONAME: {name}")
        if entries("RPATH") + entries("RUNPATH") != ["$ORIGIN"]:
            raise ValueError(f"non-private search path: {name}")
        deps = entries("NEEDED")
        missing = set(deps) - SYSTEM - libs.keys()
        if missing:
            raise ValueError(f"{name}: unstaged dependencies {sorted(missing)}")
        versions = run("readelf", "-V", str(path))
        if re.search(r"\bGLIBC(?:_PRIVATE|_[0-9])", versions):
            raise ValueError(f"glibc dependency in Android library: {name}")
        graph[name] = set(deps) - SYSTEM
    reached = set()
    pending = list(ROOTS)
    while pending:
        name = pending.pop()
        if name not in reached:
            reached.add(name)
            pending.extend(graph[name] - reached)
    if reached != libs.keys():
        raise ValueError(f"unreachable libraries: {sorted(libs.keys() - reached)}")
    print(f"Verified {len(reached)} private ARM64 libraries in {directory}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("destination", type=Path, nargs="?")
    parser.add_argument("--verify", action="store_true", help="audit an existing staged directory")
    parser.add_argument("--patchelf", default="patchelf")
    args = parser.parse_args()
    source = args.source.resolve()
    if args.verify:
        if args.destination is not None:
            parser.error("--verify takes only a staged directory")
        verify(source)
        return
    if args.destination is None:
        parser.error("destination required when staging")
    dest = args.destination.resolve()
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
        elf_header(path)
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
    verify(dest)
    print(f"Staged {len(names)} libraries in {dest}")


if __name__ == "__main__":
    try:
        main()
    except (ValueError, subprocess.CalledProcessError) as error:
        raise SystemExit(str(error))
