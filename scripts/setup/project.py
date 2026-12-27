"""The Visual Studio solution (premake) and its first build."""
import os

import console
import shell

PREMAKE = os.path.join("vendor", "bin", "premake", "premake5.exe")
SOLUTION = "Lunex-Engine.sln"


def generate():
    # (also for Visual Studio 2026: the projects use the toolset of the one that opens them)
    shell.run([PREMAKE, "vs2022"], quiet=True)
    if not os.path.isfile(SOLUTION):
        console.fail("premake no genero Lunex-Engine.sln")
    console.ok(f"{SOLUTION} generado (Dependencies: GLFW, Glad, ImGui, yaml-cpp, Box2D, Bullet3, Assimp)")


def build(msbuild, config):
    if not msbuild:
        console.fail("no se encontro MSBuild de Visual Studio")
    console.info(f"compilando {config} (la primera vez tarda varios minutos)...")
    code = shell.run([msbuild, SOLUTION, "/m", "/nologo", "/v:minimal", f"/p:Configuration={config}", "/p:Platform=x64"], check=False)
    if code != 0:
        console.fail(f"la compilacion de {config} fallo (los errores estan arriba)")
    console.ok(f"{config} compilado: bin/{config}-windows-x86_64/Lunex-Editor/Lunex-Editor.exe")
