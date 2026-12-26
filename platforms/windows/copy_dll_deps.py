#!/usr/bin/env python3
"""Copy the DLLs needed, directly or not, by some already installed libraries.

Usage: copy_dll_deps.py <system libraries folder> <install folder> <dll>...

It has no requirements beside Python, as it reads the import tables by itself.
Exits with an error if a dependency is neither found nor part of Windows.
"""

import os
import shutil
import struct
import sys


def imported_dlls(path):
    """Return the names of the DLLs imported by a PE file (32 or 64 bit)"""
    with open(path, "rb") as pe_file:
        data = pe_file.read()

    pe = struct.unpack_from("<I", data, 0x3C)[0]
    if data[:2] != b"MZ" or data[pe:pe + 4] != b"PE\0\0":
        raise ValueError(path + " is not a PE file")

    sections_num, optional_size = struct.unpack_from("<H12xH", data, pe + 6)
    optional = pe + 24
    is_64bit = struct.unpack_from("<H", data, optional)[0] == 0x20B
    directories = optional + (112 if is_64bit else 96)

    sections = []
    for i in range(sections_num):
        header = optional + optional_size + i * 40
        sections.append(struct.unpack_from("<4I", data, header + 8))

    def offset(rva):
        for virtual_size, address, raw_size, raw_pointer in sections:
            if address <= rva < address + max(virtual_size, raw_size):
                return rva - address + raw_pointer
        raise ValueError("bad address in " + path)

    names = []
    # regular imports, then delayed ones: (directory index, entry size, name position)
    for index, size, name_pos in ((1, 20, 12), (13, 32, 4)):
        rva = struct.unpack_from("<I", data, directories + index * 8)[0]
        if rva == 0:
            continue
        entry = offset(rva)
        while True:
            name_rva = struct.unpack_from("<I", data, entry + name_pos)[0]
            if name_rva == 0:
                break
            start = offset(name_rva)
            names.append(data[start:data.index(b"\0", start)].decode("ascii"))
            entry += size
    return names


def is_windows_dll(name):
    name = name.lower()
    if name.startswith(("api-ms-", "ext-ms-")):
        return True
    root = os.environ.get("SystemRoot") or os.environ.get("SYSTEMROOT") or "C:\\Windows"
    return os.path.exists(os.path.join(root, "System32", name))


def main():
    if len(sys.argv) < 4:
        sys.exit(__doc__)

    source, destination = sys.argv[1:3]
    pending = list(sys.argv[3:])
    done = set()
    missing = []

    while pending:
        name = pending.pop()
        if name.lower() in done:
            continue
        done.add(name.lower())

        # the libraries of the toolchain come first: Windows
        # could have an incompatible one with the same name
        installed = os.path.join(destination, name)
        available = os.path.join(source, name)
        if not os.path.exists(installed):
            if os.path.exists(available):
                print("Adding required library", name)
                shutil.copy2(available, installed)
            elif is_windows_dll(name):
                continue
            else:
                missing.append(name)
                continue

        pending.extend(imported_dlls(installed))

    if missing:
        sys.exit("Missing libraries: " + ", ".join(sorted(missing)))


if __name__ == "__main__":
    main()
