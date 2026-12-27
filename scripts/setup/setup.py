"""Lunex Engine setup: everything a new machine needs, without questions.
  Setup.bat [--config Debug|Release|Dist] [--no-build] [--no-dlss]
 1. Tools: Git, Visual Studio 2022 or 2026 with C++, CMake, Vulkan SDK (installed when missing)
 2. Libraries: the submodules of vendor/ at their pinned commits, and the engine's patches on them
 3. Assimp built with CMake
 4. NVIDIA DLSS SDK and NVIDIA Streamline / DLSS Frame Generation (optional: the engine builds without them)
 5. The Visual Studio solution (premake)
 6. A first build of the editor"""
import argparse
import os
import sys
import tempfile

HERE = os.path.dirname(os.path.realpath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.dirname(HERE))   # scripts/ (DLSS.py)

import console   # noqa: E402
import tools     # noqa: E402
import dependencies   # noqa: E402
import assimp    # noqa: E402
import project   # noqa: E402


def main():
    parser = argparse.ArgumentParser(description="Lunex Engine setup")
    parser.add_argument("--config", default="Debug", choices=["Debug", "Release", "Dist"], help="configuracion de la primera compilacion")
    parser.add_argument("--no-build", action="store_true", help="solo prepara la solucion, sin compilar")
    parser.add_argument("--no-dlss", action="store_true", help="sin el SDK de NVIDIA DLSS")
    args = parser.parse_args()
    os.chdir(os.path.join(HERE, "..", ".."))
    scratch = os.path.join(tempfile.gettempdir(), "LunexSetup")

    console.banner("Lunex Engine - Setup")
    console.begin(6 if not args.no_build else 5)
    try:
        console.step("Herramientas")
        git = tools.ensure_git()
        vs = tools.ensure_visual_studio()
        cmake = tools.ensure_cmake(vs)
        tools.ensure_vulkan_sdk(scratch)

        console.step("Librerias (submodulos de vendor/)")
        dependencies.update_submodules(git)
        dependencies.apply_patches(git)
        dependencies.verify()

        console.step("Assimp")
        assimp.build(cmake, tools.major_version(vs))

        console.step("NVIDIA DLSS SDK (opcional)")
        if args.no_dlss:
            console.info("omitido (--no-dlss): el motor compila sin DLSS")
        else:
            import DLSS
            DLSS.CheckDLSSSDK()

        console.step("NVIDIA Streamline: DLSS Frame Generation (opcional)")
        if args.no_dlss:
            console.info("omitido (--no-dlss): el motor compila sin Frame Generation")
        else:
            import Streamline
            Streamline.CheckStreamlineSDK()

        console.step("Solucion de Visual Studio")
        project.generate()

        if not args.no_build:
            console.step(f"Compilacion ({args.config})")
            project.build(tools.msbuild(vs), args.config)
    except console.SetupError as e:
        print(f"\nERROR: {e}")
        return 1
    except KeyboardInterrupt:
        print("\nCancelado")
        return 1

    console.banner("Listo")
    print("  Abre Lunex-Engine.sln en Visual Studio 2022 o 2026 (proyecto de inicio: Lunex-Editor)")
    if not args.no_build:
        print(f"  o ejecuta bin\\{args.config}-windows-x86_64\\Lunex-Editor\\Lunex-Editor.exe desde Lunex-Editor\\")
    return 0


if __name__ == "__main__":
    sys.exit(main())
