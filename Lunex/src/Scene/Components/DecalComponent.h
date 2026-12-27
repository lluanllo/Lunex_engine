#pragma once

/**
 * @file DecalComponent.h
 * @brief A material painted over what is already there: a crack, a stain, a bullet hole, a sign. The entity is the box it
 * is projected in: down its up axis, as wide and long as its scale in X and Z, and as deep as its scale in Y.
 */

#include "Core/Core.h"

#include <glm/glm.hpp>

#include <string>

namespace Lunex {

	class MaterialInstance;

	struct DecalComponent {
		enum class DecalOn { Still = 0, Everything, Parent };   // Still: not on characters nor on what the physics moves

		std::string Material;                // .lumat: its alpha says where there is paint
		glm::vec4 Tint{ 1.0f };              // times its color, and how opaque it is
		DecalOn On = DecalOn::Still;
		bool PaintsColor = true;             // its color, how metallic it is, and its glow
		bool PaintsNormal = true;            // its relief
		bool PaintsSurface = true;           // how rough and occluded it is
		float MaxAngle = 80.0f;              // degrees: surfaces turned more than that from it are left alone
		float SoftDepth = 0.25f;             // share of its depth where it goes away, at each end
		int Order = 0;                       // the higher ones are painted over the others
		float ViewDistance = 0.0f;           // it has gone by then (0: always seen)

		// Runtime (neither saved nor compared)
		std::string LoadedMaterial;
		Ref<MaterialInstance> RuntimeMaterial;
	};
#define LNX_DECAL_FIELDS(F) F(Material) F(Tint) F(PaintsColor) F(PaintsNormal) F(PaintsSurface) F(MaxAngle) F(SoftDepth) F(Order) F(ViewDistance)

}
