#include "stpch.h"
#include "ImageIcon.h"

#include "Renderer/Texture.h"

namespace Lunex::UI {

	Ref<Texture2D> LoadImageIcon(const std::filesystem::path& path) {
		const std::filesystem::path file = std::filesystem::path("Resources/Icons") / path;
		Ref<Texture2D> icon = Texture2D::Create(file.string());
		if (!icon || !icon->IsLoaded()) {
			LNX_LOG_WARN("Icon {0} not found: using the fallback drawing", file.string());
			return nullptr;
		}
		return icon;
	}

}
