"""PE fixtures and deployment boundary tests; no real Windows runtime required."""
from __future__ import annotations

import re
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch
import zipfile

import deploy
from pe_imports import PEError, imports


def pe(path: Path, normal=(), delayed=(), forwarder=None, machine=0x8664) -> Path:
    data = bytearray(0x2200)
    data[:2] = b"MZ"
    struct.pack_into("<I", data, 0x3C, 0x80)
    data[0x80:0x84] = b"PE\0\0"
    struct.pack_into("<HH", data, 0x84, machine, 1)
    struct.pack_into("<H", data, 0x94, 240)
    opt = 0x98
    struct.pack_into("<H", data, opt, 0x20B)
    struct.pack_into("<Q", data, opt + 24, 0x140000000)
    struct.pack_into("<I", data, opt + 60, 0x200)
    struct.pack_into("<I", data, opt + 108, 16)
    struct.pack_into("<IIII", data, opt + 240 + 8, 0x2000, 0x1000, 0x2000, 0x200)

    def offset(rva):
        return rva - 0x1000 + 0x200

    string_rva = 0x1800
    for index, rva, width, values in ((1, 0x1100, 20, normal), (13, 0x1300, 32, delayed)):
        if not values:
            continue
        struct.pack_into("<II", data, opt + 112 + index * 8, rva, (len(values) + 1) * width)
        for i, name in enumerate(values):
            fields = [0] * (width // 4)
            if index == 1:
                fields[3] = string_rva
            else:
                fields[0], fields[1] = 1, string_rva
            struct.pack_into("<" + "I" * len(fields), data, offset(rva + i * width), *fields)
            value = name.encode("ascii") + b"\0"
            data[offset(string_rva):offset(string_rva) + len(value)] = value
            string_rva += len(value)
    if forwarder:
        struct.pack_into("<II", data, opt + 112, 0x1500, 0x200)
        struct.pack_into("<I", data, offset(0x1500) + 20, 1)
        struct.pack_into("<I", data, offset(0x1500) + 28, 0x1540)
        struct.pack_into("<I", data, offset(0x1540), 0x1580)
        value = forwarder.encode("ascii") + b"\0"
        data[offset(0x1580):offset(0x1580) + len(value)] = value
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)
    return path


class DeploymentTests(unittest.TestCase):
    def setUp(self):
        # These native-tool fixtures use host paths. Do not invoke real cygpath
        # inside mocked command boundaries when running the suite under MSYS.
        patcher = patch.object(deploy, "MSYS", False)
        patcher.start()
        self.addCleanup(patcher.stop)
        self.temp = tempfile.TemporaryDirectory(prefix="qt deploy test ")
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.source = self.root / "ucrt64/bin"
        self.source.mkdir(parents=True)
        self.output = self.root / "dist"
        self.output.mkdir()

    def test_normal_delay_and_forwarded_dependencies(self):
        file = pe(self.root / "app.exe", ["Qt6Core.DLL", "KERNEL32.dll"],
                  ["libssl-3-x64.dll"], "helper.forwarded_symbol")
        self.assertEqual(imports(file), {"qt6core.dll", "kernel32.dll", "libssl-3-x64.dll", "helper.dll"})

    def test_rejects_linux_and_wrong_architecture(self):
        file = self.root / "app.exe"
        file.write_bytes(b"\x7fELF" + b"\0" * 100)
        with self.assertRaisesRegex(PEError, "not a Windows PE"):
            imports(file)
        pe(file, machine=0x14C)
        with self.assertRaisesRegex(PEError, "x86-64"):
            imports(file)

    def test_rejects_truncated_headers_and_invalid_rvas(self):
        file = pe(self.root / "app.exe", ["Qt6Core.dll"])
        file.write_bytes(file.read_bytes()[:100])
        with self.assertRaises(PEError):
            imports(file)
        pe(file, ["Qt6Core.dll"])
        data = bytearray(file.read_bytes())
        struct.pack_into("<I", data, 0x300 + 12, 0xFFFF0000)
        file.write_bytes(data)
        with self.assertRaisesRegex(PEError, "unmapped RVA"):
            imports(file)

    def test_rejects_unterminated_import_table_and_unsafe_names(self):
        file = pe(self.root / "app.exe", ["Qt6Core.dll"])
        data = bytearray(file.read_bytes())
        struct.pack_into("<I", data, 0x98 + 112 + 8 + 4, 20)
        file.write_bytes(data)
        with self.assertRaisesRegex(PEError, "unterminated import"):
            imports(file)
        pe(file, ["../evil.dll"])
        with self.assertRaisesRegex(PEError, "basename"):
            imports(file)

    def test_closes_transitive_graph_and_plugin_dependencies_with_cycles(self):
        pe(self.output / "app.exe", ["Qt6Core.dll", "api-ms-win-crt-runtime-l1-1-0.dll"])
        pe(self.output / "plugins/platforms/qwindows.dll", ["Qt6Gui.dll"])
        pe(self.source / "Qt6Core.dll", ["LIBSTDC++-6.DLL", "KERNEL32.dll"])
        pe(self.source / "libstdc++-6.dll", ["Qt6Core.dll"])
        pe(self.source / "Qt6Gui.dll", delayed=["libpng16-16.dll"])
        pe(self.source / "libpng16-16.dll", ["ucrtbase.dll"])
        graph = deploy.collect_dependencies(self.output, self.source)
        self.assertEqual(len(graph), 6)
        self.assertTrue((self.output / "libpng16-16.dll").is_file())
        self.assertFalse((self.output / "kernel32.dll").exists())
        self.assertEqual(deploy.collect_dependencies(self.output, None), graph)

    def test_missing_dependency_and_msys_runtime_fail(self):
        pe(self.output / "app.exe", ["missing.dll"])
        with self.assertRaisesRegex(deploy.DeployError, "Missing DLL missing.dll"):
            deploy.collect_dependencies(self.output, self.source)
        pe(self.output / "app.exe", ["msys-2.0.dll"])
        with self.assertRaisesRegex(deploy.DeployError, "rebuild with UCRT64"):
            deploy.collect_dependencies(self.output, self.source)

    def test_authz_is_a_windows_dependency_not_a_redistributable(self):
        pe(self.output / "app.exe", ["Qt6Core.dll"])
        pe(self.source / "Qt6Core.dll", ["AUTHZ.dll", "ucrtbase.dll"])
        graph = deploy.collect_dependencies(self.output, self.source)
        self.assertEqual(graph["Qt6Core.dll"], ["authz.dll", "ucrtbase.dll"])
        self.assertFalse((self.output / "authz.dll").exists())
        self.assertEqual(deploy.collect_dependencies(self.output, None), graph)

    def test_wrong_architecture_dependency_fails(self):
        pe(self.output / "app.exe", ["Qt6Core.dll"])
        pe(self.source / "Qt6Core.dll", machine=0x14C)
        with self.assertRaises(PEError):
            deploy.collect_dependencies(self.output, self.source)
        self.assertFalse((self.output / "Qt6Core.dll").exists())

    def test_windeploy_uses_only_advertised_options(self):
        help_text = """Usage: windeployqt [options] [files]
  --release                 Release binaries.
  --dir <directory>         Target directory.
  --plugindir <directory>   Plugin directory.
  --qtpaths <file>          Qt paths utility.
  --no-compiler-runtime     Skip compiler runtime.
  --no-system-d3d-compiler  Skip system D3D compiler.
  --no-patchqt              Skip Qt patching.
"""
        command = deploy.windeploy_command(self.source / "windeployqt.exe",
                                          self.source / "qtpaths.exe", self.output,
                                          "app.exe", help_text)
        supported = set(re.findall(r"--[a-z0-9-]+", help_text))
        actual = {option for option in command if option.startswith("--")}
        self.assertLessEqual(actual, supported)
        self.assertNotIn("--nopatchqt", command)
        self.assertNotIn("--no-patchqt", command)
        self.assertIn("--qtpaths", command)

    def test_windeploy_optional_speech_modules(self):
        args = (self.source / "windeployqt.exe", self.source / "qtpaths.exe", self.output,
                "app.exe", "--release --dir --no-texttospeech --no-multimedia")
        for flag in ("--no-texttospeech", "--no-multimedia"):
            self.assertIn(flag, deploy.windeploy_command(*args, speech=False))
            self.assertNotIn(flag, deploy.windeploy_command(*args, speech=True))

    def test_windeploy_accepts_minimal_supported_interface(self):
        executable = self.source / "windeployqt.exe"
        command = deploy.windeploy_command(executable, self.source / "qtpaths.exe",
                                          self.output, "app.exe", "  --release\n  --dir <path>\n")
        self.assertEqual(command, [str(executable), "--release", "--dir", str(self.output),
                                   str(self.output / "app.exe")])

    def test_windeploy_rejects_missing_required_options_without_prefix_matching(self):
        with self.assertRaisesRegex(deploy.DeployError, "required options: --dir"):
            deploy.windeploy_command(self.source / "windeployqt.exe", self.source / "qtpaths.exe",
                                    self.output, "app.exe", " --release\n --directory\n")

    def test_default_plugin_layout_moves_to_qt_conf_location(self):
        installed = self.root / "installed_plugins"
        pe(installed / "platforms/qwindows.dll")
        plugin = pe(self.output / "platforms/qwindows.dll")
        expected = plugin.read_bytes()
        (plugin.parent / "resource.dat").write_bytes(b"plugin data")
        deploy.normalize_plugin_layout(self.output, installed)
        self.assertEqual((self.output / "plugins/platforms/qwindows.dll").read_bytes(), expected)
        self.assertEqual((self.output / "plugins/platforms/resource.dat").read_bytes(), b"plugin data")
        self.assertFalse((self.output / "platforms").exists())
        deploy.normalize_plugin_layout(self.output, installed)  # Already normalized is harmless.

    def test_plugin_layout_conflict_is_not_overwritten(self):
        installed = self.root / "installed_plugins"
        pe(installed / "platforms/qwindows.dll")
        pe(self.output / "platforms/qwindows.dll")
        other = pe(self.output / "plugins/platforms/qwindows.dll", ["different.dll"])
        expected = other.read_bytes()
        with self.assertRaisesRegex(deploy.DeployError, "Conflicting deployed plugin"):
            deploy.normalize_plugin_layout(self.output, installed)
        self.assertEqual(other.read_bytes(), expected)

    def fixture(self):
        prefix = self.source.parent
        plugins = prefix / "share/qt6/plugins"
        pe(plugins / "platforms/qwindows.dll", ["Qt6Gui.dll"])
        pe(plugins / "tls/qschannelbackend.dll", ["secur32.dll"])
        pe(plugins / "iconengines/qsvgicon.dll")
        pe(plugins / "imageformats/qsvg.dll")
        pe(plugins / "imageformats/qjpeg.dll", delayed=["JPEG.DLL"])
        pe(plugins / "texttospeech/qtexttospeech_sapi.dll", ["speech.dll"])
        pe(plugins / "texttospeech/qtexttospeech_mock.dll")
        pe(plugins / "multimedia/qwindowsmediaplugin.dll", ["Qt6Multimedia.dll"])
        pe(self.source / "Qt6Multimedia.dll")
        pe(prefix / "lib/ossl-modules/legacy.dll", ["libcrypto-3-x64.dll"])
        pe(self.source / "libcrypto-3-x64.dll")
        pe(self.source / "Qt6Gui.dll", ["Qt6Core.DLL"])
        core = pe(self.source / "Qt6Core.dll", ["ucrtbase.dll"])
        pe(self.source / "jpeg.dll")
        pe(self.source / "speech.dll")
        data = self.root / "build/bin"
        app = pe(data / "PDF4QT.exe", ["libPdf4QtLibApp.dll"])
        tool = pe(data / "PdfTool.exe", ["qt6Core.dll"])
        lib = pe(data / "libPdf4QtLibApp.dll", ["Qt6Gui.dll", "mscms.dll"])
        pe(data / "UnitTests.exe", ["unavailable.dll"])
        for name in ("licenses/Qt_LICENSE.txt", "translations/PDF4QT_en.qm", "ocr/tesseract/manifest.json"):
            (data / name).parent.mkdir(parents=True, exist_ok=True)
            (data / name).write_text("test")
        probe = pe(self.root / "build/probe.exe", ["Qt6Gui.dll"])
        return prefix, core, "6.10.2", [app, tool, lib], data, probe, self.output

    def test_pipeline_and_rollback(self):
        args = self.fixture()
        with patch.object(deploy, "WINDOWS", False):
            deploy.deploy(*args, ocr=True, speech=True)
            evidence = deploy.verify(self.output)
            self.assertIn("SKIP", evidence["runtime_check"])
            self.assertEqual(evidence["dependencies"]["plugins/imageformats/qjpeg.dll"], ["jpeg.dll"])
            self.assertTrue((self.output / "speech.dll").exists())
            self.assertTrue((self.output / "Qt6Multimedia.dll").exists())
            self.assertFalse((self.output / "plugins/texttospeech/qtexttospeech_mock.dll").exists())
            self.assertFalse((self.output / "UnitTests.exe").exists())
            self.assertTrue((self.output / "ocr/tesseract/manifest.json").exists())
            self.assertTrue((self.output / "legacy.dll").exists())
            self.assertIn("Plugins=plugins", (self.output / "qt.conf").read_text())
            (self.source / "jpeg.dll").unlink()
            with self.assertRaisesRegex(deploy.DeployError, "Missing DLL jpeg.dll"):
                deploy.deploy(*args, ocr=False)
            self.assertEqual(evidence, deploy.verify(self.output))
        archive = self.root / "release.zip"
        deploy.archive(self.output, archive)
        with zipfile.ZipFile(archive) as bundle:
            self.assertIsNone(bundle.testzip())
            self.assertIn("PDF4QT.exe", bundle.namelist())
            self.assertIn("PdfTool.exe", bundle.namelist())
            self.assertIn("plugins/platforms/qwindows.dll", bundle.namelist())
        previous = archive.read_bytes()
        (self.output / "Qt6Core.dll").write_bytes(b"corrupted")
        with self.assertRaisesRegex(deploy.DeployError, "changed after validation"):
            deploy.archive(self.output, archive)
        self.assertEqual(archive.read_bytes(), previous)

    def test_app_only_replaces_full_deployment_without_stale_extras(self):
        args = self.fixture()
        binaries, data = args[3:5]
        with patch.object(deploy, "WINDOWS", False):
            deploy.deploy(*args, ocr=True, speech=True)
            # PdfTool and OCR data remain in the build directory after reconfiguration.
            binaries.remove(data / "PdfTool.exe")
            with self.assertRaisesRegex(deploy.DeployError, "Missing executable: PdfTool.exe"):
                deploy.deploy(*args, ocr=False)
            deploy.deploy(*args, ocr=False, app_only=True)
            manifest = deploy.verify(self.output)
            self.assertIn("PDF4QT.exe", manifest["dependencies"])
            self.assertNotIn("PdfTool.exe", manifest["dependencies"])
            self.assertNotIn("Qt6Multimedia.dll", manifest["dependencies"])
            self.assertNotIn("speech.dll", manifest["dependencies"])
            for category in ("texttospeech", "multimedia"):
                self.assertFalse((self.output / "plugins" / category).exists())
            self.assertFalse((self.output / "ocr").exists())
            binaries.remove(data / "PDF4QT.exe")
            with self.assertRaisesRegex(deploy.DeployError, "Missing executable: PDF4QT.exe"):
                deploy.deploy(*args, ocr=False, app_only=True)

    def test_standalone_reader_replaces_editor_and_omits_optional_host_plugins(self):
        args = self.fixture()
        prefix, _, _, binaries, data, _, _ = args
        plugins = prefix / "share/qt6/plugins"
        with patch.object(deploy, "WINDOWS", False):
            deploy.deploy(*args, ocr=True, speech=True)
            # Switch profiles in a prefix with extra modules installed. Some of the
            # excluded plugins cannot even load, so they must never enter the graph.
            pe(plugins / "imageformats/qico.dll")
            pe(plugins / "imageformats/qwebp.dll", ["unavailable.dll"])
            pe(plugins / "networkinformation/qnetworklistmanager.dll", ["Qt6Network.dll"])
            pe(plugins / "tls/qopensslbackend.dll")
            pe(plugins / "styles/qmodernwindowsstyle.dll")
            pe(plugins / "styles/qthirdpartystyle.dll", ["Qt6Svg.dll"])
            pe(plugins / "printsupport/qwindowsprintersupport.dll", ["Qt6PrintSupport.dll"])
            pe(self.source / "Qt6PrintSupport.dll", ["Qt6Gui.dll"])
            binaries[:] = [pe(data / "PDF4QT.exe", ["Qt6PrintSupport.dll", "libPdf4QtLibCore.dll"]),
                           pe(data / "libPdf4QtLibCore.dll", ["libcrypto-3-x64.dll"])]
            deploy.deploy(*args, ocr=False, reader_only=True)
        graph = deploy.verify(self.output)["dependencies"]
        self.assertEqual({path for path in graph if path.startswith("plugins/")}, {
            "plugins/platforms/qwindows.dll", "plugins/imageformats/qjpeg.dll",
            "plugins/imageformats/qico.dll", "plugins/styles/qmodernwindowsstyle.dll",
            "plugins/printsupport/qwindowsprintersupport.dll"})
        self.assertEqual(graph["legacy.dll"], ["libcrypto-3-x64.dll"])
        self.assertIn("Qt6PrintSupport.dll", graph)
        self.assertTrue((self.output / "translations/PDF4QT_en.qm").is_file())
        for name in ("libPdf4QtLibApp.dll", "PdfTool.exe", "libssl-3-x64.dll", "ocr", "Qt6Multimedia.dll"):
            self.assertFalse((self.output / name).exists())

    def test_reader_windows_probe_without_svg_network_or_windeployqt(self):
        args = self.fixture()
        prefix, _, version, binaries, data, _, _ = args
        plugins = prefix / "share/qt6/plugins"
        binaries[:] = [pe(data / "PDF4QT.exe", ["Qt6Gui.dll"])]
        for plugin in ("imageformats/qsvg.dll", "iconengines/qsvgicon.dll", "tls/qschannelbackend.dll"):
            (plugins / plugin).unlink()
        (self.source / "qtpaths.exe").touch()
        with patch.object(deploy, "WINDOWS", True), patch.object(deploy, "run",
                side_effect=[str(prefix), version, str(plugins), "PDF4QT", version]):
            pe(plugins / "imageformats/qico.dll")
            deploy.deploy(*args, ocr=False, reader_only=True)
            self.assertEqual(deploy.verify(self.output)["runtime_check"], "PASS")
        with patch.object(deploy, "WINDOWS", False):
            (plugins / "imageformats/qico.dll").unlink()
            with self.assertRaisesRegex(deploy.DeployError, "qico.dll"):
                deploy.deploy(*args, ocr=False, reader_only=True)
            self.assertEqual(deploy.verify(self.output)["runtime_check"], "PASS")

    def test_speech_off_ignores_preselected_plugins_and_their_imports(self):
        args = self.fixture()
        source = args[0] / "share/qt6/plugins"
        for category in ("texttospeech", "multimedia"):
            pe(self.output / "plugins" / category / "extra.dll", ["unavailable.dll"])
        deploy.copy_plugins(self.output, source, speech=False)
        for category in ("texttospeech", "multimedia"):
            self.assertFalse((self.output / "plugins" / category).exists())
            self.assertTrue((source / category).is_dir())
        self.assertTrue((self.output / "plugins/imageformats/qjpeg.dll").is_file())

    def test_windows_tool_selection_and_runtime_check(self):
        args = self.fixture()
        prefix = self.source.parent
        for tool in ("qtpaths6.exe", "windeployqt.exe"):
            (prefix / "share/qt6/bin").mkdir(exist_ok=True)
            (prefix / "share/qt6/bin" / tool).touch()
        commands = []

        def native_tool(argv, **kwargs):
            name = Path(argv[0]).name
            commands.append(name)
            if name == "qtpaths6.exe":
                return {"QT_INSTALL_PREFIX": str(prefix), "QT_INSTALL_PLUGINS": str(prefix / "share/qt6/plugins"),
                        "--qt-version": "6.10.2"}[argv[-1]]
            if name == "windeployqt.exe":
                return "--release --dir --plugindir --qtpaths" if "--help" in argv else ""
            self.assertNotIn(str(prefix), kwargs["env"]["PATH"])
            self.assertTrue((kwargs["cwd"] / "qt.conf").exists())
            return "6.10.2" if name == "probe.exe" else "PDF4QT"

        with patch.object(deploy, "WINDOWS", True), patch.object(deploy, "run", side_effect=native_tool):
            deploy.deploy(*args, ocr=False)
            self.assertEqual(deploy.verify(self.output)["runtime_check"], "PASS")
            self.assertEqual(commands[-4:], ["windeployqt.exe", "windeployqt.exe", "PDF4QT.exe", "probe.exe"])
            self.assertFalse((self.output / "probe.exe").exists())
            self.assertFalse((self.output / "ocr").exists())

    def test_missing_runtime_plugins_and_dynamic_libraries(self):
        prefix = self.source.parent
        self.fixture()
        plugins = prefix / "share/qt6/plugins"
        (plugins / "tls/qschannelbackend.dll").unlink()
        pe(plugins / "tls/qcertonlybackend.dll")
        with self.assertRaisesRegex(deploy.DeployError, "TLS backend"):
            deploy.copy_plugins(self.output, plugins)
        pe(plugins / "tls/QOpenSSLBackend.DLL")
        deploy.copy_plugins(self.output, plugins)
        with self.assertRaisesRegex(deploy.DeployError, "libssl"):
            deploy.dynamic_runtime(self.output, prefix)
        pe(self.source / "libssl-3-x64.dll")
        deploy.dynamic_runtime(self.output, prefix)
        self.assertTrue((self.output / "libssl-3-x64.dll").exists())

    def test_dynamic_openssl_uses_provider_abi_with_two_installed_versions(self):
        args = self.fixture()
        prefix = self.source.parent
        pe(prefix / "share/qt6/plugins/tls/qopensslbackend.dll")
        pe(prefix / "lib/ossl-modules/legacy.dll", ["libcrypto-4-x64.dll"])
        pe(self.source / "libssl-3-x64.dll")
        pe(self.source / "libssl-4-x64.dll", ["libcrypto-4-x64.dll"])
        pe(self.source / "libcrypto-4-x64.dll", ["ucrtbase.dll"])
        with patch.object(deploy, "WINDOWS", False):
            deploy.deploy(*args, ocr=False)
        graph = deploy.verify(self.output)["dependencies"]
        self.assertEqual(graph["libssl-4-x64.dll"], ["libcrypto-4-x64.dll"])
        self.assertEqual(graph["libcrypto-4-x64.dll"], ["ucrtbase.dll"])
        self.assertNotIn("libssl-3-x64.dll", graph)
        self.assertNotIn("libcrypto-3-x64.dll", graph)

    def test_openssl_rejects_mixed_or_incomplete_runtimes(self):
        self.fixture()
        prefix = self.source.parent
        plugin = pe(self.output / "plugins/tls/qopensslbackend.dll", ["libssl-4-x64.dll"])
        pe(self.source / "libssl-4-x64.dll")
        with self.assertRaisesRegex(deploy.DeployError, "incompatible"):
            deploy.dynamic_runtime(self.output, prefix)
        pe(plugin)
        with self.assertRaisesRegex(deploy.DeployError, "libssl-3-x64.dll"):
            deploy.dynamic_runtime(self.output, prefix)
        pe(self.source / "libssl-3-x64.dll", ["libcrypto-4-x64.dll"])
        with self.assertRaisesRegex(deploy.DeployError, "incompatible"):
            deploy.dynamic_runtime(self.output, prefix)
        self.assertFalse((self.output / "libssl-3-x64.dll").exists())

    def test_openssl_runtime_without_import_hints_requires_a_unique_pair(self):
        self.fixture()
        prefix = self.source.parent
        plugin = pe(self.output / "plugins/tls/qopensslbackend.dll")
        pe(prefix / "lib/ossl-modules/legacy.dll")
        pe(self.source / "libssl-3-x64.dll")
        pe(self.source / "libssl-4-x64.dll")
        pe(self.source / "libcrypto-4-x64.dll")
        with self.assertRaisesRegex(deploy.DeployError, "ambiguous"):
            deploy.dynamic_runtime(self.output, prefix)
        pe(plugin, delayed=["libssl-4-x64.dll"])
        deploy.dynamic_runtime(self.output, prefix)
        self.assertTrue((self.output / "libcrypto-4-x64.dll").exists())
        self.assertFalse((self.output / "libcrypto-3-x64.dll").exists())

    def test_rejects_other_qt_installation(self):
        args = self.fixture()
        prefix = self.source.parent
        (self.source / "qtpaths.exe").touch()
        with patch.object(deploy, "WINDOWS", True), patch.object(deploy, "run", return_value=str(self.root)):
            with self.assertRaisesRegex(deploy.DeployError, "prefix or version"):
                deploy.deploy(*args, ocr=False)
        with patch.object(deploy, "WINDOWS", True), patch.object(deploy, "run",
                side_effect=[str(prefix), "6.10.2", str(self.root / "foreign-plugins")]):
            with self.assertRaisesRegex(deploy.DeployError, "selected prefix"):
                deploy.deploy(*args, ocr=False)

    def test_rejects_case_collision_and_foreign_output(self):
        args = self.fixture()
        (self.output / "personal.txt").touch()
        with self.assertRaisesRegex(deploy.DeployError, "unmanaged"):
            deploy.deploy(*args, ocr=False)
        with patch.object(Path, "iterdir", return_value=[self.source / "jpeg.dll", self.source / "JPEG.DLL"]), \
                patch.object(Path, "is_file", return_value=True):
            with self.assertRaisesRegex(deploy.DeployError, "collision"):
                deploy.file_index(self.source)


if __name__ == "__main__":
    unittest.main()
