#include "stpch.h"
#include "AssetFileTypes.h"

#include "Audio/AudioAsset.h"

#include <algorithm>
#include <cctype>

namespace Lunex::AssetFileTypes {

	std::string Extension(const std::filesystem::path& path) {
		std::string ext = path.extension().string();
		std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return ext;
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

	std::string TypeLabel(const std::filesystem::path& path) {
		if (std::filesystem::is_directory(path)) return "FOLDER";

		const std::string ext = Extension(path);
		if (ext == ".lumat") return "MATERIAL";
		if (ext == ".lumesh") return "MESH";
		if (ext == ".luprefab") return "PREFAB";
		if (ext == ".lunex") return "SCENE";
		if (ext == ".luanim") return "ANIMATION";
		if (ext == ".luskel") return "SKELETON";
		if (ext == ".lublueprint") return "BLUEPRINT";
		if (ext == ".luparticle") return "PARTICLES";
		if (IsHDR(ext) || ext == ".exr") return "HDRI";
		if (IsImage(ext)) return "TEXTURE";
		if (ext == ".glsl" || ext == ".shader") return "SHADER";
		if (ext == ".luaudio" || AudioAsset::IsAudioFile(ext)) return "AUDIO";
		if (ext == ".cpp" || ext == ".h" || ext == ".cs") return "SCRIPT";
		return "FILE";
	}

	std::string DisplayName(const std::filesystem::path& path) {
		const std::string ext = Extension(path);
		if (ext == ".lumat" || ext == ".lumesh" || ext == ".luprefab" || ext == ".luaudio")
			return path.stem().string();
		return path.filename().string();
	}

}
