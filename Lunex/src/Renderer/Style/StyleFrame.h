#pragma once

/**
 * @file StyleFrame.h
 * @brief The shaders of the user that a scene is drawn with this frame, with their values as the GPU reads them. Every
 * renderer asks for it (StyleOf) and draws with it.
 */

#include "Core/Core.h"
#include "Renderer/Style/ShaderCode.h"
#include "Renderer/Style/ShaderUse.h"

#include <array>
#include <memory>
#include <vector>

namespace Lunex {

	class Scene;
	class Texture2D;

	// The camera, for the shaders (assets/shaders/shared/style)
	struct StyleView {
		glm::mat4 View{ 1.0f }, ViewProjection{ 1.0f };
		glm::vec3 Camera{ 0.0f };
		glm::vec2 Size{ 1.0f };      // of the image that is shown
		float PixelScale = 1.0f;     // pixels of it for each one that is drawn (upscaling)
		bool Normals = true;         // there is an image of them
	};

	struct StyleStage {
		static constexpr int kValues = 64;
		std::shared_ptr<const ShaderCode> Code;      // null: none
		std::array<glm::vec4, kValues> Values{};     // LnxValues[]
		std::array<Ref<Texture2D>, ShaderCode::kMaxTextures> Textures;

		void Look(const StyleView& view);            // fills those of the engine
	};

	struct StyleFrame {
		static constexpr size_t kMaxEffects = 8;
		StyleStage Lighting;
		std::vector<StyleStage> Effects;             // in their order

		bool Has(bool hdr) const;                    // effects before (hdr) or after tone mapping
		void Look(const StyleView& view);
	};

	StyleFrame StyleOf(Scene& scene);

	// What a use of a shader gives the GPU; Code is null when it is off, has no file or never worked
	StyleStage StageOf(const ShaderUse& use, ShaderKind kind);

}
