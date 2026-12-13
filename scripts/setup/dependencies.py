"""The libraries in vendor/: every one is a git submodule pinned to the commit the engine is built with
(.gitmodules), plus the patches the engine needs on top of them (setup/patches/<folder>/*.patch)."""
import glob
import os

import console
import shell

# A file each library must have once checked out
REQUIRED = {
    "GLFW": "vendor/GLFW/include/GLFW/glfw3.h",
    "ImGui (docking)": "vendor/ImGuiLib/imgui.h",
    "imgui-node-editor": "vendor/imgui-node-editor/imgui_node_editor.h",
    "ImGuizmo": "vendor/ImGuizmo/ImGuizmo.h",
    "glm": "vendor/glm/glm/glm.hpp",
    "yaml-cpp": "vendor/yaml-cpp/include/yaml-cpp/yaml.h",
    "Box2D": "vendor/Box2D/include/box2d/box2d.h",
    "Bullet3": "vendor/Bullet3/src/btBulletDynamicsCommon.h",
    "Assimp": "vendor/assimp/include/assimp/Importer.hpp",
    # In the repository itself
    "Glad": "vendor/Glad/src/glad.c",
    "spdlog": "vendor/spdlog/include/spdlog/spdlog.h",
    "EnTT": "vendor/entt/include/entt.hpp",
    "stb_image": "vendor/stb_image/stb_image.h",
    "miniaudio": "vendor/miniaudio/miniaudio.h",
    "Premake": "vendor/bin/premake/premake5.exe",
}


def update_submodules(git):
    if not os.path.isdir(".git"):
        console.fail("esta carpeta no es un clon de git (descargada como zip?): clona el repositorio con 'git clone --recursive' y ejecuta Setup.bat dentro")
    # Assimp has paths past the 260 characters of Windows (contrib/draco): without long paths git
    # cannot check it out. Set in this clone and passed down to every submodule git starts
    shell.run([git, "config", "core.longpaths", "true"], quiet=True)
    long_paths = [git, "-c", "core.longpaths=true"]
    shell.run([*long_paths, "submodule", "sync", "--recursive"], quiet=True)
    if shell.run([*long_paths, "submodule", "update", "--init", "--recursive", "--jobs", "8"], check=False) != 0:
        # A submodule left in a half state (an interrupted clone): start it again clean
        console.warn("algun submodulo no se pudo actualizar: se limpian y se vuelve a intentar")
        shell.run([*long_paths, "submodule", "foreach", "--recursive", "git reset --hard && git clean -fd"], check=False)
        shell.run([*long_paths, "submodule", "update", "--init", "--recursive", "--force"])
    # And in each submodule, so git status / pull keep working there
    shell.run([git, "submodule", "foreach", "--recursive", "git config core.longpaths true"], check=False, quiet=True)
    console.ok("submodulos actualizados")


def apply_patches(git):
    for patch in sorted(glob.glob(os.path.join("scripts", "setup", "patches", "*", "*.patch"))):
        folder = os.path.join("vendor", os.path.basename(os.path.dirname(patch)))
        name = os.path.basename(patch)
        patch = os.path.abspath(patch)
        flags = ["--ignore-whitespace", "--whitespace=nowarn"]
        if shell.run([git, "-C", folder, "apply", "--reverse", "--check", *flags, patch], check=False, quiet=True) == 0:
            console.ok(f"{folder}: {name} ya aplicado")
        elif shell.run([git, "-C", folder, "apply", *flags, patch], check=False) == 0:
            console.ok(f"{folder}: {name} aplicado")
        else:
            console.fail(f"no se pudo aplicar {name} en {folder}: ejecuta 'git -C {folder} checkout .' y vuelve a ejecutar Setup.bat")


def verify():
    missing = [name for name, path in REQUIRED.items() if not os.path.isfile(path)]
    if missing:
        console.fail("faltan librerias: " + ", ".join(missing) + " (ejecuta 'git submodule update --init --recursive')")
    console.ok(f"{len(REQUIRED)} librerias en vendor/")
