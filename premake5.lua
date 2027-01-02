workspace "Lunex-Engine"
    architecture "x86_64"
    startproject "Lunex-Editor"

    configurations {
        "Debug",
        "Release",
        "Dist"
    }

    flags {
        "MultiProcessorCompile"
    }

    -- ImGui item hooks (label and rectangle of every widget) for the editor's UI tests (LUNEX_UITEST);
    -- they cost nothing unless a test turns them on
    defines { "IMGUI_ENABLE_TEST_ENGINE" }

    -- GCC 13 rejects a member named like its type ("CompareFunc CompareFunc;"), which MSVC and Clang accept
    filter { "system:linux", "language:C++" }
        buildoptions { "-Wno-changes-meaning" }
    filter {}

-- The toolset of the Visual Studio that opens the solution: v143 in 2022, v145 in 2026
if _ACTION and _ACTION:sub(1, 2) == "vs" then
    require "vstudio"
    premake.override(premake.vstudio.vc2010, "platformToolset", function(base, cfg)
        premake.w("<PlatformToolset>$(DefaultPlatformToolset)</PlatformToolset>")
    end)
end

outputdir = "%{cfg.buildcfg}-%{cfg.system}-%{cfg.architecture}"

VULKAN_SDK = os.getenv("VULKAN_SDK")

-- ============================================================================
-- NVIDIA DLSS SDK (optional): scripts/DLSS.py downloads it into vendor/DLSS (not committed)
-- ============================================================================
DLSS_SDK_PATH = "vendor/DLSS"
DLSS_AVAILABLE = os.target() == "windows" and os.isfile(DLSS_SDK_PATH .. "/include/nvsdk_ngx_vk.h") and os.isfile(DLSS_SDK_PATH .. "/lib/nvsdk_ngx_d.lib")
if DLSS_AVAILABLE then
    print("NVIDIA DLSS SDK found: " .. DLSS_SDK_PATH)
else
    print("NVIDIA DLSS SDK not found - DLSS disabled (run scripts/DLSS.py to enable it)")
end

-- ============================================================================
-- NVIDIA Streamline (optional): DLSS Frame Generation + Reflex. scripts/Streamline.py downloads
-- it into vendor/Streamline (not committed). The engine loads sl.interposer.dll at run time
-- only when a game asks for frame generation, so nothing links against it.
-- ============================================================================
STREAMLINE_SDK_PATH = "vendor/Streamline"
STREAMLINE_DLLS = { "sl.interposer.dll", "sl.common.dll", "sl.dlss_g.dll", "sl.reflex.dll", "sl.pcl.dll", "nvngx_dlssg.dll", "NvLowLatencyVk.dll" }
STREAMLINE_AVAILABLE = os.target() == "windows" and os.isfile(STREAMLINE_SDK_PATH .. "/include/sl.h") and os.isfile(STREAMLINE_SDK_PATH .. "/bin/sl.interposer.dll")
if STREAMLINE_AVAILABLE then
    print("NVIDIA Streamline found: " .. STREAMLINE_SDK_PATH)
else
    print("NVIDIA Streamline not found - DLSS Frame Generation disabled (run scripts/Streamline.py to enable it)")
end

-- DLSS runtime next to an executable
function CopyDLSSRuntime()
    if DLSS_AVAILABLE then
        -- Super resolution and ray reconstruction (the driver loads them from next to the executable)
        postbuildcommands {
            "{COPY} \"$(SolutionDir)vendor/DLSS/bin/nvngx_dlss.dll\" \"%{cfg.targetdir}\"",
            "{COPY} \"$(SolutionDir)vendor/DLSS/bin/nvngx_dlssd.dll\" \"%{cfg.targetdir}\"",
        }
    end
    if STREAMLINE_AVAILABLE then
        -- Frame generation: the interposer and its plugins (Compile Project copies every DLL of the runtime)
        for _, dll in ipairs(STREAMLINE_DLLS) do
            postbuildcommands { "{COPY} \"$(SolutionDir)vendor/Streamline/bin/" .. dll .. "\" \"%{cfg.targetdir}\"" }
        end
    end
end

-- ============================================================================
-- Wwise SDK detection (optional): WWISESDK is set by the Audiokinetic launcher
-- ============================================================================
WWISE_SDK = os.getenv("WWISESDK") or ((os.getenv("WWISEROOT") or "") ~= "" and (os.getenv("WWISEROOT") .. "/SDK")) or nil
WWISE_AVAILABLE = os.target() == "windows" and WWISE_SDK ~= nil and os.isfile(WWISE_SDK .. "/include/AK/AkWwiseSDKVersion.h")
if WWISE_AVAILABLE then
    WWISE_SDK = WWISE_SDK:gsub("\\", "/")
    print("Wwise SDK found: " .. WWISE_SDK)
    -- Static libraries of the installed toolset (Profile: can be profiled from the Wwise authoring tool)
    local wwise_platform = os.isdir(WWISE_SDK .. "/x64_vc170") and "/x64_vc170" or "/x64_vc160"
    filter "configurations:Debug"
        libdirs { WWISE_SDK .. wwise_platform .. "/Debug/lib" }
    filter "configurations:Release"
        libdirs { WWISE_SDK .. wwise_platform .. "/Profile/lib" }
    filter "configurations:Dist"
        libdirs { WWISE_SDK .. wwise_platform .. "/Release/lib" }
        defines { "AK_OPTIMIZED" }
    filter {}
else
    print("Wwise SDK not found - audio uses the built-in engine only")
end

-- Include directories relative to the solution directory
IncludeDir = {}
IncludeDir["GLFW"]      = "vendor/GLFW/include"
IncludeDir["Glad"]      = "vendor/Glad/include"
IncludeDir["ImGui"]     = "vendor/ImGuiLib"
IncludeDir["glm"]       = "vendor/glm"
IncludeDir["stb_image"] = "vendor/stb_image"
IncludeDir["entt"]      = "vendor/entt/include"
IncludeDir["yaml_cpp"]  = "vendor/yaml-cpp/include"
IncludeDir["Box2D"]     = "vendor/Box2D/include" 
IncludeDir["ImGuizmo"]  = "vendor/ImGuizmo"
IncludeDir["meshoptimizer"] = "vendor/meshoptimizer"
IncludeDir["Assimp"]    = "vendor/assimp/include"
IncludeDir["Bullet3"]   = "vendor/Bullet3/src"
IncludeDir["NodeEditor"] = "vendor/imgui-node-editor"
IncludeDir["miniaudio"] = "vendor/miniaudio"
IncludeDir["Recast"]    = "vendor/recastnavigation/Recast/Include"
IncludeDir["ENet"]      = "vendor/enet/include"
IncludeDir["Detour"]    = "vendor/recastnavigation/Detour/Include"
IncludeDir["DetourCrowd"] = "vendor/recastnavigation/DetourCrowd/Include"
IncludeDir["DetourTileCache"] = "vendor/recastnavigation/DetourTileCache/Include"
IncludeDir["Lunex"]     = "Lunex/src"
IncludeDir["VulkanSDK"] = "%{VULKAN_SDK}/Include"

-- ✅ Librerías de Vulkan y Assimp
LibraryDir = {}
LibraryDir["VulkanSDK"] = "%{VULKAN_SDK}/Lib"
LibraryDir["Assimp"]    = "vendor/assimp/lib"

Library = {}
Library["Vulkan"] = "%{LibraryDir.VulkanSDK}/vulkan-1.lib"

-- ✅ Usar versiones específicas para Debug y Release (corrige nombres)
Library["ShaderC_Debug"] = "%{LibraryDir.VulkanSDK}/shaderc_combinedd.lib"
Library["ShaderC_Release"] = "%{LibraryDir.VulkanSDK}/shaderc_combined.lib"

Library["SPIRV_Cross_Debug"] = "%{LibraryDir.VulkanSDK}/spirv-cross-cored.lib"
Library["SPIRV_Cross_Release"] = "%{LibraryDir.VulkanSDK}/spirv-cross-core.lib"

Library["SPIRV_Cross_GLSL_Debug"] = "%{LibraryDir.VulkanSDK}/spirv-cross-glsld.lib"
Library["SPIRV_Cross_GLSL_Release"] = "%{LibraryDir.VulkanSDK}/spirv-cross-glsl.lib"

-- Assimp libraries
Library["Assimp_Debug_Name"] = "assimp-vc143-mtd"
Library["Assimp_Release_Name"] = "assimp-vc143-mt"


-- ============================================================================
-- DEPENDENCIES
-- ============================================================================
group "Dependencies"

-- GLFW Project
project "GLFW"
    kind "StaticLib"
    language "C"
    staticruntime "off"
    warnings "off"

    targetdir ("bin/" .. outputdir .. "/%{prj.name}")
    objdir ("bin-int/" .. outputdir .. "/%{prj.name}")

    files
    {
        "vendor/GLFW/include/GLFW/glfw3.h",
        "vendor/GLFW/include/GLFW/glfw3native.h",
        "vendor/GLFW/src/glfw_config.h",
        "vendor/GLFW/src/context.c",
        "vendor/GLFW/src/init.c",
        "vendor/GLFW/src/input.c",
        "vendor/GLFW/src/monitor.c",
        "vendor/GLFW/src/null_init.c",
        "vendor/GLFW/src/null_joystick.c",
        "vendor/GLFW/src/null_monitor.c",
        "vendor/GLFW/src/null_window.c",
        "vendor/GLFW/src/platform.c",
        "vendor/GLFW/src/vulkan.c",
        "vendor/GLFW/src/window.c",
    }

    filter "system:windows"
        systemversion "latest"

        files
        {
            "vendor/GLFW/src/win32_init.c",
            "vendor/GLFW/src/win32_joystick.c",
            "vendor/GLFW/src/win32_module.c",
            "vendor/GLFW/src/win32_monitor.c",
            "vendor/GLFW/src/win32_time.c",
            "vendor/GLFW/src/win32_thread.c",
            "vendor/GLFW/src/win32_window.c",
            "vendor/GLFW/src/wgl_context.c",
            "vendor/GLFW/src/egl_context.c",
            "vendor/GLFW/src/osmesa_context.c"
        }

        defines 
        { 
            "_GLFW_WIN32",
            "_CRT_SECURE_NO_WARNINGS"
        }

    filter "system:linux"
        pic "On"
        files
        {
            "vendor/GLFW/src/x11_init.c",
            "vendor/GLFW/src/x11_monitor.c",
            "vendor/GLFW/src/x11_window.c",
            "vendor/GLFW/src/xkb_unicode.c",
            "vendor/GLFW/src/posix_module.c",
            "vendor/GLFW/src/posix_poll.c",
            "vendor/GLFW/src/posix_time.c",
            "vendor/GLFW/src/posix_thread.c",
            "vendor/GLFW/src/glx_context.c",
            "vendor/GLFW/src/egl_context.c",
            "vendor/GLFW/src/osmesa_context.c",
            "vendor/GLFW/src/linux_joystick.c"
        }
        defines { "_GLFW_X11" }

    filter "configurations:Debug"
        runtime "Debug"
        symbols "on"

    filter "configurations:Release"
        runtime "Release"
        optimize "on"

    filter "configurations:Dist"
        runtime "Release"
        optimize "on"

-- Glad Project
project "Glad"
    kind "StaticLib"
    language "C"
    staticruntime "off"

    targetdir ("bin/" .. outputdir .. "/%{prj.name}")
    objdir ("bin-int/" .. outputdir .. "/%{prj.name}")

    files
    {
        "vendor/Glad/include/glad/glad.h",
        "vendor/Glad/include/KHR/khrplatform.h",
        "vendor/Glad/src/glad.c",
    }

    includedirs
    {
        "vendor/Glad/include",
    }

    filter "system:windows"
        systemversion "latest"

    filter "configurations:Debug"
        runtime "Debug"
        symbols "on"

    filter "configurations:Release"
        runtime "Release"
        optimize "on"

    filter "configurations:Dist"
        runtime "Release"
        optimize "on"

-- ImGui Project
project "ImGui"
    kind "StaticLib"
    language "C++"
    cppdialect "C++20"
    staticruntime "off"

    targetdir ("bin/" .. outputdir .. "/%{prj.name}")
    objdir ("bin-int/" .. outputdir .. "/%{prj.name}")

    files
    {
        "vendor/ImGuiLib/imconfig.h",
        "vendor/ImGuiLib/imgui.h",
        "vendor/ImGuiLib/imgui.cpp",
        "vendor/ImGuiLib/imgui_draw.cpp",
        "vendor/ImGuiLib/imgui_internal.h",
        "vendor/ImGuiLib/imgui_tables.cpp",
        "vendor/ImGuiLib/imgui_widgets.cpp",
        "vendor/ImGuiLib/imstb_rectpack.h",
        "vendor/ImGuiLib/imstb_textedit.h",
        "vendor/ImGuiLib/imstb_truetype.h",
        "vendor/ImGuiLib/imgui_demo.cpp",

        -- imgui-node-editor (thedmd): material graphs / future blueprints
        "vendor/imgui-node-editor/*.h",
        "vendor/imgui-node-editor/*.inl",
        "vendor/imgui-node-editor/*.cpp"
    }

    includedirs
    {
        "vendor/ImGuiLib",
        "vendor/imgui-node-editor"
    }

    filter "system:windows"
        systemversion "latest"

    filter "configurations:Debug"
        runtime "Debug"
        symbols "on"

    filter "configurations:Release"
        runtime "Release"
        optimize "on"

    filter "configurations:Dist"
        runtime "Release"
        optimize "on"

-- yaml-cpp Project
project "yaml-cpp"
    kind "StaticLib"
    language "C++"
    cppdialect "C++20"
    staticruntime "off"

    targetdir ("bin/" .. outputdir .. "/%{prj.name}")
    objdir ("bin-int/" .. outputdir .. "/%{prj.name}")

    files
    {
        "vendor/yaml-cpp/src/**.h",
        "vendor/yaml-cpp/src/**.cpp",
        "vendor/yaml-cpp/include/**.h"
    }

    includedirs
    {
        "vendor/yaml-cpp/include"
    }

    defines
    {
        "YAML_CPP_STATIC_DEFINE"
    }

    filter "system:windows"
        systemversion "latest"

    filter "system:linux"
        pic "On"
        systemversion "latest"

    filter "configurations:Debug"
        runtime "Debug"
        symbols "on"

    filter "configurations:Release"
        runtime "Release"
        optimize "on"

    filter "configurations:Dist"
        runtime "Release"
        optimize "on"

-- ENet (reliable and unreliable UDP: multiplayer)
project "ENet"
    kind "StaticLib"
    language "C"
    staticruntime "off"

    targetdir ("bin/" .. outputdir .. "/%{prj.name}")
    objdir ("bin-int/" .. outputdir .. "/%{prj.name}")

    files
    {
        "vendor/enet/callbacks.c", "vendor/enet/compress.c", "vendor/enet/host.c", "vendor/enet/list.c",
        "vendor/enet/packet.c", "vendor/enet/peer.c", "vendor/enet/protocol.c", "vendor/enet/win32.c", "vendor/enet/unix.c"
    }

    includedirs { "%{IncludeDir.ENet}" }

    filter "system:windows"
        systemversion "latest"
        defines { "_WINSOCK_DEPRECATED_NO_WARNINGS", "_CRT_SECURE_NO_WARNINGS" }

    filter "configurations:Debug"
        runtime "Debug"
        symbols "on"

    filter "configurations:Release"
        runtime "Release"
        optimize "on"

    filter "configurations:Dist"
        runtime "Release"
        optimize "on"

-- Recast & Detour (navigation meshes, paths, crowds)
project "Recast"
    kind "StaticLib"
    language "C++"
    cppdialect "C++17"
    staticruntime "off"

    targetdir ("bin/" .. outputdir .. "/%{prj.name}")
    objdir ("bin-int/" .. outputdir .. "/%{prj.name}")

    files
    {
        "vendor/recastnavigation/Recast/Source/**.cpp",
        "vendor/recastnavigation/Detour/Source/**.cpp",
        "vendor/recastnavigation/DetourCrowd/Source/**.cpp",
        "vendor/recastnavigation/DetourTileCache/Source/**.cpp"
    }

    includedirs
    {
        "%{IncludeDir.Recast}",
        "%{IncludeDir.Detour}",
        "%{IncludeDir.DetourCrowd}",
        "%{IncludeDir.DetourTileCache}"
    }

    filter "system:windows"
        systemversion "latest"

    filter "configurations:Debug"
        runtime "Debug"
        symbols "on"

    filter "configurations:Release"
        runtime "Release"
        optimize "on"

    filter "configurations:Dist"
        runtime "Release"
        optimize "on"

-- Box2D Project
project "Box2D"
    kind "StaticLib"
    language "C"
    cdialect "C11"
    staticruntime "off"

    targetdir ("bin/" .. outputdir .. "/%{prj.name}")
    objdir ("bin-int/" .. outputdir .. "/%{prj.name}")

    files
    {
        "vendor/Box2D/src/**.h",
        "vendor/Box2D/src/**.c",
        "vendor/Box2D/include/**.h"
    }

    includedirs
    {
        "vendor/Box2D/include",
        "vendor/Box2D/src"
    }

    filter "system:windows"
        systemversion "latest"

    filter "system:linux"
        cdialect "gnu11"   -- clock_gettime / CLOCK_MONOTONIC

    filter "configurations:Debug"
        runtime "Debug"
        symbols "on"

    filter "configurations:Release"
        runtime "Release"
        optimize "on"

    filter "configurations:Dist"
        runtime "Release"
        optimize "on"

-- Bullet3 Project (actually compiles Bullet2 - the stable version)
project "Bullet3"
    kind "StaticLib"
    language "C++"
    cppdialect "C++20"
    staticruntime "off"
    warnings "off"

    targetdir ("bin/" .. outputdir .. "/%{prj.name}")
    objdir ("bin-int/" .. outputdir .. "/%{prj.name}")

    files
    {
        "vendor/Bullet3/src/BulletCollision/**.cpp",
        "vendor/Bullet3/src/BulletCollision/**.h",
        "vendor/Bullet3/src/BulletDynamics/**.cpp",
        "vendor/Bullet3/src/BulletDynamics/**.h",
        "vendor/Bullet3/src/BulletSoftBody/**.cpp",
        "vendor/Bullet3/src/BulletSoftBody/**.h",
        "vendor/Bullet3/src/LinearMath/**.cpp",
        "vendor/Bullet3/src/LinearMath/**.h"
    }

    includedirs
    {
        "vendor/Bullet3/src"
    }

    defines
    {
        "_CRT_SECURE_NO_WARNINGS"
    }

    filter "system:windows"
        systemversion "latest"

    filter "configurations:Debug"
        runtime "Debug"
        symbols "on"

    filter "configurations:Release"
        runtime "Release"
        optimize "speed"

    filter "configurations:Dist"
        runtime "Release"
        optimize "speed"

if os.target() == "windows" then
-- Assimp: built with CMake into vendor/assimp/lib by scripts/setup/assimp.py (Setup.bat runs it too).
-- Building this project makes the libraries when they are missing; Rebuild makes them again
project "Assimp"
    kind "Makefile"

    targetdir ("bin/" .. outputdir .. "/%{prj.name}")
    objdir ("bin-int/" .. outputdir .. "/%{prj.name}")

    files
    {
        "vendor/assimp/include/assimp/*.h",
        "vendor/assimp/include/assimp/*.hpp",
    }

    buildcommands { "(py -3 \"%{wks.location}scripts/setup/assimp.py\" 2>nul || python \"%{wks.location}scripts/setup/assimp.py\")" }
    rebuildcommands { "(py -3 \"%{wks.location}scripts/setup/assimp.py\" --force 2>nul || python \"%{wks.location}scripts/setup/assimp.py\" --force)" }
    cleancommands { }
end

group ""

-- ============================================================================
-- SCRIPTING CORE
-- ============================================================================

project "Lunex-ScriptCore"
    location "Lunex-ScriptCore"
    kind "StaticLib"
    language "C++"
    cppdialect "C++20"
    staticruntime "off"

    targetdir ("bin/" .. outputdir .. "/%{prj.name}")
    objdir ("bin-int/" .. outputdir .. "/%{prj.name}")

    files
    {
        "%{prj.name}/src/**.h",
        "%{prj.name}/src/**.cpp"
    }

    includedirs
    {
        "%{prj.name}/src",
        "Lunex/src",
        "vendor/spdlog/include",
        "%{IncludeDir.entt}",
        "%{IncludeDir.glm}"
    }

    filter "system:windows"
        systemversion "latest"
        buildoptions { "/utf-8" }

    filter "configurations:Debug"
        runtime "Debug"
        symbols "on"

    filter "configurations:Release"
        runtime "Release"
        optimize "on"

    filter "configurations:Dist"
        runtime "Release"
        optimize "on"

-- ============================================================================
-- MAIN PROJECTS
-- ============================================================================

project "Lunex"
    location "Lunex"
    kind "StaticLib"
    language "C++"
    cppdialect "C++20"
    staticruntime "off"
    filter "system:windows"
        dependson { "Assimp" }
    filter {}

    targetdir ("bin/" .. outputdir .. "/%{prj.name}")
    objdir ("bin-int/" .. outputdir .. "/%{prj.name}")

    pchheader "stpch.h"
    pchsource "Lunex/src/stpch.cpp"

    files
    {
        "%{prj.name}/src/**.h",
        "%{prj.name}/src/**.cpp",
        "%{prj.name}/vendor/stb_image/**.h",
        "%{prj.name}/vendor/stb_image/**.cpp",
        "%{prj.name}/src/**.hpp",
        "%{prj.name}/src/**.c",
        "%{prj.name}/src/**.inl",
        "vendor/ImGuizmo/ImGuizmo.h",
        "vendor/ImGuizmo/ImGuizmo.cpp",
        "vendor/meshoptimizer/meshoptimizer.h",
        "vendor/meshoptimizer/allocator.cpp",
        "vendor/meshoptimizer/simplifier.cpp",
        "vendor/meshoptimizer/clusterizer.cpp",
        "vendor/meshoptimizer/partition.cpp",
        "vendor/meshoptimizer/spatialorder.cpp",
        "vendor/meshoptimizer/meshletutils.cpp",
        "vendor/meshoptimizer/indexgenerator.cpp",
        "vendor/meshoptimizer/vcacheoptimizer.cpp",
        "vendor/meshoptimizer/vfetchoptimizer.cpp",
        "%{prj.name}/assets/**.glsl",
        "%{prj.name}/assets/**.lunex",
        "%{prj.name}/assets/**.png"
    }

    defines
    {
        "_CRT_SECURE_NO_WARNINGS",
        "GLFW_INCLUDE_NONE",
        "YAML_CPP_STATIC_DEFINE"
    }

    includedirs
    {
        "%{prj.name}/src",
        "vendor/spdlog/include",
        "%{IncludeDir.Box2D}",
        "%{IncludeDir.Bullet3}",
        "%{IncludeDir.GLFW}",
        "%{IncludeDir.Glad}",
        "%{IncludeDir.ImGui}",
        "%{IncludeDir.glm}",
        "%{IncludeDir.stb_image}",
        "%{IncludeDir.entt}",
        "%{IncludeDir.yaml_cpp}",
        "%{IncludeDir.ImGuizmo}",
        "%{IncludeDir.meshoptimizer}",
        "%{IncludeDir.miniaudio}",
        "%{IncludeDir.Recast}",
        "%{IncludeDir.Detour}",
        "%{IncludeDir.DetourCrowd}",
        "%{IncludeDir.DetourTileCache}",
        "%{IncludeDir.ENet}",
        "Lunex-ScriptCore/src"
    }

    if WWISE_AVAILABLE then
        defines { "LNX_HAS_WWISE" }
        includedirs { WWISE_SDK .. "/include", WWISE_SDK .. "/samples/SoundEngine/Win32", WWISE_SDK .. "/samples/SoundEngine/Common" }
        files { WWISE_SDK .. "/samples/SoundEngine/Win32/*.cpp", WWISE_SDK .. "/samples/SoundEngine/Common/*.cpp" }
    end

    if DLSS_AVAILABLE then
        defines { "LNX_HAS_DLSS" }
        includedirs { DLSS_SDK_PATH .. "/include" }
    end

    if STREAMLINE_AVAILABLE then
        defines { "LNX_HAS_STREAMLINE" }
        includedirs { STREAMLINE_SDK_PATH .. "/include" }
    end

    links
    {
        "Box2D",
        "Recast",
        "ENet",
        "Bullet3",
        "GLFW",
        "Glad",
        "ImGui",
        "yaml-cpp",
        "Lunex-ScriptCore",
    }

    filter "system:windows"
        includedirs { "%{IncludeDir.Assimp}", "%{IncludeDir.VulkanSDK}" }
        links { "ws2_32.lib", "winmm.lib", "opengl32.lib", "%{Library.Vulkan}" }

    -- Linux: Vulkan, shaderc and SPIRV-Cross from the LunarG SDK (VULKAN_SDK), assimp from the system
    filter "system:linux"
        pic "On"
        includedirs { "%{VULKAN_SDK}/include" }
        removefiles { "Lunex/src/Platform/Windows/WindowsPlatformUtils.cpp" }

    filter {}

    filter "files:vendor/ImGuizmo/**.cpp"
        flags { "NoPCH" }
    
    filter "files:vendor/Bullet3/**.cpp"
        flags { "NoPCH" }

    filter "files:vendor/meshoptimizer/**.cpp"
        flags { "NoPCH" }

    if WWISE_AVAILABLE then
        filter { "files:" .. WWISE_SDK .. "/samples/**.cpp" }
            flags { "NoPCH" }
    end

    filter "files:%{prj.name}/src/Physics/**.cpp"
        flags { "NoPCH" }

    filter "system:windows"
        systemversion "latest"
        buildoptions { "/utf-8" }

    filter "configurations:Debug"
        defines { "LN_DEBUG" }
        runtime "Debug"
        symbols "on"

    filter { "system:windows", "configurations:Debug" }
        buildoptions { "/bigobj" }
        buildoptions { "/bigobj" }   -- without optimization the serializers pass the sections an object file holds
        libdirs { "$(SolutionDir)vendor/assimp/lib/Debug" }
        links
        {
            "%{Library.ShaderC_Debug}",
            "%{Library.SPIRV_Cross_Debug}",
            "%{Library.SPIRV_Cross_GLSL_Debug}",
            "%{Library.Assimp_Debug_Name}"
        }
        if DLSS_AVAILABLE then
            links { "$(SolutionDir)vendor/DLSS/lib/nvsdk_ngx_d_dbg.lib" }
        end
        postbuildcommands
        {
            "{COPY} $(SolutionDir)vendor/assimp/lib/Debug/assimp-vc143-mtd.dll %{cfg.targetdir}"
        }

    filter "configurations:Release"
        defines { "LN_RELEASE" }
        runtime "Release"
        optimize "on"

    filter { "system:windows", "configurations:Release" }
        libdirs { "$(SolutionDir)vendor/assimp/lib/Release" }
        links
        {
            "%{Library.ShaderC_Release}",
            "%{Library.SPIRV_Cross_Release}",
            "%{Library.SPIRV_Cross_GLSL_Release}",
            "%{Library.Assimp_Release_Name}"
        }
        if DLSS_AVAILABLE then
            links { "$(SolutionDir)vendor/DLSS/lib/nvsdk_ngx_d.lib" }
        end
        postbuildcommands
        {
            "{COPY} $(SolutionDir)vendor/assimp/lib/Release/assimp-vc143-mt.dll %{cfg.targetdir}"
        }

    filter "configurations:Dist"
        defines { "LN_DIST" }
        runtime "Release"
        optimize "on"

    filter { "system:windows", "configurations:Dist" }
        libdirs { "$(SolutionDir)vendor/assimp/lib/Release" }
        links
        {
            "%{Library.ShaderC_Release}",
            "%{Library.SPIRV_Cross_Release}",
            "%{Library.SPIRV_Cross_GLSL_Release}",
            "%{Library.Assimp_Release_Name}"
        }
        if DLSS_AVAILABLE then
            links { "$(SolutionDir)vendor/DLSS/lib/nvsdk_ngx_d.lib" }
        end
        postbuildcommands
        {
            "{COPY} $(SolutionDir)vendor/assimp/lib/Release/assimp-vc143-mt.dll %{cfg.targetdir}"
        }

project "Sandbox"
    location "Sandbox"
    kind "ConsoleApp"
    language "C++"
    cppdialect "C++20"
    staticruntime "off"

    targetdir ("bin/" .. outputdir .. "/%{prj.name}")
    objdir ("bin-int/" .. outputdir .. "/%{prj.name}")
    debugdir ("$(SolutionDir)")  -- ← CAMBIADO

    files
    {
        "%{prj.name}/src/**.h",
        "%{prj.name}/src/**.cpp"
    }

    includedirs
    {
        "vendor/spdlog/include",
        "Lunex/src",
        "Lunex/src/Core",
        "vendor/ImGuiLib",
        "%{IncludeDir.glm}",
        "%{IncludeDir.entt}",
        "%{IncludeDir.yaml_cpp}",
        "%{IncludeDir.ImGuizmo}",
        "%{IncludeDir.Assimp}",
        "%{IncludeDir.Box2D}",
        "%{IncludeDir.Bullet3}"
    }

    defines
    {
        "YAML_CPP_STATIC_DEFINE"
    }

    links
    {
        "Lunex"
    }

    CopyDLSSRuntime()

    filter "system:windows"
        systemversion "latest"
        buildoptions { "/utf-8" }

    filter "configurations:Debug"
        defines { "LN_DEBUG" }
        runtime "Debug"
        symbols "on"

    filter { "system:windows", "configurations:Debug" }
        postbuildcommands
        {
            "{COPY} \"$(SolutionDir)vendor/assimp/lib/Debug/assimp-vc143-mtd.dll\" \"%{cfg.targetdir}\""
        }

    filter "configurations:Release"
        defines { "LN_RELEASE" }
        runtime "Release"
        optimize "on"

    filter { "system:windows", "configurations:Release" }
        postbuildcommands
        {
            "{COPY} \"$(SolutionDir)vendor/assimp/lib/Release/assimp-vc143-mt.dll\" \"%{cfg.targetdir}\""
        }

    filter "configurations:Dist"
        defines { "LN_DIST" }
        runtime "Release"
        optimize "on"

    filter { "system:windows", "configurations:Dist" }
        postbuildcommands
        {
            "{COPY} \"$(SolutionDir)vendor/assimp/lib/Release/assimp-vc143-mt.dll\" \"%{cfg.targetdir}\""
        }

-- The program of a compiled game: Compile Project (editor) copies it as <Game>.exe next to <Game>.lnxpak
-- Tests of the engine that need no window and no GPU: the sources they test are compiled in, with
-- a small stpch.h (Lunex-Tests/stub). Lunex-Tests [filter...] runs them; CI runs it on every push.
project "Lunex-Tests"
    location "Lunex-Tests"
    kind "ConsoleApp"
    language "C++"
    cppdialect "C++20"
    staticruntime "off"

    targetdir ("bin/" .. outputdir .. "/%{prj.name}")
    objdir ("bin-int/" .. outputdir .. "/%{prj.name}")

    files
    {
        "%{prj.name}/src/**.h",
        "%{prj.name}/src/**.cpp",
        -- What the suites test
        "Lunex/src/Interface/UILayout.cpp", "Lunex/src/Interface/UIText.cpp", "Lunex/src/Interface/UITween.cpp",
        "Lunex/src/Animation/Curves/Expression.cpp", "Lunex/src/Animation/Curves/FCurve.cpp",
        "Lunex/src/Animation/Skin/DualQuat.cpp", "Lunex/src/Animation/Skin/SkinWeights.cpp", "Lunex/src/Animation/Skin/VertexGroups.cpp", "Lunex/src/Animation/Skin/AutoWeights.cpp",
        "Lunex/src/Animation/Rig/BoneNames.cpp", "Lunex/src/Animation/Rig/Metarig.cpp", "Lunex/src/Animation/Rig/RigMath.cpp", "Lunex/src/Animation/Rig/IKSolver.cpp", "Lunex/src/Animation/Retarget/Humanoid.cpp",
        "Lunex/src/Animation/Nla/Nla.cpp",
        "Lunex/src/Animation/Graph/AnimGraph.cpp", "Lunex/src/Animation/Graph/AnimNodes.cpp", "Lunex/src/Animation/Graph/AnimGraphInstance.cpp",
        "Lunex/src/Graph/NodeGraph.cpp",
        "Lunex/src/Resources/Animation/Animation.cpp",
        "Lunex/src/Resources/Mesh/ModelCache.cpp", "Lunex/src/Resources/Mesh/ModelFiles.cpp", "Lunex/src/Resources/Mesh/TextureReference.cpp",
        "Lunex/src/Network/NetTransport.cpp",
        "Lunex/src/Network/NetState.cpp",
        "Lunex/src/Scripting/Runtime/GameWindow.cpp", "Lunex/src/Scripting/Runtime/GameOptionsFile.cpp",
        "Lunex/src/Scripting/Bindings/ScriptWarningLog.cpp",
        "Lunex/src/Math/Math.cpp", "Lunex/src/Math/Spline.cpp", "Lunex/src/Gameplay/RouteFollower.cpp", "Lunex/src/Gameplay/Footsteps.cpp", "Lunex/src/Renderer/Quality.cpp", "Lunex/src/Assets/Data/DataTableAsset.cpp",
        "Lunex/src/Scene/EntityClipboardData.cpp", "Lunex/src/Assets/Core/AssetIdentity.cpp", "Lunex/src/Core/UUID.cpp",
        "Lunex/src/Scripting/ScriptDependencies.cpp", "Lunex/src/Scripting/ScriptReload.cpp",
        "Lunex/src/Asset/PrefabMerge.cpp",
        "Lunex/src/Physics/CustomMotionState.cpp", "Lunex/src/Physics/PhysicsWorld.cpp", "Lunex/src/Physics/BodyHold.cpp", "Lunex/src/Physics/Debug/PhysicsDebugDrawer.cpp",
        "Lunex/src/Physics/Components/ColliderComponent.cpp", "Lunex/src/Physics/Components/RigidBodyComponent.cpp",
        "Lunex/src/Core/JobSystem/JobSystem.cpp", "Lunex/src/Core/JobSystem/JobCounter.cpp", "Lunex/src/Navigation/NavMesh.cpp",
        "Lunex/src/Renderer/Vulkan/PathTracer/Lights/LightLists.cpp", "Lunex/src/Renderer/Vulkan/GpuVertex.cpp",
        "Lunex/src/Renderer/Gas/GasSolids.cpp", "Lunex/src/Scene/Components/GasComponents.cpp",
        "Lunex/src/Renderer/PostProcess/EyeAdaptation.cpp", "Lunex/src/Renderer/PostProcess/PostProcessZones.cpp", "Lunex/src/Renderer/PostProcess/ColorGrade.cpp", "Lunex/src/Renderer/Sky/DaySky.cpp", "Lunex/src/Renderer/Sky/Lightning.cpp", "Lunex/src/Renderer/Sky/CloudWeather.cpp",
        "Lunex/src/Renderer/Textures/TexturePlan.cpp", "Lunex/src/Renderer/Textures/TextureDiskCache.cpp", "Lunex/src/Renderer/Textures/BlockCompression.cpp", "Lunex/src/Renderer/Lod/MeshLods.cpp", "Lunex/src/Renderer/Lod/MeshClusters.cpp", "Lunex/src/Renderer/Lod/MeshVoxels.cpp", "vendor/meshoptimizer/allocator.cpp", "vendor/meshoptimizer/simplifier.cpp",
        "vendor/meshoptimizer/clusterizer.cpp", "vendor/meshoptimizer/partition.cpp", "vendor/meshoptimizer/spatialorder.cpp", "vendor/meshoptimizer/meshletutils.cpp", "vendor/meshoptimizer/indexgenerator.cpp",
        "vendor/meshoptimizer/vcacheoptimizer.cpp", "vendor/meshoptimizer/vfetchoptimizer.cpp", "Lunex/src/Resources/Mesh/VertexWeld.cpp",
        "Lunex/src/Geometry/Data/Attribute.cpp", "Lunex/src/Geometry/Data/GeoMesh.cpp", "Lunex/src/Geometry/Data/GeometrySet.cpp", "Lunex/src/Geometry/Data/ParticleEmitter.cpp", "Lunex/src/Geometry/Data/MeshSearch.cpp", "Lunex/src/Geometry/Conversion/ModelNormals.cpp",
        "Lunex/src/Geometry/Fields/Field.cpp", "Lunex/src/Geometry/Operations/CurveOperations.cpp", "Lunex/src/Geometry/Operations/MeshDecimate.cpp", "Lunex/src/Geometry/Operations/MeshFracture.cpp", "Lunex/src/Physics/Destruction/PieceGraph.cpp", "Lunex/src/Physics/SoftBody/SoftLattice.cpp", "Lunex/src/Physics/SoftBody/SoftBodySolver.cpp", "Lunex/src/Terrain/WaterBed.cpp", "Lunex/src/Renderer/Style/ShaderCode.cpp", "Lunex/src/Terrain/Heightfield.cpp", "Lunex/src/Terrain/HeightfieldCodec.cpp", "Lunex/src/Terrain/TerrainMask.cpp", "Lunex/src/Terrain/TerrainLayers.cpp", "Lunex/src/Terrain/TerrainEdit.cpp", "Lunex/src/Physics/TerrainShape.cpp", "Lunex/src/Terrain/Brushes/TerrainBrushes.cpp", "Lunex/src/Terrain/Brushes/ShapeBrushes.cpp", "Lunex/src/Terrain/Brushes/SculptBrushes.cpp", "Lunex/src/Terrain/Brushes/ErosionBrushes.cpp", "Lunex/src/Terrain/Brushes/SculptStroke.cpp", "Lunex/src/Physics/Water/WaterShape.cpp", "Lunex/src/Physics/Water/WaterField.cpp", "Lunex/src/Physics/Water/SpillShape.cpp", "Lunex/src/Physics/Cable/CableRope.cpp", "Lunex/src/Audio/SynthSounds.cpp", "Lunex/src/Physics/Fields/ForceField.cpp", "Lunex/src/Physics/Loose/LooseField.cpp", "Lunex/src/Physics/Loose/LooseGrains.cpp", "Lunex/src/Physics/Loose/LooseMesh.cpp", "Lunex/src/Geometry/Operations/MeshOperations.cpp",
        "Lunex/src/Nature/Params.cpp", "Lunex/src/Nature/Scan.cpp", "Lunex/src/Nature/Recipe.cpp", "Lunex/src/Nature/Presets.cpp", "Lunex/src/Nature/Builder.cpp", "Lunex/src/Nature/Parts/Stem.cpp", "Lunex/src/Nature/Parts/Leaf.cpp", "Lunex/src/Nature/Parts/Far.cpp",
        "Lunex/src/Nature/Parts/Body.cpp", "Lunex/src/Nature/Parts/Rock.cpp", "Lunex/src/Nature/Parts/Crystal.cpp", "Lunex/src/Nature/Parts/Lichen.cpp", "Lunex/src/Nature/Parts/Placed.cpp", "Lunex/src/Nature/ScanMaker.cpp", "Lunex/src/Nature/Hair.cpp", "Lunex/src/Nature/HairGuides.cpp", "Lunex/src/Nature/HairWeave.cpp", "Lunex/src/Nature/HairFit.cpp", "Lunex/src/Nature/HairPresets.cpp", "Lunex/src/Nature/HairChains.cpp",
        "Lunex/src/Geometry/Operations/MeshPrimitives.cpp", "Lunex/src/Geometry/Operations/ParticleOperations.cpp", "Lunex/src/Geometry/Nodes/AttributeNodes.cpp", "Lunex/src/Geometry/Nodes/CurveNodes.cpp",
        "Lunex/src/Geometry/Nodes/GeometryOperationNodes.cpp", "Lunex/src/Geometry/Nodes/InputNodes.cpp", "Lunex/src/Geometry/Nodes/MeshOperationNodes.cpp", "Lunex/src/Geometry/Nodes/MeshPrimitiveNodes.cpp",
        "Lunex/src/Geometry/Nodes/NodeDefinitions.cpp", "Lunex/src/Geometry/Nodes/ParticleNodes.cpp", "Lunex/src/Geometry/Nodes/SurroundingNodes.cpp", "Lunex/src/Geometry/Nodes/PointInstanceNodes.cpp", "Lunex/src/Geometry/Nodes/TextureNodes.cpp",
        "Lunex/src/Geometry/Nodes/UtilityNodes.cpp", "Lunex/src/Geometry/Evaluation/GeometryEvaluator.cpp", "Lunex/src/Geometry/Asset/ParticleEffectGraphs.cpp", "Lunex/src/Geometry/Asset/CurveGraphs.cpp",
        "Lunex/src/Audio/SoundGraph.cpp", "Lunex/src/Audio/SoundNodes.cpp", "Lunex/src/Audio/SoundTemplates.cpp", "Lunex/src/Audio/Loudness.cpp",
        "Lunex/src/Graph/MathOperations.cpp", "Lunex/src/Graph/Procedural.cpp", "Lunex/src/Graph/RampCurve.cpp", "Lunex/src/Simulation/SimShapes.cpp", "Lunex/src/Simulation/SimGraph.cpp", "Lunex/src/Simulation/SimNodes.cpp", "Lunex/src/Simulation/SimPresets.cpp",
        "Lunex/src/Plugins/PluginPackage.cpp", "Lunex/src/Plugins/PluginDescriptor.cpp",
        "Lunex/src/Project/Export/AssetPack.cpp", "Lunex/src/Project/GitRepository.cpp", "Lunex/src/Core/Platform.cpp", "Lunex-Editor/src/Viewport/ScatterPalette.cpp", "Lunex-Editor/src/Editor/Scene/DocumentRecovery.cpp"
    }

    -- The stub first: its stpch.h, Core/Core.h and Log/Log.h stand in for the engine's
    includedirs { "%{prj.name}/stub", "Lunex/src", "%{IncludeDir.glm}", "%{IncludeDir.yaml_cpp}", "%{IncludeDir.ENet}", "%{IncludeDir.Bullet3}", "%{IncludeDir.entt}",
        "%{IncludeDir.Recast}", "%{IncludeDir.Detour}", "%{IncludeDir.meshoptimizer}", "%{IncludeDir.stb_image}" }

    defines { "GLM_ENABLE_EXPERIMENTAL", "YAML_CPP_STATIC_DEFINE" }

    links { "yaml-cpp", "ENet", "Bullet3", "Recast" }

    filter "toolset:msc*"
        buildoptions { "/utf-8", "/fp:precise" }

    filter "system:windows"
        systemversion "latest"
        defines { "NOMINMAX", "_CRT_SECURE_NO_WARNINGS" }
        links { "ws2_32", "winmm" }

    filter "system:linux"
        links { "pthread" }

    filter "configurations:Debug"
        runtime "Debug"
        symbols "on"

    filter "configurations:Release"
        runtime "Release"
        optimize "on"

    filter "configurations:Dist"
        runtime "Release"
        optimize "on"

-- The master server of multiplayer: the list of public games and the go-between to join one
-- behind a router (Lunex/src/Network/NetRawProtocol.h). A small console program, no engine.
project "Lunex-MasterServer"
    location "Lunex-MasterServer"
    kind "ConsoleApp"
    language "C++"
    cppdialect "C++20"
    staticruntime "off"

    targetdir ("bin/" .. outputdir .. "/%{prj.name}")
    objdir ("bin-int/" .. outputdir .. "/%{prj.name}")

    files { "%{prj.name}/src/**.cpp", "Lunex/src/Network/NetBuffer.h", "Lunex/src/Network/NetRawProtocol.h" }

    includedirs { "Lunex/src", "%{IncludeDir.glm}", "%{IncludeDir.ENet}" }

    links { "ENet" }

    filter "toolset:msc*"
        buildoptions { "/utf-8" }
    filter {}

    filter "system:windows"
        systemversion "latest"
        links { "ws2_32", "winmm" }

    filter "configurations:Debug"
        runtime "Debug"
        symbols "on"

    filter "configurations:Release"
        runtime "Release"
        optimize "on"

    filter "configurations:Dist"
        runtime "Release"
        optimize "on"

project "Lunex-Runtime"
    location "Lunex-Runtime"
    kind "WindowedApp"
    language "C++"
    cppdialect "C++20"
    staticruntime "off"

    targetdir ("bin/" .. outputdir .. "/%{prj.name}")
    objdir ("bin-int/" .. outputdir .. "/%{prj.name}")
    debugdir ("$(SolutionDir)/Lunex-Editor")
    -- Without a pack: Lunex-Runtime --project <project.lunex> from the engine assets folder
    debugargs { "--project", "path/to/project.lunex" }

    files
    {
        "%{prj.name}/src/**.h",
        "%{prj.name}/src/**.cpp"
    }

    includedirs
    {
        "vendor/spdlog/include",
        "Lunex-Runtime/src",
        "Lunex/src",
        "Lunex/src/Core",
        "%{IncludeDir.ImGui}",
        "%{IncludeDir.GLFW}",
        "%{IncludeDir.glm}",
        "%{IncludeDir.entt}",
        "%{IncludeDir.yaml_cpp}",
        "%{IncludeDir.stb_image}",
        "%{IncludeDir.Bullet3}"
    }

    defines
    {
        "YAML_CPP_STATIC_DEFINE",
        "GLFW_INCLUDE_NONE"
    }

    links
    {
        "Lunex"
    }

    filter "toolset:msc*"
        buildoptions { "/utf-8" }
    filter {}

    CopyDLSSRuntime()

    filter "system:windows"
        systemversion "latest"
        entrypoint "mainCRTStartup"

    -- Everything the engine library uses, in one group so the order does not matter
    filter "system:linux"
        linkgroups "On"
        libdirs { "%{VULKAN_SDK}/lib" }
        links
        {
            "Lunex-ScriptCore", "Box2D", "Recast", "ENet", "Bullet3", "GLFW", "Glad", "ImGui", "yaml-cpp",
            "vulkan", "shaderc_combined", "spirv-cross-glsl", "spirv-cross-core", "assimp",
            "GL", "X11", "dl", "pthread"
        }

    filter "configurations:Debug"
        kind "ConsoleApp"   -- the log in a console while developing
        defines { "LN_DEBUG" }
        runtime "Debug"
        symbols "on"

    filter { "system:windows", "configurations:Debug" }
        postbuildcommands
        {
            "{COPY} \"$(SolutionDir)vendor/assimp/lib/Debug/assimp-vc143-mtd.dll\" \"%{cfg.targetdir}\""
        }

    filter "configurations:Release"
        defines { "LN_RELEASE" }
        runtime "Release"
        optimize "on"

    filter { "system:windows", "configurations:Release" }
        postbuildcommands
        {
            "{COPY} \"$(SolutionDir)vendor/assimp/lib/Release/assimp-vc143-mt.dll\" \"%{cfg.targetdir}\""
        }

    filter "configurations:Dist"
        defines { "LN_DIST" }
        runtime "Release"
        optimize "on"

    filter { "system:windows", "configurations:Dist" }
        postbuildcommands
        {
            "{COPY} \"$(SolutionDir)vendor/assimp/lib/Release/assimp-vc143-mt.dll\" \"%{cfg.targetdir}\""
        }

    filter {}

project "Lunex-Editor"
    location "Lunex-Editor"
    kind "ConsoleApp"
    language "C++"
    cppdialect "C++20"
    staticruntime "off"
    dependson { "Lunex-Runtime" }   -- Compile Project copies it into the game
        
    targetdir ("bin/" .. outputdir .. "/%{prj.name}")
    objdir ("bin-int/" .. outputdir .. "/%{prj.name}")
    debugdir ("$(SolutionDir)/Lunex-Editor")  -- ← CAMBIADO de "%{cfg.targetdir}"
        
    files
    {
        "%{prj.name}/src/**.h",
        "%{prj.name}/src/**.cpp",
        "%{prj.name}/vendor/stb_image/**.h",
        "%{prj.name}/vendor/stb_image/**.cpp",
        "%{prj.name}/src/**.hpp",
        "%{prj.name}/src/**.c",
        "%{prj.name}/src/**.inl",
        "vendor/ImGuizmo/ImGuizmo.h",
        "vendor/ImGuizmo/ImGuizmo.cpp",
        "%{prj.name}/assets/**.glsl",
        "%{prj.name}/assets/**.lunex",
        "%{prj.name}/assets/**.png",
    }

    includedirs
    {
        "vendor/spdlog/include",
        "Lunex-Editor/src",
        "Lunex/src",
        "Lunex/src/Core",
        "vendor/ImGuiLib",
        "%{IncludeDir.glm}",
        "%{IncludeDir.entt}",
        "%{IncludeDir.Assimp}",
        "%{IncludeDir.ImGuizmo}",
        "%{IncludeDir.Bullet3}",
        "%{IncludeDir.NodeEditor}"
    }

    defines
    {
        "YAML_CPP_STATIC_DEFINE"
    }

    links
    {
        "Lunex"
    }

    filter "toolset:msc*"
        buildoptions { "/utf-8" }
    filter {}

    CopyDLSSRuntime()

    filter "system:windows"
        systemversion "latest"

    filter "configurations:Debug"
        defines { "LN_DEBUG" }
        runtime "Debug"
        symbols "on"

    filter { "system:windows", "configurations:Debug" }
        postbuildcommands
        {
            "{COPY} \"$(SolutionDir)vendor/assimp/lib/Debug/assimp-vc143-mtd.dll\" \"%{cfg.targetdir}\"",
            -- ✅ AÑADE ESTOS COMANDOS para copiar assets
            "{MKDIR} \"%{cfg.targetdir}/assets\"",
            "{COPYDIR} \"$(SolutionDir)Lunex-Editor/assets\" \"%{cfg.targetdir}/assets\""
        }

    filter "configurations:Release"
        defines { "LN_RELEASE" }
        runtime "Release"
        optimize "on"

    filter { "system:windows", "configurations:Release" }
        postbuildcommands
        {
            "{COPY} \"$(SolutionDir)vendor/assimp/lib/Release/assimp-vc143-mt.dll\" \"%{cfg.targetdir}\"",
            -- ✅ AÑADE ESTOS COMANDOS
            "{MKDIR} \"%{cfg.targetdir}/assets\"",
            "{COPYDIR} \"$(SolutionDir)Lunex-Editor/assets\" \"%{cfg.targetdir}/assets\""
        }

    filter "configurations:Dist"
        defines { "LN_DIST" }
        runtime "Release"
        optimize "on"

    filter { "system:windows", "configurations:Dist" }
        postbuildcommands
        {
            "{COPY} \"$(SolutionDir)vendor/assimp/lib/Release/assimp-vc143-mt.dll\" \"%{cfg.targetdir}\"",
            -- ✅ AÑADE ESTOS COMANDOS
            "{MKDIR} \"%{cfg.targetdir}/assets\"",
            "{COPYDIR} \"$(SolutionDir)Lunex-Editor/assets\" \"%{cfg.targetdir}/assets\""
        }
