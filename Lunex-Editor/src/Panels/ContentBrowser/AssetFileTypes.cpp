#include "stpch.h"
#include "AssetFileTypes.h"

#include "Audio/AudioAsset.h"

#include <algorithm>
#include <cctype>
#include <initializer_list>

namespace Lunex::AssetFileTypes {

	namespace {
		using UI::Color;
		using UI::Icon;

		struct Row {
			AssetType Type;
			std::initializer_list<const char*> Extensions;
		};

		// One hue per type
		const Row kTypes[] = {
			{ { "SCENE",     Icon::AssetScene,        Color(0.95f, 0.82f, 0.28f) }, { ".lunex" } },
			{ { "MATERIAL",  Icon::AssetMaterial,     Color(0.95f, 0.58f, 0.20f) }, { ".lumat" } },
			{ { "MESH",      Icon::EntityMesh,        Color(0.30f, 0.78f, 0.40f) }, { ".lumesh", ".obj", ".fbx", ".gltf", ".glb", ".dae" } },
			{ { "PREFAB",    Icon::AssetPrefab,       Color(0.25f, 0.74f, 0.92f) }, { ".luprefab" } },
			{ { "ANIMATION", Icon::AssetAnimation,    Color(0.16f, 0.72f, 0.64f) }, { ".luanim" } },
			{ { "ACTION",    Icon::AssetAnimation,    Color(0.20f, 0.60f, 0.86f) }, { ".luaction" } },
			{ { "RIG",       Icon::EntitySkinnedMesh, Color(0.86f, 0.52f, 0.22f) }, { ".lurig" } },
			{ { "ANIM GRAPH", Icon::AssetBlueprint,   Color(0.30f, 0.78f, 0.56f) }, { ".luanimgraph" } },
			{ { "SKELETON",  Icon::EntitySkinnedMesh, Color(0.58f, 0.36f, 0.88f) }, { ".luskel" } },
			{ { "BLUEPRINT", Icon::AssetBlueprint,    Color(0.22f, 0.40f, 0.76f) }, { ".lublueprint" } },
			{ { "BEHAVIOR",  Icon::AssetBlueprint,    Color(0.72f, 0.44f, 0.86f) }, { ".lubehavior" } },
			{ { "DATA",      Icon::File,              Color(0.40f, 0.72f, 0.78f) }, { ".ludata" } },
			{ { "SEQUENCE",  Icon::AssetAnimation,    Color(0.95f, 0.62f, 0.26f) }, { ".lusequence" } },
			{ { "NAV MESH",  Icon::EntityMesh,        Color(0.20f, 0.80f, 0.45f) }, { ".lunav" } },
			{ { "GEOMETRY",  Icon::EntityMesh,        Color(0.00f, 0.62f, 0.50f) }, { ".lugeo" } },
			{ { "NATURE",    Icon::Child,             Color(0.36f, 0.72f, 0.28f) }, { ".lunature" } },
			{ { "HAIR",      Icon::Wind,              Color(0.78f, 0.52f, 0.30f) }, { ".luhair" } },
			{ { "SIMULATION", Icon::Burst,            Color(0.96f, 0.46f, 0.18f) }, { ".lusim" } },
			{ { "PARTICLES", Icon::EntityParticles,   Color(0.76f, 0.34f, 0.80f) }, { ".luparticle" } },
			{ { "HDRI",      Icon::EntityEnvironment, Color(0.30f, 0.36f, 0.80f) }, { ".hdr", ".hdri", ".exr" } },
			{ { "TEXTURE",   Icon::AssetImage,        Color(0.92f, 0.42f, 0.36f) }, { ".png", ".jpg", ".jpeg", ".bmp", ".tga", ".ktx", ".ktx2" } },
			{ { "SHADER",    Icon::AssetShader,       Color(0.60f, 0.56f, 0.92f) }, { ".lushader", ".glsl", ".shader", ".vert", ".frag", ".comp", ".rgen", ".rchit", ".rmiss" } },
			{ { "AUDIO",     Icon::AssetAudio,        Color(0.88f, 0.36f, 0.62f) }, { ".luaudio" } },
			{ { "MUSIC",     Icon::AssetAudio,        Color(0.98f, 0.58f, 0.36f) }, { ".lumusic" } },
			{ { "SCRIPT",    Icon::AssetScript,       Color(0.26f, 0.52f, 0.90f) }, { ".cpp", ".h", ".hpp", ".c", ".cs" } },
			{ { "FONT",      Icon::AssetFont,         Color(0.85f, 0.85f, 0.88f) }, { ".ttf", ".otf" } },
		};
		const AssetType kFolder = { "FOLDER", Icon::Folder, Color(0.86f, 0.66f, 0.30f) };
		const AssetType kFile = { "FILE", Icon::File, Color(0.50f, 0.50f, 0.55f) };

		// Words in a folder name -> the file type whose emblem and color it takes
		struct FolderWords {
			std::initializer_list<const char*> Words;
			const char* Extension;
		};
		const FolderWords kFolderKinds[] = {
			{ { "texture", "image", "sprite", "icon", "picture" }, ".png" },
			{ { "material" }, ".lumat" },
			{ { "scene", "level" }, ".lunex" },
			{ { "script", "code", "source" }, ".cpp" },
			{ { "audio", "sound", "music", "sfx" }, ".luaudio" },
			{ { "model", "mesh", "geometry" }, ".lumesh" },
			{ { "prefab" }, ".luprefab" },
			{ { "shader" }, ".glsl" },
			{ { "font" }, ".ttf" },
			{ { "anim" }, ".luanim" },
			{ { "blueprint" }, ".lublueprint" },
			{ { "behavior", "behaviour" }, ".lubehavior" },
			{ { "cinematic", "sequence", "cutscene" }, ".lusequence" },
			{ { "data", "table" }, ".ludata" },
			{ { "geometrynodes", "procedural" }, ".lugeo" },
			{ { "nature", "plant", "tree", "rock", "vegetation", "foliage" }, ".lunature" },
			{ { "hair", "groom", "beard", "fur" }, ".luhair" },
			{ { "simulation", "smoke", "fire", "explosion" }, ".lusim" },
			{ { "particle", "vfx", "effect" }, ".luparticle" },
			{ { "hdri", "skybox", "environment", "sky" }, ".hdr" },
		};
	}

	std::string Extension(const std::filesystem::path& path) {
		std::string ext = path.extension().string();
		std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return ext;
	}

	const AssetType& FolderType() { return kFolder; }

	const AssetType& FolderTypeOf(const std::filesystem::path& folder) {
		std::string name = folder.filename().string();
		std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		for (const FolderWords& kind : kFolderKinds)
			for (const char* word : kind.Words)
				if (name.find(word) != std::string::npos)
					for (const Row& row : kTypes)
						for (const char* e : row.Extensions)
							if (std::string(e) == kind.Extension) return row.Type;
		return kFolder;
	}

	const AssetType& TypeOf(const std::filesystem::path& path) {
		std::error_code error;
		if (std::filesystem::is_directory(path, error)) return kFolder;
		const std::string ext = Extension(path);
		for (const Row& row : kTypes)
			for (const char* e : row.Extensions)
				if (ext == e) return row.Type;
		if (AudioAsset::IsAudioFile(ext))
			for (const Row& row : kTypes)
				if (row.Type.Icon == Icon::AssetAudio) return row.Type;
		return kFile;
	}

	bool IsImage(const std::string& ext) {
		return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" || ext == ".tga";
	}

	bool IsHDR(const std::string& ext) {
		return ext == ".hdr" || ext == ".hdri";
	}

	bool IsSourceCode(const std::string& ext) {
		return ext == ".cpp" || ext == ".h" || ext == ".hpp" || ext == ".c";
	}

	std::string DisplayName(const std::filesystem::path& path) {
		const std::string ext = Extension(path);
		if (ext == ".lumat" || ext == ".lumesh" || ext == ".luprefab" || ext == ".luaudio" || ext == ".lumusic" || ext == ".lushader")
			return path.stem().string();
		return path.filename().string();
	}

}
