"""Collect and validate a portable Qt6/UCRT64 runtime using only the stdlib."""
from __future__ import annotations

import argparse
import contextlib
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile

from pe_imports import imports

MANIFEST = "deployment-manifest.json"
MARKER = ".pdf4qt-deployment"
WINDOWS = os.name == "nt" or sys.platform.startswith(("msys", "cygwin"))
MSYS = sys.platform.startswith(("msys", "cygwin"))
# OS components are resolved by Windows, never copied from System32 or PATH.
SYSTEM_DLLS = set("""
advapi32.dll authz.dll avrt.dll bcrypt.dll bcryptprimitives.dll cabinet.dll cfgmgr32.dll
clbcatq.dll combase.dll comctl32.dll comdlg32.dll crypt32.dll cryptbase.dll
cryptnet.dll cryptsp.dll d2d1.dll d3d9.dll d3d11.dll d3d12.dll d3dcompiler_47.dll dcomp.dll
dbghelp.dll dhcpcsvc.dll dinput8.dll dnsapi.dll dwrite.dll dwmapi.dll dxgi.dll
dxva2.dll faultrep.dll fwpuclnt.dll gdi32.dll gdi32full.dll glu32.dll hid.dll
imm32.dll iphlpapi.dll kernel32.dll kernelbase.dll ksuser.dll mf.dll mfplat.dll
mfreadwrite.dll mfuuid.dll mmdevapi.dll mapi32.dll winusb.dll mpr.dll msacm32.dll msimg32.dll
mscms.dll msvfw32.dll msvcp_win.dll msvcrt.dll mswsock.dll ncrypt.dll netapi32.dll netutils.dll
normaliz.dll ntdll.dll ole32.dll oleacc.dll oleaut32.dll opengl32.dll
pdh.dll powrprof.dll profapi.dll propsys.dll psapi.dll rasapi32.dll rpcrt4.dll
secur32.dll security.dll setupapi.dll shcore.dll shell32.dll shlwapi.dll
srvcli.dll sspicli.dll ucrtbase.dll urlmon.dll user32.dll userenv.dll usp10.dll
uxtheme.dll version.dll virtdisk.dll wer.dll wevtapi.dll win32u.dll
windowscodecs.dll windowsapp.dll runtimeobject.dll winhttp.dll wininet.dll winmm.dll winspool.drv wintrust.dll
wlanapi.dll wldap32.dll ws2_32.dll wsock32.dll wtsapi32.dll
""".split())


class DeployError(RuntimeError):
    pass


def system_dll(name: str) -> bool:
    value = name.lower()
    return value in SYSTEM_DLLS or value.startswith(("api-ms-win-", "ext-ms-win-"))


def digest(path: Path) -> str:
    with path.open("rb") as stream:
        value = hashlib.sha256()
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            value.update(block)
        return value.hexdigest()


def run(args: list[str], **kwargs) -> str:
    try:
        result = subprocess.run(args, check=True, capture_output=True, text=True,
                                errors="replace", timeout=120, **kwargs)
    except subprocess.CalledProcessError as error:
        raise DeployError(f"{Path(args[0]).name} failed ({error.returncode}):\n"
                          f"{error.stdout}\n{error.stderr}") from error
    return result.stdout.strip()


def native(path: Path) -> str:
    return run(["/usr/bin/cygpath", "-m", str(path.resolve())]) if MSYS else str(path.resolve())


def local(value: str) -> Path:
    return Path(run(["/usr/bin/cygpath", "-u", str(value)]) if MSYS else value).resolve()


def file_index(directory: Path) -> dict[str, Path]:
    result = {}
    for path in sorted(directory.iterdir()):
        if path.suffix.lower() not in (".exe", ".dll") or not path.is_file():
            continue
        key = path.name.lower()
        if key in result:
            raise DeployError(f"Case-insensitive filename collision: {path}")
        result[key] = path
    return result


def binaries(directory: Path) -> list[Path]:
    return sorted(p for p in directory.rglob("*") if p.is_file() and p.suffix.lower() in (".exe", ".dll"))


def collect_dependencies(directory: Path, source_bin: Path | None) -> dict[str, list[str]]:
    """Close the import graph, scanning plugins and copied DLLs too. None = audit only."""
    available = file_index(source_bin) if source_bin is not None else {}
    deployed = file_index(directory)
    pending = binaries(directory)
    seen: set[Path] = set()
    graph = {}
    while pending:
        binary = pending.pop()
        if binary in seen:
            continue
        seen.add(binary)
        if system_dll(binary.name) or binary.name.lower() in ("msys-2.0.dll", "cygwin1.dll"):
            raise DeployError(f"Unexpected runtime in deployment: {binary.name}")
        dependencies = imports(binary)
        graph[binary.relative_to(directory).as_posix()] = sorted(dependencies)
        for name in sorted(dependencies):
            if name in ("msys-2.0.dll", "cygwin1.dll"):
                raise DeployError(f"{binary.name} depends on {name}; rebuild with UCRT64 GCC")
            if system_dll(name):
                continue
            if name in deployed:
                pending.append(deployed[name])
                continue
            source = available.get(name)
            if source is None:
                raise DeployError(f"Missing DLL {name} required by {binary.relative_to(directory)}; "
                                  "install its UCRT64 package")
            imports(source)  # Reject wrong architecture/ELF before copying.
            target = directory / source.name
            shutil.copy2(source, target)
            deployed[name] = target
            pending.append(target)
    return dict(sorted(graph.items()))


def tool(prefix: Path, name: str) -> Path:
    for relative in ("share/qt6/bin", "libexec", "bin"):
        for filename in (name + ".exe", name + "6.exe", name + "-qt6.exe"):
            path = prefix / relative / filename
            if path.is_file():
                return path
    raise DeployError(f"Missing {name} under {prefix}; install mingw-w64-ucrt-x86_64-qt6-base")


def windeploy_command(executable: Path, qtpaths: Path, stage: Path,
                      app_name: str, help_text: str, speech: bool = False) -> list[str]:
    """Use the installed tool's advertised interface, not a Qt-version guess."""
    supported = set(re.findall(r"(?<![\w-])--[a-z][a-z0-9-]*(?![\w-])", help_text))
    missing = {"--release", "--dir"} - supported
    if missing:
        raise DeployError("windeployqt --help lacks required options: " + ", ".join(sorted(missing)))
    command = [str(executable), "--release", "--dir", native(stage)]
    # Qt's default relocation behavior is safe; no patch-suppression flag is needed.
    exclusions = ["--no-compiler-runtime", "--no-system-d3d-compiler"]
    if not speech:
        exclusions.extend(("--no-texttospeech", "--no-multimedia"))
    command.extend(option for option in exclusions if option in supported)
    for option, path in (("--qtpaths", qtpaths), ("--plugindir", stage / "plugins")):
        if option in supported:
            command.extend((option, native(path)))
    command.append(native(stage / app_name))
    return command


def normalize_plugin_layout(stage: Path, source: Path) -> None:
    """Older deploy tools put plugin categories directly beside the executable."""
    for category in sorted(source.iterdir()):
        old = stage / category.name
        if not category.is_dir() or not old.is_dir() or category.name == "plugins":
            continue
        target = stage / "plugins" / category.name
        for item in old.rglob("*"):
            other = target / item.relative_to(old)
            if item.is_file() and other.is_file() and digest(item) != digest(other):
                raise DeployError(f"Conflicting deployed plugin: {category.name}/{item.name}")
        shutil.copytree(old, target, dirs_exist_ok=True)
        shutil.rmtree(old)


def clean_environment(directory: Path) -> dict[str, str]:
    # This is test isolation, not application configuration. Keep Windows profile
    # and system variables, but remove host Qt/OpenSSL paths and injected plugins.
    result = {key: value for key, value in os.environ.items()
              if key.upper() != "PATH" and not key.upper().startswith(
                  ("QT_", "QML", "OPENSSL_", "SSL_CERT_"))}
    if MSYS:
        system = local(run(["/usr/bin/cygpath", "-S"]))
    else:
        system = Path(os.environ.get("SystemRoot", "C:/Windows")) / "System32"
    paths = (directory, system, system.parent)
    result["PATH"] = os.pathsep.join(str(p) for p in paths)
    return result


@contextlib.contextmanager
def deployment_lock(output: Path):
    lock = output.parent / ("." + output.name + ".deploy.lock")
    try:
        lock.mkdir()
    except FileExistsError as error:
        raise DeployError(f"Deployment busy: {lock}; remove only if no deployment is running") from error
    try:
        yield
    finally:
        lock.rmdir()


def verify(output: Path) -> dict:
    manifest = json.loads((output / MANIFEST).read_text(encoding="utf-8"))
    expected = manifest["files"]
    actual = {p.relative_to(output).as_posix(): digest(p) for p in output.rglob("*")
              if p.is_file() and p.relative_to(output).as_posix() != MANIFEST}
    if actual != expected:
        raise DeployError("Deployment files changed after validation; rebuild the deploy target")
    if collect_dependencies(output, None) != manifest["dependencies"]:
        raise DeployError("Deployment import graph changed")
    return manifest


def archive(output: Path, destination: Path) -> None:
    if destination == output or output in destination.parents or destination.suffix.lower() != ".zip":
        raise DeployError("Release ZIP must be outside the deployment directory and end in .zip")
    destination.parent.mkdir(parents=True, exist_ok=True)
    with deployment_lock(output):
        verify(output)
        fd, name = tempfile.mkstemp(prefix=".release-", suffix=".zip", dir=destination.parent)
        os.close(fd)
        temporary = Path(name)
        try:
            with zipfile.ZipFile(temporary, "w", zipfile.ZIP_DEFLATED, compresslevel=6, strict_timestamps=False) as bundle:
                for path in sorted(output.rglob("*")):
                    if path.is_file():
                        bundle.write(path, path.relative_to(output))
            with zipfile.ZipFile(temporary) as bundle:
                if bundle.testzip() is not None:
                    raise DeployError("Release ZIP integrity check failed")
            os.replace(temporary, destination)
        finally:
            temporary.unlink(missing_ok=True)
    print(f"PASS: release ZIP {destination}")


# These DLLs are found by Qt at runtime and need not appear in the application's PE imports.
PLUGIN_TYPES = ("platforms", "styles", "imageformats", "iconengines", "tls", "networkinformation",
                "generic", "printsupport")
SPEECH_PLUGIN_TYPES = ("texttospeech", "multimedia")


def plugins_in(folder: Path) -> dict[str, Path]:
    return file_index(folder) if folder.is_dir() else {}


def copy_reader_plugins(stage: Path, source: Path) -> None:
    # Keep installed add-ons out of the reader, even on machines set up for the full editor.
    # Qt Base provides the Windows platform, JPEG decoding and the application's ICO icon.
    required = {"platforms": ("qwindows.dll",), "imageformats": ("qjpeg.dll", "qico.dll")}
    optional = {"styles": ("qmodernwindowsstyle.dll", "qwindowsvistastyle.dll"),
                "printsupport": ("windowsprintersupport.dll", "qwindowsprintersupport.dll")}
    for category, names in (required | optional).items():
        available = plugins_in(source / category)
        for name in names:
            if name not in available:
                if category in required:
                    raise DeployError(f"Missing required Qt plugin {category}/{name}")
                continue
            output = stage / "plugins" / category
            output.mkdir(parents=True, exist_ok=True)
            shutil.copy2(available[name], output / available[name].name)


def copy_plugins(stage: Path, source: Path, speech: bool = False) -> None:
    # windeployqt can prepopulate plugins from the host Qt installation. Only
    # remove them from the temporary staging directory, before resolving imports.
    if not speech:
        for category in SPEECH_PLUGIN_TYPES:
            folder = stage / "plugins" / category
            if folder.is_dir():
                shutil.rmtree(folder)
    for category in PLUGIN_TYPES + (SPEECH_PLUGIN_TYPES if speech else ()):
        folder = source / category
        if not folder.is_dir():
            continue
        output = stage / "plugins" / category
        output.mkdir(parents=True, exist_ok=True)
        for name, plugin in file_index(folder).items():
            if name.endswith(".dll") and "qtexttospeech_mock" not in name:
                shutil.copy2(plugin, output / plugin.name)
    # A windeployqt selection can include the non-functional test speech engine.
    for path in (stage / "plugins/texttospeech").glob("*qtexttospeech_mock*.dll"):
        path.unlink()
    for category, required in (("platforms", "qwindows.dll"), ("iconengines", "qsvgicon.dll"),
                               ("imageformats", "qjpeg.dll"), ("imageformats", "qsvg.dll")):
        if required not in plugins_in(stage / "plugins" / category):
            raise DeployError(f"Missing required Qt plugin {category}/{required}")
    tls = plugins_in(stage / "plugins/tls")
    if not ({"qopensslbackend.dll", "qschannelbackend.dll"} & tls.keys()):
        raise DeployError("No usable TLS backend for HTTPS")


def openssl_abis(binary: Path) -> set[str]:
    abis = set()
    for name in imports(binary):
        if name.startswith(("libssl-", "libcrypto-")):
            match = re.fullmatch(r"lib(?:ssl|crypto)-([34](?:-x64)?)\.dll", name)
            if not match:
                raise DeployError(f"Unsupported OpenSSL runtime {name} required by {binary.name}")
            abis.add(match[1])
    return abis


def openssl_pair(plugin: Path, provider: Path, source_bin: Path) -> tuple[Path, Path]:
    # Qt may load both DLLs dynamically. In that case the provider from the same
    # UCRT64 package normally identifies its libcrypto ABI.
    runtimes = file_index(source_bin)
    linked = openssl_abis(plugin)
    required = linked | openssl_abis(provider)
    if len(required) > 1:
        raise DeployError(f"Qt and legacy.dll require incompatible OpenSSL runtimes: {sorted(required)}")
    if not required:
        required = {abi for abi in ("3-x64", "4-x64")
                    if f"libssl-{abi}.dll" in runtimes and f"libcrypto-{abi}.dll" in runtimes}
        if not required:
            raise DeployError("Missing matching libssl and libcrypto x64 DLLs for the Qt TLS plugin")
        if len(required) > 1:
            raise DeployError("OpenSSL runtime is ambiguous. Select a UCRT64 prefix with one matching pair.")
    abi = next(iter(required))
    if not linked and not abi.endswith("-x64"):
        raise DeployError("The dynamically loaded Qt OpenSSL runtime requires the -x64 suffix")
    ssl, crypto = f"libssl-{abi}.dll", f"libcrypto-{abi}.dll"
    for name in (ssl, crypto):
        if name not in runtimes:
            raise DeployError(f"Missing OpenSSL runtime {name} for the Qt TLS plugin")
        if openssl_abis(runtimes[name]) - required:
            raise DeployError(f"{name} requires an incompatible OpenSSL runtime")
    return runtimes[ssl], runtimes[crypto]


def dynamic_runtime(stage: Path, prefix: Path) -> None:
    # PDFPkcs12Reader opens this provider by filename next to the program.
    provider = next((folder / "legacy.dll" for folder in (prefix / "lib/ossl-modules", prefix / "bin")
                     if (folder / "legacy.dll").is_file()), None)
    if provider is None:
        raise DeployError("Missing OpenSSL legacy.dll provider for PKCS#12")
    plugin = plugins_in(stage / "plugins/tls").get("qopensslbackend.dll")
    if plugin:
        for path in openssl_pair(plugin, provider, prefix / "bin"):
            shutil.copy2(path, stage / path.name)
    shutil.copy2(provider, stage / provider.name)


def qt_runtime(prefix: Path, stage: Path, version: str, speech: bool, reader_only: bool = False) -> Path:
    if not WINDOWS:
        # A Linux cross build cannot run Windows Qt tools. Audit the selected target files only.
        for location in ("share/qt6/plugins", "lib/qt6/plugins", "plugins"):
            source = prefix / location
            if "qwindows.dll" in plugins_in(source / "platforms"):
                return source
        raise DeployError(f"No Windows Qt plugins in {prefix}")
    qtpaths = tool(prefix, "qtpaths")
    installed = local(run([str(qtpaths), "--query", "QT_INSTALL_PREFIX"]))
    if installed != prefix or run([str(qtpaths), "--qt-version"]) != version:
        raise DeployError("Qt prefix or version differs from the CMake build")
    source = local(run([str(qtpaths), "--query", "QT_INSTALL_PLUGINS"]))
    if prefix not in source.parents:
        raise DeployError(f"Qt plugins must come from the selected prefix: {source}")
    if reader_only:
        # Use the same explicit plugin list and PE import closure as the cross build.
        # windeployqt would add plugins and DLLs from unrelated installed Qt modules.
        return source
    deployqt = tool(prefix, "windeployqt")
    options = run([str(deployqt), "--help"])
    run(windeploy_command(deployqt, qtpaths, stage, "PDF4QT.exe", options, speech))
    normalize_plugin_layout(stage, source)
    return source


def runtime_check(stage: Path, probe: Path, qt_version: str) -> str:
    if not WINDOWS:
        return "SKIP (cross build)"
    env = clean_environment(stage)
    # The GUI's version command returns before opening settings, a document or the main window.
    run([str(stage / "PDF4QT.exe"), "--version"], cwd=stage, env=env)
    target = stage / probe.name
    shutil.copy2(probe, target)
    result = run([str(target), "-platform", "windows"], cwd=stage, env=env)
    target.unlink()
    if result != qt_version:
        raise DeployError("Unexpected Qt runtime version")
    return "PASS"


def deploy(prefix: Path, qt_core: Path, qt_version: str, binaries_to_copy: list[Path],
           data: Path, probe: Path, output: Path, ocr: bool, app_only: bool = False,
           speech: bool = False, reader_only: bool = False) -> None:
    if reader_only and (ocr or speech):
        raise DeployError("The standalone reader does not support OCR or speech")
    if qt_core.parent != prefix / "bin" or not qt_core.is_file() or not qt_version.startswith("6."):
        raise DeployError(f"Qt6::Core must come from the selected UCRT64 bin directory: {qt_core}")
    for protected in (prefix, data, *(p.parent for p in binaries_to_copy)):
        if protected == output or output in protected.parents or protected in output.parents:
            raise DeployError(f"Unsafe output directory: {output}")
    output.parent.mkdir(parents=True, exist_ok=True)
    with deployment_lock(output), tempfile.TemporaryDirectory(prefix=".qt-deploy-", dir=output.parent) as temp:
        if output.exists() and (not output.is_dir() or
                                (any(output.iterdir()) and not (output / MARKER).is_file())):
            raise DeployError(f"Refusing to replace unmanaged directory: {output}")
        stage = Path(temp) / "runtime"
        stage.mkdir()
        for binary in binaries_to_copy:
            imports(binary)
            shutil.copy2(binary, stage / binary.name)
        required = ("PDF4QT.exe",) if app_only or reader_only else ("PDF4QT.exe", "PdfTool.exe")
        for name in required:
            if not (stage / name).is_file():
                raise DeployError(f"Missing executable: {name}")
        plugins = qt_runtime(prefix, stage, qt_version, speech, reader_only)
        if reader_only:
            copy_reader_plugins(stage, plugins)
        else:
            copy_plugins(stage, plugins, speech)
        dynamic_runtime(stage, prefix)
        collect_dependencies(stage, prefix / "bin")
        for folder in ["translations", "licenses"] + (["ocr"] if ocr else []):
            shutil.copytree(data / folder, stage / folder, dirs_exist_ok=True)
        shutil.copy2(Path(__file__).resolve().parents[2] / "LICENSE", stage / "licenses/PDF4QT_LICENSE.txt")
        for src, dst in (("share/licenses", "licenses/msys2"), ("share/qt6/sbom", "qt-sbom")):
            if (prefix / src).is_dir():
                shutil.copytree(prefix / src, stage / dst)
        (stage / "qt.conf").write_text("[Paths]\nPrefix=.\nBinaries=.\nLibraries=.\nPlugins=plugins\n"
                                       "Translations=translations\n", encoding="utf-8")
        (stage / MARKER).write_text("PDF4QT\n", encoding="utf-8")
        graph = collect_dependencies(stage, None)
        result = runtime_check(stage, probe, qt_version)
        manifest = {"qt_version": qt_version, "architecture": "x86_64", "dependency_check": "PASS",
                    "runtime_check": result, "dependencies": graph,
                    "files": {p.relative_to(stage).as_posix(): digest(p)
                              for p in sorted(stage.rglob("*")) if p.is_file()}}
        (stage / MANIFEST).write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
        backup = Path(temp) / "previous"
        if output.exists():
            output.rename(backup)
        try:
            stage.rename(output)
        except OSError:
            if backup.exists():
                backup.rename(output)
            raise
    print(f"Deployed {len(graph)} executable and DLL files. Windows startup and plugin check: {result}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    actions = parser.add_subparsers(dest="action", required=True)
    package = actions.add_parser("deploy")
    for key in ("prefix", "qt-core", "qt-version", "data", "probe"):
        package.add_argument("--" + key, required=True)
    package.add_argument("--binary", action="append", required=True)
    package.add_argument("--ocr", action="store_true")
    package.add_argument("--speech", action="store_true")
    package.add_argument("--app-only", action="store_true")
    package.add_argument("--reader-only", action="store_true")
    release = actions.add_parser("archive")
    release.add_argument("--archive", required=True)
    for action in (package, release, actions.add_parser("verify")):
        action.add_argument("--output", required=True)
    args = parser.parse_args()
    try:
        if Path(args.output).is_symlink():
            raise DeployError("Deployment output cannot be a symlink")
        output = local(args.output)
        if args.action == "deploy":
            deploy(local(args.prefix), local(args.qt_core), args.qt_version, [local(p) for p in args.binary],
                   local(args.data), local(args.probe), output, args.ocr, args.app_only, args.speech, args.reader_only)
        elif args.action == "archive":
            archive(output, local(args.archive))
        else:
            with deployment_lock(output):
                print("Verified deployment. Windows startup and plugin check:", verify(output)["runtime_check"])
        return 0
    except (OSError, ValueError, KeyError, DeployError, subprocess.TimeoutExpired) as error:
        print(f"Deployment failed: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
