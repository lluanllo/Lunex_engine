#include "stpch.h"
#include "SimulationStage.h"

#include "Assets/Materials/MaterialAsset.h"
#include "Resources/Render/MaterialInstance.h"
#include "RHI/RHI.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"
#include "Renderer/Texture.h"
#include "Scene/Components.h"
#include "Simulation/SimGraph.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>

namespace Lunex {

	namespace {
		constexpr float kFieldOfView = 38.0f;
		// The most the renderer simulates in one frame (two steps of 1/40)
		constexpr float kMostAhead = 0.048f;

		Entity MeshThing(Scene& scene, const char* name, ModelType type, const glm::vec4& color) {
			Entity e = scene.CreateEntity(name);
			e.AddComponent<MeshComponent>().CreatePrimitive(type);
			auto material = CreateRef<MaterialAsset>(name);
			material->SetAlbedo(color);
			material->SetRoughness(0.85f);
			auto& look = e.AddComponent<MaterialComponent>();
			look.Instance = MaterialInstance::Create(material);
			look.MaterialAssetID = material->GetID();
			return e;
		}
	}

	SimulationStage::SimulationStage() {
		// (far from the ids GasSystem hands out to the scenes)
		static uint64_t s_Next = 1ull << 62;
		m_Scene = CreateRef<Scene>();
		m_Domain = m_Scene->CreateEntity("Simulation");
		m_Domain.AddComponent<GasDomainComponent>().State.Id = ++s_Next;
		m_Floor = MeshThing(*m_Scene, "Floor", ModelType::Plane, { 0.045f, 0.046f, 0.05f, 1.0f });
		auto& floor = m_Floor.GetComponent<TransformComponent>();
		floor.Translation = { 0.0f, -0.01f, 0.0f };
		m_Sun = m_Scene->CreateEntity("Sun");
		auto& light = m_Sun.AddComponent<LightComponent>(LightType::Directional);
		light.SetColor(glm::vec3(1.0f, 0.96f, 0.9f));
		light.SetIntensity(3.0f);
		light.LightInstance->SetCastShadows(true);
		m_Block = MeshThing(*m_Scene, "Obstacle", ModelType::Sphere, { 0.35f, 0.36f, 0.38f, 1.0f });
	}

	void SimulationStage::SetGraph(std::shared_ptr<Graph::NodeGraph> graph) {
		if (graph == m_Graph) return;
		m_Graph = std::move(graph);
		Restart();
		Evaluate();
	}

	void SimulationStage::Restart() {
		m_Domain.GetComponent<GasDomainComponent>().Restart();
		m_RunTo = -1.0f;
	}

	void SimulationStage::RunTo(float seconds) {
		seconds = std::max(seconds, 0.0f);
		if (seconds < Time()) Restart();
		m_Playing = false;
		m_RunTo = seconds;
	}

	float SimulationStage::Time() const { return static_cast<float>(Entity(m_Domain).GetComponent<GasDomainComponent>().State.Time); }
	glm::ivec2 SimulationStage::Voxels() const { return Entity(m_Domain).GetComponent<GasDomainComponent>().State.Voxels; }

	void SimulationStage::Evaluate() {
		auto& domain = m_Domain.GetComponent<GasDomainComponent>();
		if (!m_Graph) { domain.State.Graph.reset(); m_Errors.clear(); return; }
		Sim::Result result = Sim::Evaluate(*m_Graph, { static_cast<float>(domain.State.Time), {} });
		domain.State.Graph = result.What;
		m_Errors = std::move(result.Errors);
		if (result.What) m_BoxSize = result.What->Size;
	}

	void SimulationStage::Update(float seconds) {
		auto& domain = m_Domain.GetComponent<GasDomainComponent>();
		const Sim::Frame* const now = domain.State.Graph.get();
		const float pace = now ? now->Gas.TimeScale : 1.0f;
		float ahead = 0.0f;
		if (m_RunTo >= 0.0f) {
			ahead = std::min(kMostAhead, m_RunTo - Time());
			if (ahead <= 1e-4f) { ahead = 0.0f; m_RunTo = -1.0f; }
		}
		else if (m_Step) ahead = 1.0f / 60.0f;
		else if (m_Playing) ahead = std::min(std::min(seconds, 1.0f / 25.0f) * std::clamp(Speed * pace, 0.0f, 4.0f), kMostAhead);
		m_Step = false;
		domain.State.Time += ahead;
		if (now && m_Playing && now->Duration > 0.0f && domain.State.Time >= now->Duration) Restart();   // (here it always plays again)
		Evaluate();
	}

	void SimulationStage::PlaceThings() {
		// A platform the gas stands on, or the ground when there is a sky
		const float side = Sky ? 400.0f : std::max(m_BoxSize.x, m_BoxSize.z) * 1.5f;
		m_Floor.GetComponent<TransformComponent>().Scale = { side, 1.0f, side };
		m_Sun.GetComponent<TransformComponent>().Rotation = { glm::radians(-48.0f), SunAngle, 0.0f };
		auto& mesh = m_Block.GetComponent<MeshComponent>();
		const ModelType type = Block.Box ? ModelType::Cube : ModelType::Sphere;
		if (mesh.Type != type) mesh.CreatePrimitive(type);
		else if (!mesh.MeshModel && Block.On) mesh.CreatePrimitive(type);
		if (!Block.On) mesh.MeshModel = nullptr;
		auto& place = m_Block.GetComponent<TransformComponent>();
		place.Translation = Block.Position;
		place.Scale = glm::vec3(Block.Size);
	}

	glm::mat4 SimulationStage::ViewMatrix() const {
		const glm::vec3 middle = glm::vec3(0.0f, m_BoxSize.y * 0.45f, 0.0f) + m_Pan;
		const float radius = glm::length(m_BoxSize) * 0.5f;
		const float distance = radius / std::tan(glm::radians(kFieldOfView) * 0.5f) * m_Zoom;
		const glm::vec3 toward(std::cos(m_Pitch) * std::sin(m_Yaw), std::sin(m_Pitch), std::cos(m_Pitch) * std::cos(m_Yaw));
		return glm::lookAt(middle + toward * distance, middle, glm::vec3(0.0f, 1.0f, 0.0f));
	}

	ViewportProjection SimulationStage::Projection(const ViewportRect& rect) const {
		return { ViewMatrix(), glm::perspective(glm::radians(kFieldOfView), m_Aspect, 0.1f, 2000.0f), rect };
	}

	void SimulationStage::Orbit(float yaw, float pitch) {
		m_Yaw += yaw;
		m_Pitch = std::clamp(m_Pitch + pitch, -0.05f, 1.5f);
	}

	void SimulationStage::Zoom(float steps) { m_Zoom = std::clamp(m_Zoom * std::pow(0.88f, steps), 0.15f, 5.0f); }

	void SimulationStage::Pan(float right, float up) {
		const glm::mat4 world = glm::inverse(ViewMatrix());
		const float across = glm::length(m_BoxSize) * m_Zoom;
		m_Pan += (glm::vec3(world[0]) * right + glm::vec3(world[1]) * up) * across;
	}

	Ref<Texture2D> SimulationStage::Render(uint32_t width, uint32_t height) {
		if (RHI::GetCurrentAPI() != RHI::GraphicsAPI::Vulkan || width == 0 || height == 0) return nullptr;
		if (!m_Picture || m_Picture->GetWidth() != width || m_Picture->GetHeight() != height) m_Picture = Texture2D::Create(width, height);
		if (!m_Picture) return nullptr;
		PlaceThings();
		m_Aspect = static_cast<float>(width) / static_cast<float>(height);
		VulkanRenderView view;
		view.Width = width;
		view.Height = height;
		view.View = ViewMatrix();
		view.Projection = glm::perspective(glm::radians(kFieldOfView), m_Aspect, 0.1f, 2000.0f);
		view.CameraPosition = glm::vec3(glm::inverse(view.View)[3]);
		view.DrawSky = Sky;
		view.Background = { 0.018f, 0.019f, 0.023f, 1.0f };
		view.Shadows = true;
		view.PostProcess = true;
		view.Simulates = true;
		VulkanSceneRenderer::Get().RenderPreview(*m_Scene, view, *m_Picture);
		return m_Picture;
	}

}
