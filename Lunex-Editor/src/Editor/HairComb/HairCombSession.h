#pragma once

/**
 * @file HairCombSession.h
 * @brief Hair Comb mode (Blender's particle comb): the guides of a HairComponent moved with a brush.
 *
 * The session works on a copy of the combing and gives the component a new one after each change
 * (the hair grows again when it is another object). A combing replaced from outside (undo, the
 * inspector) is taken again. Nothing is written until the first dab; the scene history records
 * each stroke as one step when the mouse is let go.
 */

#include "Nature/Hair.h"
#include "Nature/HairFit.h"
#include "Scene/Entity.h"

#include <glm/glm.hpp>

#include <functional>
#include <vector>

namespace Lunex {

	class Model;

	struct HairCombBrush {
		Nature::Comb Tool = Nature::Comb::Comb;
		float Radius = 60.0f;       // screen pixels
		float Strength = 0.6f;
		bool FrontOnly = true;      // only the guides of the skin that faces the camera
		bool Guides = true;         // drawn over the viewport
		bool MirrorX = false;       // the other side of the mesh too
	};

	class HairCombSession {
	public:
		static HairCombSession& Get();

		static bool CanComb(Entity entity);

		void Begin(Entity entity);
		void End();
		bool IsActive() const { return static_cast<bool>(m_Entity); }
		Entity GetEntity() const { return m_Entity; }
		// Once a frame: follows undo, edits of the style and another mesh
		void Update();

		HairCombBrush& Brush() { return m_Brush; }
		const Nature::HairGroom& Groom() const { return m_Groom; }
		// Of each guide, were its Length 1
		const std::vector<float>& Lengths() const { return m_Lengths; }
		// From the mesh to the world
		glm::mat4 World() const;

		void BeginStroke() { m_Stroking = true; }
		void EndStroke() { m_Stroking = false; }
		bool IsStroking() const { return m_Stroking; }
		// On the guides it takes. False: it touched nothing
		bool Dab(Nature::HairStroke stroke, const std::function<bool(const Nature::HairGuide&)>& takes);
		// The component takes the guides as they are now
		void Publish();
		// The hair grows as its settings say again
		void Reset();

	private:
		HairCombSession() = default;
		void Sync();

		Entity m_Entity;
		HairCombBrush m_Brush;
		bool m_Stroking = false;

		Nature::HairGroom m_Groom;
		std::vector<float> m_Lengths;

		// What the copy was made from. m_Style.Groom is the last one published or taken
		Nature::HairStyle m_Style;
		Nature::HairSkin m_Skin;
		Nature::HairOutside m_Outside;
		Ref<Model> m_Model;
		uint64_t m_Weights = 0;
		glm::mat4 m_HostWorld{ 0.0f };
	};

}
