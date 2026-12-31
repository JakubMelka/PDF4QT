# test_makefile.py | cmake/ucrt64/test_makefile.py | rev 1.8.0
"""Offline checks of the MSYS2 dependency recipes using GNU Make."""
import hashlib
from pathlib import Path
import re
import shutil
import subprocess
import tarfile
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[2]


class MakefileTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="pdf4qt make ")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        shutil.copyfile(ROOT / "Makefile.msys2", self.root / "Makefile.msys2")

    def make(self, *args):
        result = subprocess.run(["make", "--no-print-directory", "-f", "Makefile.msys2", *args],
                                cwd=self.root, text=True, capture_output=True)
        self.assertNotIn("awk:", result.stderr)
        return result

    def test_simd_default_and_override(self):
        for args, enabled in (((), "ON"), (("SIMD=OFF",), "OFF")):
            with self.subTest(enabled=enabled):
                result = self.make("-n", "-o", "check-source", "-o", "blend2d", "configure", *args)
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertIn(f"-DPDF4QT_ENABLE_SIMD={enabled}", result.stdout)
                self.assertIn("-DPDF4QT_READER_ONLY=ON", result.stdout)
                for feature in ("OCR", "SCANNER", "SPEECH", "MCP"):
                    self.assertIn(f"-DPDF4QT_ENABLE_{feature}=OFF", result.stdout)

    def test_pins_without_overlays(self):
        for name, jit in (("blend2d", "OFF"), ("asmjit", "ON")):
            with self.subTest(name=name):
                result = self.make("-n", "-o", "check", f"prepare-{name}", f"JIT={jit}")
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertIn("sha512sum --check", result.stdout)
                # Check for drift when the original portfiles are available in the checkout.
                port = ROOT / "vcpkg/overlays/general" / name / "portfile.cmake"
                for key, size in (("REF", 40), ("SHA512", 128)):
                    values = set(re.findall(rf"\b[0-9a-f]{{{size}}}\b", result.stdout))
                    self.assertEqual(len(values), 1, result.stdout)
                    if port.is_file():
                        self.assertRegex(port.read_text(encoding="utf-8"), rf"(?m)^\s*{key}\s+{values.pop()}\b")

    def test_local_archive_is_verified_before_extraction(self):
        revision = "a" * 40
        cache = self.root / "archive cache"
        cache.mkdir()
        archive = cache / f"blend2d-{revision}.tar.gz"
        source = self.root / "fixture"
        source.write_bytes(b"project(blend2d)\n")
        with tarfile.open(archive, "w:gz") as bundle:
            bundle.add(source, arcname="sample/CMakeLists.txt")
        expected = self.root / "deps/src" / f"blend2d-{revision}" / "CMakeLists.txt"
        args = ("-o", "check", "prepare-blend2d", "DEPS_DIR=deps", "DISTFILES_DIR=archive cache",
                f"blend2d_REF={revision}")
        result = self.make(*args, "blend2d_SHA512=" + "0" * 128)
        self.assertNotEqual(result.returncode, 0)
        self.assertFalse(expected.parent.exists())
        self.assertEqual(list(expected.parent.parent.iterdir()), [])
        digest = hashlib.sha512(archive.read_bytes()).hexdigest()
        result = self.make(*args, f"blend2d_SHA512={digest}")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(expected.read_bytes(), source.read_bytes())

    def test_existing_sources_with_spaces(self):
        for name in ("blend2d", "asmjit"):
            source = self.root / "local sources" / name
            source.mkdir(parents=True)
            (source / "CMakeLists.txt").touch()
        # Skip the Windows toolchain check. A file blocks any attempt to create a download cache.
        (self.root / "blocked").touch()
        result = self.make("-o", "check", "prepare-blend2d", "prepare-asmjit", "JIT=ON",
                           "DEPS_DIR=blocked", "BLEND2D_SOURCE=local sources/blend2d",
                           "ASMJIT_SOURCE=local sources/asmjit")
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_incomplete_source_tree(self):
        (self.root / "CMakeLists.txt").touch()
        # A partial ZIP must fail before installing packages or checking the compiler.
        for target in ("check-source", "deps", "configure"):
            with self.subTest(target=target):
                result = self.make(target, "PACMAN=./missing-pacman", "CC=./missing-gcc")
                self.assertNotEqual(result.returncode, 0)
                self.assertIn("Incomplete PDF4QT source tree", result.stdout + result.stderr)


if __name__ == "__main__":
    unittest.main()
