"""Assimp (3D model import) is built with CMake into vendor/assimp/lib/{Debug,Release}: a DLL and its import
library per configuration, the names premake5.lua links. Also run by the 'Assimp' project of the solution
(Dependencies), so a build in Visual Studio makes them when they are missing.
  python scripts/setup/assimp.py [--force]"""
import os
import shutil
import sys

import console
import shell

ROOT = "vendor/assimp"
BUILD = os.path.join(ROOT, "build")
OUTPUTS = {
    "Debug": ("assimp-vc143-mtd.dll", "assimp-vc143-mtd.lib"),
    "Release": ("assimp-vc143-mt.dll", "assimp-vc143-mt.lib"),
}
OPTIONS = [
    "-DASSIMP_BUILD_TESTS=OFF", "-DASSIMP_BUILD_ASSIMP_TOOLS=OFF", "-DASSIMP_BUILD_SAMPLES=OFF", "-DASSIMP_INSTALL=OFF",
    "-DBUILD_SHARED_LIBS=ON", "-DASSIMP_BUILD_ZLIB=ON", "-DASSIMP_NO_EXPORT=ON", "-DASSIMP_WARNINGS_AS_ERRORS=OFF",
    "-DASSIMP_BUILD_ALL_IMPORTERS_BY_DEFAULT=OFF", "-DASSIMP_BUILD_OBJ_IMPORTER=ON", "-DASSIMP_BUILD_FBX_IMPORTER=ON",
    "-DASSIMP_BUILD_GLTF_IMPORTER=ON",
]


def is_built():
    return all(os.path.isfile(os.path.join(ROOT, "lib", config, f)) for config, files in OUTPUTS.items() for f in files) \
        and os.path.isfile(os.path.join(ROOT, "include", "assimp", "config.h"))


def _find(config, name, kind):
    """The file CMake made (named like ours, or plain assimp.*)."""
    for folder in (os.path.join(BUILD, kind, config), os.path.join(BUILD, "code", config)):
        for candidate in (name, "assimp" + os.path.splitext(name)[1]):
            path = os.path.join(folder, candidate)
            if os.path.isfile(path):
                return path
    return None


# CMake's name for each Visual Studio (18 needs CMake 4.2: Visual Studio 2026 brings one)
GENERATORS = {17: "Visual Studio 17 2022", 18: "Visual Studio 18 2026"}


def build(cmake, visual_studio=17, force=False):
    if is_built() and not force:
        console.ok("Assimp ya compilado")
        return
    if not os.path.isfile(os.path.join(ROOT, "CMakeLists.txt")):
        console.fail("vendor/assimp esta vacio: ejecuta 'git submodule update --init --recursive'")
    console.info("configurando Assimp con CMake...")
    shell.run([cmake, "-S", ROOT, "-B", BUILD, "-G", GENERATORS.get(visual_studio, GENERATORS[18]), "-A", "x64", *OPTIONS], quiet=True)
    for config in OUTPUTS:
        console.info(f"compilando Assimp ({config}, unos minutos)...")
        shell.run([cmake, "--build", BUILD, "--config", config, "--parallel"], quiet=True)
    for config, (dll, lib) in OUTPUTS.items():
        target = os.path.join(ROOT, "lib", config)
        os.makedirs(target, exist_ok=True)
        for name, kind in ((dll, "bin"), (lib, "lib")):
            made = _find(config, name, kind)
            if not made:
                console.fail(f"CMake no produjo {name} ({config}): mira vendor/assimp/build")
            shutil.copy2(made, os.path.join(target, name))
    # The configuration header CMake generated is the one the engine includes
    generated = os.path.join(BUILD, "include", "assimp", "config.h")
    if os.path.isfile(generated):
        shutil.copy2(generated, os.path.join(ROOT, "include", "assimp", "config.h"))
    console.ok("Assimp compilado (vendor/assimp/lib)")


if __name__ == "__main__":
    os.chdir(os.path.join(os.path.dirname(os.path.realpath(__file__)), "..", ".."))
    sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))
    import tools
    try:
        if is_built() and "--force" not in sys.argv:
            sys.exit(0)
        vs = tools.ensure_visual_studio()
        build(tools.ensure_cmake(vs), tools.major_version(vs), force="--force" in sys.argv)
    except console.SetupError as e:
        print(f"ERROR: {e}")
        sys.exit(1)
