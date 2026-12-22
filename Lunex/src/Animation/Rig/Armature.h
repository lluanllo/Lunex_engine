#pragma once

/**
 * @file Armature.h
 * @brief The rest shape of a rig, like a Blender armature: bones with a head, a tail and a roll
 * in armature space, a parent, and the flags that decide what they inherit from it.
 *
 * Rebuild() derives what evaluation needs: each bone's length, its rest matrix in armature
 * space (Blender's matrix_local) and its rest offset from the parent's tail.
 */

#include "RigMath.h"

#include <glm/glm.hpp>

#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex::Anim {

	// How much of the parent's scale a bone takes (Blender's Inherit Scale)
	enum class InheritScale : uint8_t { Full, FixShear, Average, None, NoneLegacy, Aligned };

	struct Bone {
		std::string Name;
		int Parent = -1;

		// Rest pose in armature space
		glm::vec3 Head{ 0.0f };
		glm::vec3 Tail{ 0.0f, 1.0f, 0.0f };
		float Roll = 0.0f;

		bool Connected = false;        // head glued to the parent's tail: location is ignored
		bool InheritRotation = true;   // off = Blender's "hinge"
		bool LocalLocation = true;     // location moves along the bone's own axes
		bool Deform = true;            // influences the skin
		InheritScale Inherit = InheritScale::Full;

		// Bendy bones (B-Bones): segment count and rest ease; 1 = a plain bone
		int Segments = 1;
		float EaseIn = 1.0f, EaseOut = 1.0f;

		// Envelope deform (used by automatic weights and envelope skinning)
		float HeadRadius = 0.1f, TailRadius = 0.05f, EnvelopeDistance = 0.25f, EnvelopeWeight = 1.0f;

		// Bone collections it belongs to (by index into Armature::Collections)
		std::vector<int> CollectionIndices;

		// ---- derived by Armature::Rebuild
		float Length = 1.0f;
		glm::mat4 RestMatrix{ 1.0f };    // armature space: axes from head/tail/roll, origin at head
		glm::mat4 RestOffset{ 1.0f };    // from the parent's rest matrix moved to its tail (Blender's offs_bone)
		glm::mat4 InverseRest{ 1.0f };
	};

	struct BoneCollection {
		std::string Name;
		bool Visible = true;
		int Parent = -1;
	};

	class Armature {
	public:
		std::vector<Bone> Bones;   // parents always before their children after Rebuild()
		std::vector<BoneCollection> Collections;

		// Sorts bones so parents come first (remapping parent indices) and computes the derived data
		void Rebuild();

		int Find(const std::string& name) const;
		int AddBone(const std::string& name, const glm::vec3& head, const glm::vec3& tail, float roll = 0.0f, int parent = -1);

		// Direct children of a bone
		std::vector<int> Children(int bone) const;
		bool IsAncestor(int ancestor, int bone) const;

	private:
		std::unordered_map<std::string, int> m_Lookup;
	};
}
