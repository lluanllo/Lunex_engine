"""The programs the engine is built with: Git, Visual Studio 2022 or 2026 (C++), CMake and the Vulkan SDK.
What is missing is installed without questions (winget, or the official installer), then found again."""
import glob
import os

import console
import shell

VULKAN_VERSION = "1.3.290.0"
VULKAN_INSTALLER = f"https://sdk.lunarg.com/sdk/download/{VULKAN_VERSION}/windows/VulkanSDK-{VULKAN_VERSION}-Installer.exe"
VULKAN_DEBUG_COMPONENT = "com.lunarg.vulkan.debug"     # shaderc / SPIRV-Cross for Debug builds (shaderc_combinedd.lib)
VS_CPP = "Microsoft.VisualStudio.Component.VC.Tools.x86.x64"
VS_WORKLOAD = "Microsoft.VisualStudio.Workload.NativeDesktop"
PROGRAM_FILES = os.environ.get("ProgramFiles", r"C:\Program Files")
PROGRAM_FILES_X86 = os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)")
VSWHERE = os.path.join(PROGRAM_FILES_X86, r"Microsoft Visual Studio\Installer\vswhere.exe")


def winget_install(package, extra=()):
    winget = shell.which("winget")
    if not winget:
        console.fail(f"falta {package} y winget no esta disponible: instala 'App Installer' desde la Microsoft Store y vuelve a ejecutar Setup.bat")
    console.info(f"instalando {package} con winget (puede tardar)...")
    shell.run([winget, "install", "-e", "--id", package, "--silent", "--accept-package-agreements", "--accept-source-agreements", *extra], check=False)


# ---- Git ----
def ensure_git():
    git = shell.which("git", [os.path.join(PROGRAM_FILES, r"Git\cmd")])
    if not git:
        winget_install("Git.Git")
        git = shell.which("git", [os.path.join(PROGRAM_FILES, r"Git\cmd")])
    if not git:
        console.fail("no se encontro Git despues de instalarlo: abre una consola nueva y vuelve a ejecutar Setup.bat")
    console.ok(f"Git: {shell.output([git, '--version'])}")
    return git


# ---- Visual Studio 2022 or 2026 with C++ ----
def visual_studio(require_cpp=True):
    """Install path of the newest Visual Studio from 2022 on (with the C++ tools when require_cpp), or None."""
    if not os.path.isfile(VSWHERE):
        return None
    args = [VSWHERE, "-latest", "-products", "*", "-version", "[17.0,", "-property", "installationPath"]
    if require_cpp:
        args[1:1] = ["-requires", VS_CPP]
    path = shell.output(args).splitlines()
    return path[0] if path else None


def major_version(vs_path):
    """17 for Visual Studio 2022, 18 for 2026."""
    text = shell.output([VSWHERE, "-path", vs_path, "-property", "installationVersion"])
    return int(text.split(".")[0]) if text[:1].isdigit() else 17


def ensure_visual_studio():
    path = visual_studio()
    if path:
        console.ok(f"Visual Studio con C++: {path}")
        return path
    existing = visual_studio(require_cpp=False)
    if existing:
        # Visual Studio is there without the C++ desktop workload: the installer adds it
        console.info("Visual Studio no tiene 'Desarrollo para el escritorio con C++': se anade...")
        installer = os.path.join(PROGRAM_FILES_X86, r"Microsoft Visual Studio\Installer\setup.exe")
        shell.run([installer, "modify", "--installPath", existing, "--add", VS_WORKLOAD, "--includeRecommended", "--passive", "--norestart"], check=False)
    else:
        console.info("no hay Visual Studio 2022 ni 2026: se instala Community 2022 con C++ (varios GB, puede tardar mucho)...")
        winget_install("Microsoft.VisualStudio.2022.Community",
                       ["--override", f"--wait --passive --norestart --add {VS_WORKLOAD} --includeRecommended"])
    path = visual_studio()
    if not path:
        console.fail("no se pudo instalar Visual Studio con C++: instala 2022 o 2026 a mano (carga de trabajo 'Desarrollo para el escritorio con C++') y vuelve a ejecutar Setup.bat")
    console.ok(f"Visual Studio con C++: {path}")
    return path


def msbuild(vs_path):
    found = glob.glob(os.path.join(vs_path, r"MSBuild\Current\Bin\amd64\MSBuild.exe")) or glob.glob(os.path.join(vs_path, r"MSBuild\Current\Bin\MSBuild.exe"))
    return found[0] if found else None


# ---- CMake (Assimp is built with it) ----
def ensure_cmake(vs_path):
    # Visual Studio brings one with its C++ tools for CMake
    bundled = os.path.join(vs_path, r"Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin")
    cmake = shell.which("cmake", [bundled, os.path.join(PROGRAM_FILES, r"CMake\bin")])
    if major_version(vs_path) >= 18 and os.path.isfile(os.path.join(bundled, "cmake.exe")):
        cmake = os.path.join(bundled, "cmake.exe")   # (one on the PATH may be too old to know Visual Studio 2026)
    if not cmake:
        winget_install("Kitware.CMake")
        cmake = shell.which("cmake", [os.path.join(PROGRAM_FILES, r"CMake\bin")])
    if not cmake:
        console.fail("no se encontro CMake despues de instalarlo: abre una consola nueva y vuelve a ejecutar Setup.bat")
    console.ok(f"CMake: {cmake}")
    return cmake


# ---- Vulkan SDK ----
def _vulkan_installs():
    """Vulkan SDK folders: the one the environment names, then any under C:\\VulkanSDK (newest first)."""
    found = []
    env = os.environ.get("VULKAN_SDK")
    if env and os.path.isdir(env):
        found.append(env)
    for d in sorted(glob.glob(r"C:\VulkanSDK\*"), reverse=True):
        if os.path.isdir(os.path.join(d, "Lib")) and d not in found:
            found.append(d)
    return found


def _has(sdk, lib):
    return os.path.isfile(os.path.join(sdk, "Lib", lib))


def ensure_vulkan_sdk(scratch):
    sdks = [s for s in _vulkan_installs() if _has(s, "vulkan-1.lib") and _has(s, "shaderc_combined.lib")]
    sdk = sdks[0] if sdks else None
    if not sdk:
        installer = os.path.join(scratch, f"VulkanSDK-{VULKAN_VERSION}-Installer.exe")
        if not os.path.isfile(installer):
            console.info(f"descargando el Vulkan SDK {VULKAN_VERSION}...")
            shell.download(VULKAN_INSTALLER, installer)
        console.info("instalando el Vulkan SDK (Windows pedira permiso de administrador)...")
        target = os.path.join(r"C:\VulkanSDK", VULKAN_VERSION)
        shell.run([installer, "--root", target, "--accept-licenses", "--default-answer", "--confirm-command", "install", VULKAN_DEBUG_COMPONENT], check=False)
        sdk = target if _has(target, "vulkan-1.lib") else None
        if not sdk:
            console.fail(f"no se pudo instalar el Vulkan SDK: instalalo desde https://vulkan.lunarg.com (con 'Shader Toolchain Debug Symbols') y vuelve a ejecutar Setup.bat")
    # Debug builds link the debug shader compiler libraries: an optional component of the SDK
    if not _has(sdk, "shaderc_combinedd.lib"):
        tool = os.path.join(sdk, "maintenancetool.exe")
        if os.path.isfile(tool):
            console.info("anadiendo las librerias de depuracion del Vulkan SDK (Windows pedira permiso)...")
            shell.run([tool, "--accept-licenses", "--default-answer", "--confirm-command", "install", VULKAN_DEBUG_COMPONENT], check=False)
        if not _has(sdk, "shaderc_combinedd.lib"):
            console.warn("faltan las librerias de depuracion del Vulkan SDK: Release compila, Debug no (instala el componente 'Shader Toolchain Debug Symbols')")
    # Premake and the build read it from the environment (programs started from this run see it now)
    os.environ["VULKAN_SDK"] = sdk
    console.ok(f"Vulkan SDK: {sdk}")
    return sdk
