"""Read x64 PE imports without executing binaries or installing Python packages."""
from __future__ import annotations

import re
import struct
from pathlib import Path


class PEError(ValueError):
    """The input is not a valid supported Windows executable image."""


def imports(path: Path) -> set[str]:
    """Return normal, delay-loaded and forwarded DLL dependencies (lowercase)."""
    data = path.read_bytes()

    def fail(message: str) -> None:
        raise PEError(f"{path}: {message}")

    def unpack(fmt: str, offset: int) -> tuple:
        size = struct.calcsize(fmt)
        if offset < 0 or offset + size > len(data):
            fail("truncated PE structure")
        return struct.unpack_from(fmt, data, offset)

    if data[:2] != b"MZ":
        fail("not a Windows PE executable; rebuild in the MSYS2 UCRT64 shell")
    pe = unpack("<I", 0x3C)[0]
    if data[pe:pe + 4] != b"PE\0\0":
        fail("invalid PE signature")
    machine, count = unpack("<HH", pe + 4)
    if machine != 0x8664:
        fail("expected an x86-64 UCRT64 binary")
    opt_size = unpack("<H", pe + 20)[0]
    opt = pe + 24
    if opt_size < 112 or unpack("<H", opt)[0] != 0x20B:
        fail("expected a PE32+ optional header")
    image_base = unpack("<Q", opt + 24)[0]
    header_size = unpack("<I", opt + 60)[0]
    dir_count = unpack("<I", opt + 108)[0]
    if dir_count > (opt_size - 112) // 8:
        fail("data directory count exceeds optional header")
    sections = []
    for i in range(count):
        pos = opt + opt_size + i * 40
        unpack("<40s", pos)
        virtual_size, rva, raw_size, raw_offset = unpack("<IIII", pos + 8)
        sections.append((rva, max(virtual_size, raw_size), raw_offset, raw_size))

    def offset(rva: int, size: int = 1) -> int:
        if 0 <= rva < header_size and rva + size <= min(header_size, len(data)):
            return rva
        for base, span, raw, raw_size in sections:
            if base <= rva < base + span:
                delta = rva - base
                if delta + size > raw_size or raw + delta + size > len(data):
                    fail("RVA points outside file-backed section data")
                return raw + delta
        fail(f"unmapped RVA 0x{rva:x}")
        return 0

    def c_string(rva: int) -> str:
        pos = offset(rva)
        end = data.find(b"\0", pos, min(pos + 4096, len(data)))
        if end < 0:
            fail("unterminated PE string")
        offset(rva, end - pos + 1)
        try:
            return data[pos:end].decode("ascii")
        except UnicodeDecodeError:
            fail("non-ASCII dependency name")
        return ""

    def directory(index: int) -> tuple[int, int]:
        if index >= dir_count:
            return 0, 0
        rva, size = unpack("<II", opt + 112 + index * 8)
        if bool(rva) != bool(size):
            fail("inconsistent data directory")
        return rva, size

    result: set[str] = set()

    def add(name: str) -> None:
        name = name.lower()
        if not re.fullmatch(r"[a-z0-9_+.-]+\.(dll|drv)", name):
            fail("invalid dependency basename")
        result.add(name)

    # IMAGE_IMPORT_DESCRIPTOR and ImgDelayDescr, including their null terminator.
    for index, width, name_column in ((1, 20, 3), (13, 32, 1)):
        rva, size = directory(index)
        if not rva:
            continue
        terminated = False
        for pos in range(0, size - width + 1, width):
            fields = unpack("<" + "I" * (width // 4), offset(rva + pos, width))
            if not any(fields):
                terminated = True
                break
            name_rva = fields[name_column]
            if index == 13:
                if fields[0] & ~1:
                    fail("unsupported delay-import attributes")
                if not (fields[0] & 1):
                    name_rva -= image_base
            if name_rva <= 0:
                fail("missing import DLL name")
            add(c_string(name_rva))
        if not terminated:
            fail("unterminated import descriptor table")

    # Export forwarders can introduce dependencies absent from the import table.
    rva, size = directory(0)
    if rva:
        if size < 40:
            fail("truncated export directory")
        pos = offset(rva, 40)
        functions = unpack("<I", pos + 20)[0]
        table = unpack("<I", pos + 28)[0]
        if functions > len(data) // 4:
            fail("invalid export function count")
        for i in range(functions):
            target = unpack("<I", offset(table + i * 4, 4))[0]
            if rva <= target < rva + size:
                forwarder = c_string(target)
                if "." not in forwarder:
                    fail("invalid export forwarder")
                name = forwarder.rsplit(".", 1)[0]
                add(name if name.lower().endswith(".dll") else name + ".dll")
    return result
