#pragma once

/**
 * @file HairComponent.h
 * @brief Hair, fur, feathers, grass or anything that grows on the mesh of the parent entity.
 */

#include "Core/Core.h"
#include "Nature/HairFit.h"

#include <memory>

namespace Lunex::Nature { struct Grown; }

namespace Lunex {

	struct HairRuntime;   // HairSystem.cpp

	// Goes on a child of the entity with the mesh, and shows what grows through its own MeshComponent (HairSystem). A mesh
	// may have as many as wanted: hair, eyebrows, beard
	struct HairComponent {
		std::string Asset;           // a .luhair; while set, Style, Physics and Material come from it (its vertex groups do not)
		Nature::HairPlacement Placed; // how that one sits on this head
		Nature::HairStyle Style;
		std::string Material;        // a .lumat instead of the look above
		float Wind = 1.0f;           // times what the air moves it (0: still)
		Nature::HairPhysics Physics; // while the scene runs

		Ref<Nature::Grown> Shown;    // runtime, not saved
		std::shared_ptr<HairRuntime> Runtime;
		std::string Trouble;         // runtime: why there is none

		HairComponent() = default;
		HairComponent(const HairComponent& o) : Asset(o.Asset), Placed(o.Placed), Style(o.Style), Material(o.Material), Wind(o.Wind), Physics(o.Physics) {}
		HairComponent& operator=(const HairComponent& o) { Asset = o.Asset; Placed = o.Placed; Style = o.Style; Material = o.Material; Wind = o.Wind; Physics = o.Physics; return *this; }
	};

// The fields of Style that are saved with their names
#define LNX_HAIR_FIELDS(F) F(Source) F(Seed) F(Count) F(DensityGroup) F(LengthGroup) F(DensityInvert) F(LengthInvert) F(Length) F(LengthVary) F(Width) F(Taper) F(Segments) \
	F(Spread) F(Comb) F(Gravity) F(Frizz) F(Curl) F(CurlTurns) F(Children) F(ChildRadius) F(Clump) F(Locks) F(LockWidth) F(LockTip) F(LockTurns) F(LockFuzz) F(Root) F(Tip) F(Tint) F(Roughness) F(Translucent) F(Soft) F(Sway)

}
