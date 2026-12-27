#pragma once

/**
 * @file DecalSystem.h
 * @brief The materials of the decals of a scene, and the marks that the game leaves in it: bullet holes, blood, scorches.
 * A mark is not an entity: it goes with what it was left on, fades out and makes room for the newer ones.
 */

#include "Core/Core.h"
#include "Scene/Core/ISceneSystem.h"

#include <entt.hpp>
#include <glm/glm.hpp>

#include <string>
#include <unordered_map>
#include <vector>

namespace Lunex {

	class MaterialInstance;

	class DecalSystem : public ISceneSystem {
	public:
		struct Mark {
			glm::mat4 Local{ 1.0f };           // of its box: in the entity it is on, or in the world
			entt::entity On = entt::null;
			Ref<MaterialInstance> Material;
			glm::vec4 Tint{ 1.0f };
			float Age = 0.0f, Life = 0.0f;     // seconds (life 0: until there are too many)
			float FadeOut = 1.0f;              // the last of them
			int Order = 0;
			uint32_t Id = 0;
			float Opacity() const { return Life <= 0.0f ? 1.0f : glm::clamp((Life - Age) / glm::max(FadeOut, 1e-3f), 0.0f, 1.0f); }
		};
		struct Request {
			std::string Material;              // .lumat
			glm::vec3 Point{ 0.0f }, Normal{ 0.0f, 1.0f, 0.0f };
			glm::vec3 Size{ 0.2f };            // width, depth, length, in meters
			float Turn = 0.0f;                 // radians around the normal
			entt::entity On = entt::null;      // it moves with it, and paints nothing else. Null: on all that is still
			glm::vec4 Tint{ 1.0f };
			float Life = 0.0f, FadeOut = 1.0f;
			int Order = 0;
		};

		// Marks at the same time in a scene: the oldest ones go
		static constexpr size_t kMostMarks = 1024;

		void OnAttach(SceneContext& context) override { m_Context = &context; }
		void OnDetach() override { m_Marks.clear(); m_Materials.clear(); m_Context = nullptr; }
		void OnRuntimeStop() override;
		void OnUpdate(Timestep ts, SceneMode mode) override;
		bool IsActiveInMode(SceneMode) const override { return true; }
		const std::string& GetName() const override { return s_Name; }
		SceneSystemPriority GetPriority() const override { return static_cast<SceneSystemPriority>(470); }

		// A number for Remove, or 0: no such material
		uint32_t Spawn(const Request& request);
		void Remove(uint32_t id);
		// Loads a material before the first mark that needs it. False: there is none
		bool Prepare(const std::string& material) { return MaterialOf(material) != nullptr; }
		void Clear() { m_Marks.clear(); }
		const std::vector<Mark>& GetMarks() const { return m_Marks; }
		// Where its box is now; false when what it was on is not there or not seen
		bool WorldOf(const Mark& mark, glm::mat4& world) const;

	private:
		Ref<MaterialInstance> MaterialOf(const std::string& path);

		SceneContext* m_Context = nullptr;
		std::vector<Mark> m_Marks;             // the oldest first
		std::unordered_map<std::string, Ref<MaterialInstance>> m_Materials;   // by their path: a hundred holes share one
		uint32_t m_LastId = 0;
		float m_SinceLook = 0.0f;              // seconds, since the files were looked at
		static inline std::string s_Name = "DecalSystem";
	};

}
