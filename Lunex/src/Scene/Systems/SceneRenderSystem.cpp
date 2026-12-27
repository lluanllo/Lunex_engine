#include "stpch.h"
#include "SceneRenderSystem.h"
#include "AudioSystem.h"
#include "Audio/AudioSpace.h"
#include "ParticleSystem.h"
#include "Renderer/RenderOptions.h"
#include "Core/JobSystem/JobSystem.h"
#include "Core/FrameProfiler.h"

#include "Scene/Components.h"
#include "Scene/DrawnMesh.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"
#include "Renderer/PostProcess/SceneLook.h"
#include "Renderer/Renderer2D.h"
#include "Renderer/Text/FontLibrary.h"
#include "Project/Project.h"
#include "Renderer/Renderer3D.h"
#include "Renderer/Deferred/DeferredRenderer.h"
#include "Renderer/GridRenderer.h"
#include "Renderer/SkyboxRenderer.h"
#include "Renderer/SkinningBuffer.h"
#include "RHI/RHI.h"
#include "Renderer/Vulkan/VulkanSceneRenderer.h"

#include <algorithm>
#include <functional>
#include <unordered_set>
#include <glm/gtc/constants.hpp>

namespace Lunex {

	// ========================================================================
	// ISceneSystem Interface
	// ========================================================================

	void SceneRenderSystem::OnAttach(SceneContext& context) {
		m_Context = &context;
		LNX_LOG_TRACE("SceneRenderSystem attached");
	}

	void SceneRenderSystem::OnDetach() {
		m_Context = nullptr;
		LNX_LOG_TRACE("SceneRenderSystem detached");
	}

	static void ForEachPlacedMesh(entt::registry& registry, const std::function<void(const Ref<Mesh>&)>& fn) {
		std::unordered_set<const Model*> seen;
		for (auto e : registry.view<MeshComponent>())
			if (const auto& model = registry.get<MeshComponent>(e).MeshModel; model && seen.insert(model.get()).second)
				for (const auto& mesh : model->GetMeshes()) fn(mesh);
	}

	// (OpenGL has the meshes there since the model was made)
	PreloadStep SceneRenderSystem::OnPreload() {
		const bool vulkan = RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan;
		if (!m_Preloading) {
			m_Preloading = true;
			if (vulkan) ForEachPlacedMesh(*m_Context->Registry, [this](const Ref<Mesh>& mesh) { m_ToPreload.push_back(mesh); });
		}
		const PreloadStep interface_ = m_Interface.Step(*m_Context->Registry);
		if (interface_ == PreloadStep::More || !vulkan) return interface_;
		auto& renderer = VulkanSceneRenderer::Get();
		if (!m_ToPreload.empty()) {
			renderer.PrepareMesh(*m_ToPreload.back());
			m_ToPreload.pop_back();
			return PreloadStep::More;
		}
		// All there: what the rays need of them
		if (!m_TracedListed) {
			m_TracedListed = true;
			for (auto e : m_Context->Registry->view<TransformComponent, MeshComponent>()) m_TracedToPreload.push_back(e);
		}
		if (m_TracedToPreload.empty()) return interface_;
		const entt::entity e = m_TracedToPreload.back();
		m_TracedToPreload.pop_back();
		if (!m_Context->Registry->valid(e) || !m_Context->Registry->all_of<TransformComponent, MeshComponent>(e)) return PreloadStep::More;
		for (const auto& [mesh, glows] : renderer.TracedMeshes(*m_Context->OwningScene, e)) renderer.PrepareTraced(*mesh, glows);
		return PreloadStep::More;
	}

	void SceneRenderSystem::KeepPreloaded(Scene& scene) {
		if (RHI::GetCurrentAPI() != RHI::GraphicsAPI::Vulkan) return;
		ForEachPlacedMesh(*scene.GetContext().Registry, [](const Ref<Mesh>& mesh) { VulkanSceneRenderer::Get().KeepMesh(*mesh); });
	}

	void SceneRenderSystem::OnUpdate(Timestep ts, SceneMode mode) {
		// Actual rendering is done via RenderScene/RenderSceneRuntime
		// This update is for any per-frame state updates
	}

	void SceneRenderSystem::OnSceneEvent(const SceneSystemEvent& event) {
		// Handle viewport resize
		if (event.Type == SceneEventType::ViewportResized) {
			// Could update render targets here if needed
		}
	}

	// ========================================================================
	// Render API
	// ========================================================================

	void SceneRenderSystem::RenderScene(EditorCamera& camera) {
		if (!m_Context || !m_Context->Registry) return;
		if (RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan) return;   // VulkanSceneRenderer draws the scene
		
		// ========== 3D RENDERING ==========
		// Update lights first (syncs LightSystem, uploads SSBO)
		Renderer3D::UpdateLights(m_Context->OwningScene);
		
		// Update shadow maps BEFORE BeginScene (BeginScene binds atlas for reading)
		{ ProfileScope scope("Shadow maps", true); Renderer3D::UpdateShadows(m_Context->OwningScene, camera); }

		if (DeferredRenderer::IsEnabled()) {
			// ========================================
			// DEFERRED PATH: Only geometry pass here.
			// Skybox, grid, sprites, billboards, gizmos render AFTER
			// the lighting pass via RenderPostLighting().
			// ========================================
			ProfileScope scope("Geometry (G-Buffer)", true);
			PostProcessRenderer::SetView(LookFrom(*m_Context->OwningScene, camera.GetPosition()));
			DeferredRenderer::BeginScene(camera);
			DeferredRenderer::BeginGeometryPass();
			RenderMeshes(camera, camera.GetViewMatrix());
			DeferredRenderer::EndGeometryPass();
			DeferredRenderer::EndScene();
			// Lighting pass + post-lighting overlays are done by caller (EditorLayer)
		} else {
			// Forward path: Skybox first, then grid, then meshes, then overlays
			if (m_Settings.RenderSkybox) {
				SkyboxRenderer::RenderGlobalSkybox(camera);
			}
			
			Renderer2D::BeginScene(camera);
			if (m_Settings.RenderGrid) {
				GridRenderer::DrawGrid(camera);
			}
			Render2DComponents();
			Renderer2D::EndScene();
			
			Renderer3D::BeginScene(camera);
			RenderMeshes(camera, camera.GetViewMatrix());
			Renderer3D::EndScene();

			Renderer2D::BeginScene(camera);
			ParticleSystem::DrawBillboards(m_Context->OwningScene, *m_Context->Registry, camera.GetPosition());
			Renderer2D::EndScene();
			
			// Billboards & Gizmos (forward path renders them here)
			if (m_Settings.RenderBillboards || m_Settings.RenderGizmos) {
				Renderer2D::BeginScene(camera);
				
				if (m_Settings.RenderBillboards) {
					RenderBillboards(camera, camera.GetPosition());
				}
				
				if (m_Settings.RenderGizmos) {
					float previousLineWidth = Renderer2D::GetLineWidth();
					Renderer2D::SetLineWidth(m_Settings.BillboardLineWidth);
					
					if (m_Settings.RenderFrustums) {
						RenderCameraFrustums(camera);
					}
					
					RenderLightGizmos(camera);
					RenderAudioGizmos();
					
					Renderer2D::SetLineWidth(previousLineWidth);
				}
				
				Renderer2D::EndScene();
			}
		}
	}

	void SceneRenderSystem::RenderPostLighting(EditorCamera& camera) {
		if (!m_Context || !m_Context->Registry) return;
		// Vulkan: VulkanSceneRenderer draws sky and glass; the 2D geometry goes to its HDR pass
		const bool vulkan = RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan;
		if (vulkan) {
			VulkanSceneRenderer::Get().Set2DLayer(Vulkan2DBatch::Layer::Scene);
			Renderer2D::BeginScene(camera);
			Render2DComponents();
			ParticleSystem::DrawBillboards(m_Context->OwningScene, *m_Context->Registry, camera.GetPosition());
			Renderer2D::EndScene();
			VulkanSceneRenderer::Get().Set2DLayer(Vulkan2DBatch::Layer::Overlay);
			return;
		}
		if (!DeferredRenderer::IsEnabled()) return; // Only needed for deferred path
		
		// ========================================
		// POST-LIGHTING SCENE ELEMENTS (Deferred path only)
		// Called AFTER DeferredRenderer::ExecuteLightingPass() + depth blit.
		// These elements are rendered BEFORE post-processing so bloom can sample them.
		// ========================================
		
		// Skybox renders with depth func LEQUAL, writes at far plane
		// Skybox IS affected by bloom (correct: bright sky areas should glow)
		if (m_Settings.RenderSkybox) {
			SkyboxRenderer::RenderGlobalSkybox(camera);
		}

		// Lakes, rivers and jets
		{ ProfileScope scope("Water", true); DeferredRenderer::RenderWater(*m_Context->OwningScene); }

		// Glass / transmission / blended materials (they refract the lit scene + sky)
		{ ProfileScope scope("Transparent / forward", true); DeferredRenderer::RenderForwardPass(); }
		
		// Sprites that are part of the scene should also be affected by bloom
		Renderer2D::BeginScene(camera);
		Render2DComponents();
		// Particles before post-processing so bright/additive ones bloom
		ParticleSystem::DrawBillboards(m_Context->OwningScene, *m_Context->Registry, camera.GetPosition());
		Renderer2D::EndScene();
	}

	void SceneRenderSystem::RenderPostLightingOverlays(EditorCamera& camera) {
		if (!m_Context || !m_Context->Registry) return;
		const bool vulkan = RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan;   // draws its own grid
		if (!DeferredRenderer::IsEnabled() && !vulkan) return;
		
		// ========================================
		// EDITOR OVERLAYS (Deferred path only)
		// Called AFTER post-processing (bloom + tone mapping).
		// These elements are NOT affected by bloom.
		// ========================================
		
		// Grid renders here so it's not affected by bloom/tone mapping
		if (!vulkan) {
			Renderer2D::BeginScene(camera);
			if (m_Settings.RenderGrid) {
				GridRenderer::DrawGrid(camera);
			}
			Renderer2D::EndScene();
		}
		
		if (m_Settings.RenderBillboards || m_Settings.RenderGizmos) {
			Renderer2D::BeginScene(camera);
			
			if (m_Settings.RenderBillboards) {
				RenderBillboards(camera, camera.GetPosition());
			}
			
			if (m_Settings.RenderGizmos) {
				float previousLineWidth = Renderer2D::GetLineWidth();
				Renderer2D::SetLineWidth(m_Settings.BillboardLineWidth);
				
				if (m_Settings.RenderFrustums) {
					RenderCameraFrustums(camera);
				}
				
				RenderLightGizmos(camera);
				RenderAudioGizmos();
				
				Renderer2D::SetLineWidth(previousLineWidth);
			}
			
			Renderer2D::EndScene();
		}
	}

	void SceneRenderSystem::RenderPostLightingRuntime(Camera& camera, const glm::mat4& cameraTransform) {
		if (!m_Context || !m_Context->Registry) return;
		if (RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan) {
			VulkanSceneRenderer::Get().Set2DLayer(Vulkan2DBatch::Layer::Scene);
			Renderer2D::BeginScene(camera, cameraTransform);
			Render2DComponents();
			ParticleSystem::DrawBillboards(m_Context->OwningScene, *m_Context->Registry, glm::vec3(cameraTransform[3]));
			Renderer2D::EndScene();
			VulkanSceneRenderer::Get().Set2DLayer(Vulkan2DBatch::Layer::Overlay);
			return;
		}
		if (!DeferredRenderer::IsEnabled()) return;
		
		// Skybox (affected by bloom)
		if (m_Settings.RenderSkybox) {
			SkyboxRenderer::RenderGlobalSkybox(camera, cameraTransform);
		}

		DeferredRenderer::RenderWater(*m_Context->OwningScene);
		// Glass / transmission / blended materials
		DeferredRenderer::RenderForwardPass();
		
		// 2D sprites (affected by bloom)
		Renderer2D::BeginScene(camera, cameraTransform);
		Render2DComponents();
		ParticleSystem::DrawBillboards(m_Context->OwningScene, *m_Context->Registry, glm::vec3(cameraTransform[3]));
		Renderer2D::EndScene();
	}

	void SceneRenderSystem::RenderSceneRuntime(Camera& camera, const glm::mat4& cameraTransform) {
		if (!m_Context || !m_Context->Registry) return;
		if (RHI::GetCurrentAPI() == RHI::GraphicsAPI::Vulkan) return;   // VulkanSceneRenderer draws the scene
		
		// ========== 3D RENDERING ==========
		Renderer3D::UpdateLights(m_Context->OwningScene);
		
		// Update shadow maps BEFORE BeginScene (BeginScene binds atlas for reading)
		{ ProfileScope scope("Shadow maps", true); Renderer3D::UpdateShadows(m_Context->OwningScene, camera, cameraTransform); }

		if (DeferredRenderer::IsEnabled()) {
			// Deferred path: only geometry pass here
			ProfileScope scope("Geometry (G-Buffer)", true);
			PostProcessRenderer::SetView(LookFrom(*m_Context->OwningScene, glm::vec3(cameraTransform[3])));
			DeferredRenderer::BeginScene(camera, cameraTransform);
			DeferredRenderer::BeginGeometryPass();
			RenderMeshes(camera, cameraTransform);
			DeferredRenderer::EndGeometryPass();
			DeferredRenderer::EndScene();
			// Lighting pass + post-lighting overlays done by caller
		} else {
			// Forward path
			if (m_Settings.RenderSkybox) {
				SkyboxRenderer::RenderGlobalSkybox(camera, cameraTransform);
			}
			
			Renderer2D::BeginScene(camera, cameraTransform);
			Render2DComponents();
			Renderer2D::EndScene();
			
			Renderer3D::BeginScene(camera, cameraTransform);
			RenderMeshes(camera, cameraTransform);
			Renderer3D::EndScene();

			Renderer2D::BeginScene(camera, cameraTransform);
			ParticleSystem::DrawBillboards(m_Context->OwningScene, *m_Context->Registry, glm::vec3(cameraTransform[3]));
			Renderer2D::EndScene();
		}
	}

	// ========================================================================
	// Render Passes
	// ========================================================================

	void SceneRenderSystem::RenderSkybox(const Camera& camera, const glm::mat4& cameraTransform) {
		SkyboxRenderer::RenderGlobalSkybox(camera, cameraTransform);
	}

	void SceneRenderSystem::RenderGrid(EditorCamera& camera) {
		GridRenderer::DrawGrid(camera);
	}

	void SceneRenderSystem::Render2DComponents() {
		RenderSprites();
		RenderCircles();
		RenderTexts();
	}

	void SceneRenderSystem::RenderSprites() {
		auto group = m_Context->Registry->group<TransformComponent>(entt::get<SpriteRendererComponent>);
		for (auto entity : group) {
			if (m_Context->OwningScene->IsHidden(entity)) continue;
			auto& sprite = group.get<SpriteRendererComponent>(entity);
			glm::mat4 worldTransform = GetWorldTransform(entity);
			Renderer2D::DrawSprite(worldTransform, sprite, static_cast<int>(entity));
		}
	}

	void SceneRenderSystem::RenderCircles() {
		auto view = m_Context->Registry->view<TransformComponent, CircleRendererComponent>();
		for (auto entity : view) {
			if (m_Context->OwningScene->IsHidden(entity)) continue;
			auto& circle = view.get<CircleRendererComponent>(entity);
			glm::mat4 worldTransform = GetWorldTransform(entity);
			Renderer2D::DrawCircle(worldTransform, circle.Color, circle.Thickness, circle.Fade, static_cast<int>(entity));
		}
	}

	void SceneRenderSystem::RenderTexts() {
		auto view = m_Context->Registry->view<TransformComponent, TextComponent>();
		for (auto entity : view) {
			const auto& text = view.get<TextComponent>(entity);
			if (text.Text.empty() || m_Context->OwningScene->IsHidden(entity)) continue;
			const Ref<Font> font = FontLibrary::Get(Project::ResolveAssetPath(text.FontPath));
			if (!font) continue;
			Renderer2D::DrawString(GetWorldTransform(entity), text.Text, *font, text.Layout(), text.Color, static_cast<int>(entity));
		}
	}

	void SceneRenderSystem::RenderMeshes(const Camera& camera, const glm::mat4& cameraTransform) {
		auto view = m_Context->Registry->view<TransformComponent, MeshComponent>();

		// Draw collection: world transforms are computed on the job workers when enabled
		// (read-only registry access); submission stays on the GL thread.
		std::vector<entt::entity> entities(view.begin(), view.end());
		std::erase_if(entities, [this](entt::entity e) { return m_Context->OwningScene->IsHidden(e); });
		std::vector<glm::mat4> worldTransforms(entities.size());
		const bool parallel = RenderOptions::Get().ParallelDrawCollection &&
			JobSystem::IsInitialized() && entities.size() >= 64;
		if (parallel) {
			auto counter = JobSystem::Get().ParallelFor(0, static_cast<uint32_t>(entities.size()),
				[&](uint32_t i) { worldTransforms[i] = GetWorldTransform(entities[i]); }, 32);
			JobSystem::Get().Wait(counter);
		}
		else {
			for (size_t i = 0; i < entities.size(); i++) worldTransforms[i] = GetWorldTransform(entities[i]);
		}

		for (size_t index = 0; index < entities.size(); index++) {
			const entt::entity entity = entities[index];
			Entity e = { entity, m_Context->OwningScene };
			auto& mesh = view.get<MeshComponent>(entity);
			const glm::mat4& worldTransform = mesh.Pieces ? mesh.Pieces->Transform : worldTransforms[index];

			// The bones of its animation or the matrices of its pieces (if any)
			const auto* animator = m_Context->Registry->try_get<AnimatorComponent>(entity);
			const std::vector<glm::mat4>* bones = DrawnPalette(mesh, animator);
			SkinningBuffer::SetDebugBone(animator && !mesh.Pieces ? animator->DebugWeightsBone : -1);

			if (DeferredRenderer::IsEnabled()) {
				// Deferred path: submit to DeferredRenderer
				if (e.HasComponent<MaterialComponent>()) {
					auto& material = e.GetComponent<MaterialComponent>();
					DeferredRenderer::SubmitMesh(worldTransform, mesh, material, static_cast<int>(entity), bones);
				} else {
					DeferredRenderer::SubmitMesh(worldTransform, mesh, static_cast<int>(entity), bones);
				}
			} else {
				// Forward path: submit to Renderer3D
				if (e.HasComponent<MaterialComponent>()) {
					auto& material = e.GetComponent<MaterialComponent>();
					Renderer3D::DrawMesh(worldTransform, mesh, material, static_cast<int>(entity), bones);
				} else {
					// No MaterialComponent: use per-submesh imported materials if available
					Renderer3D::DrawMesh(worldTransform, mesh, static_cast<int>(entity), bones);
				}
			}
		}

		// Mesh particles (Simple simulation; physics/prefab particles are entities)
		ParticleSystem::SubmitMeshParticles(m_Context->OwningScene, *m_Context->Registry, DeferredRenderer::IsEnabled());
	}

	void SceneRenderSystem::RenderBillboards(const Camera& camera, const glm::vec3& cameraPosition) {
		struct BillboardData {
			glm::vec3 Position;
			Ref<Texture2D> Texture;
			int EntityID;
			float Distance;
			float Size;
			int Priority;
		};
		
		std::vector<BillboardData> billboards;
		// Only editors draw them: a game never loads them
		if (!m_LightIcon) m_LightIcon = Texture2D::Create("Resources/Icons/EntityIcons/LightIcon.png");
		if (!m_CameraIcon) m_CameraIcon = Texture2D::Create("Resources/Icons/HierarchyPanel/CameraIcon.png");
		
		// Collect light billboards
		{
			auto view = m_Context->Registry->view<TransformComponent, LightComponent>();
			for (auto entity : view) {
				if (m_Context->OwningScene->IsHidden(entity)) continue;   // no icon: it cannot be clicked
				glm::mat4 worldTransform = GetWorldTransform(entity);
				glm::vec3 worldPos = glm::vec3(worldTransform[3]);
				
				if (m_LightIcon->IsLoaded()) {
					float distance = glm::length(cameraPosition - worldPos);
					billboards.push_back({ worldPos, m_LightIcon, static_cast<int>(entity), distance, 0.5f, 0 });
				}
			}
		}
		
		// Collect camera billboards
		{
			auto view = m_Context->Registry->view<TransformComponent, CameraComponent>();
			for (auto entity : view) {
				if (m_Context->OwningScene->IsHidden(entity)) continue;
				glm::mat4 worldTransform = GetWorldTransform(entity);
				glm::vec3 worldPos = glm::vec3(worldTransform[3]);
				
				if (m_CameraIcon->IsLoaded()) {
					float distance = glm::length(cameraPosition - worldPos);
					glm::vec3 toCamera = glm::normalize(cameraPosition - worldPos);
					glm::vec3 offsetPos = worldPos + toCamera * 0.1f;
					billboards.push_back({ offsetPos, m_CameraIcon, static_cast<int>(entity), distance, 1.0f, 1 });
				}
			}
		}
		
		// Sources, music and reverb zones
		auto heard = [&](auto view) {
			for (auto entity : view) {
				static Ref<Texture2D>& s_Icon = *new Ref<Texture2D>(Texture2D::Create("Resources/Icons/ContentBrowser/AudioIcon.png"));   // leaked: owns a GPU texture
				if (!s_Icon || !s_Icon->IsLoaded()) break;
				if (m_Context->OwningScene->IsHidden(entity)) continue;
				const glm::vec3 position = glm::vec3(GetWorldTransform(entity)[3]);
				billboards.push_back({ position, s_Icon, static_cast<int>(entity), glm::length(cameraPosition - position), 0.5f, 0 });
			}
		};
		heard(m_Context->Registry->view<TransformComponent, AudioSourceComponent>());
		heard(m_Context->Registry->view<TransformComponent, MusicComponent>(entt::exclude<AudioSourceComponent>));
		heard(m_Context->Registry->view<TransformComponent, AudioReverbZoneComponent>(entt::exclude<AudioSourceComponent, MusicComponent>));

		// Sort by distance (back to front)
		std::sort(billboards.begin(), billboards.end(),
			[](const BillboardData& a, const BillboardData& b) {
				if (std::abs(a.Distance - b.Distance) < 0.01f) {
					return a.Priority < b.Priority;
				}
				return a.Distance > b.Distance;
			});
		
		// Render billboards - disable both depth test and depth write
		// Billboards should always render on top of scene geometry
		// Back-to-front sorting handles billboard-to-billboard ordering
		Renderer2D::SetDepthTest(false);   // flushes what came before with the old state
		auto* cmdList = RHI::GetImmediateCommandList();
		if (cmdList) {
			cmdList->SetDepthTestEnabled(false);
			cmdList->SetDepthMask(false);
		}
		
		for (const auto& billboard : billboards) {
			Renderer2D::DrawBillboard(billboard.Position, billboard.Texture,
				cameraPosition, billboard.Size, billboard.EntityID);
		}
		
		Renderer2D::SetDepthTest(true);
		if (cmdList) {
			cmdList->SetDepthTestEnabled(true);
			cmdList->SetDepthMask(true);
		}
	}

	void SceneRenderSystem::RenderCameraFrustums(const Camera& camera) {
		auto view = m_Context->Registry->view<TransformComponent, CameraComponent>();
		for (auto entity : view) {
			if (m_Context->OwningScene->IsHidden(entity)) continue;
			auto& cameraComp = view.get<CameraComponent>(entity);
			glm::mat4 worldTransform = GetWorldTransform(entity);
			
			glm::mat4 cameraProjection = cameraComp.Camera.GetProjection();
			glm::mat4 cameraView = glm::inverse(worldTransform);
			
			glm::vec4 frustumColor = glm::vec4(0.75f, 0.75f, 0.75f, 0.9f);
			Renderer2D::DrawCameraFrustum(cameraProjection, cameraView, frustumColor, static_cast<int>(entity));
		}
	}

	void SceneRenderSystem::RenderLightGizmos(const Camera& camera) {
		auto view = m_Context->Registry->view<TransformComponent, LightComponent>();
		for (auto entity : view) {
			if (m_Context->OwningScene->IsHidden(entity)) continue;
			auto& light = view.get<LightComponent>(entity);
			glm::mat4 worldTransform = GetWorldTransform(entity);
			glm::vec3 worldPos = glm::vec3(worldTransform[3]);
			
			// Tint the gizmo with the light color (dimmed so it doesn't glare)
			glm::vec3 lightColor = light.LightInstance ? light.LightInstance->GetColor() : glm::vec3(1.0f);
			glm::vec4 gizmoColor = glm::vec4(glm::mix(glm::vec3(0.15f), lightColor, 0.75f), 0.9f);
			glm::vec3 forward = -glm::normalize(glm::vec3(worldTransform[2]));
			
			// Reaches are as large as the scene: with many lights only the ones asked for
			if (light.GetType() != LightType::Directional && !ShowsReach(entity)) continue;
			switch (light.GetType()) {
				case LightType::Point:
					Renderer2D::DrawPointLightGizmo(worldPos, light.GetRange(), gizmoColor, static_cast<int>(entity));
					break;
				case LightType::Directional:
					Renderer2D::DrawDirectionalLightGizmo(worldPos, forward, gizmoColor, static_cast<int>(entity));
					break;
				case LightType::Spot:
					Renderer2D::DrawSpotLightGizmo(worldPos, forward, light.GetRange(), light.GetOuterConeAngle(), gizmoColor, static_cast<int>(entity));
					break;
			}
		}
	}

	void SceneRenderSystem::RenderAudioGizmos() {
		auto circle = [](const glm::vec3& c, float r, int axis, const glm::vec4& color, int id) {
			const int segments = 48;
			glm::vec3 last(0.0f);
			for (int i = 0; i <= segments; i++) {
				const float a = glm::two_pi<float>() * static_cast<float>(i) / segments;
				glm::vec3 p = c;
				p[(axis + 1) % 3] += std::cos(a) * r;
				p[(axis + 2) % 3] += std::sin(a) * r;
				if (i) Renderer2D::DrawLine(last, p, color, id);
				last = p;
			}
		};
		for (auto entity : m_Context->Registry->view<TransformComponent, AudioSourceComponent>()) {
			const auto& c = m_Context->Registry->get<AudioSourceComponent>(entity);
			if (!ShowsReach(entity) || m_Context->OwningScene->IsHidden(entity)) continue;
			const AudioSpatial reach = AudioSystem::SpatialOf(c);
			if (!reach.Enabled) continue;
			const glm::vec3 p = glm::vec3(GetWorldTransform(entity)[3]);
			for (int axis = 0; axis < 3; axis++) circle(p, reach.MinDistance, axis, { 0.96f, 0.50f, 0.56f, 0.8f }, static_cast<int>(entity));
			circle(p, reach.MaxDistance, 1, { 0.96f, 0.50f, 0.56f, 0.35f }, static_cast<int>(entity));
		}
		for (auto entity : m_Context->Registry->view<TransformComponent, AudioReverbZoneComponent>()) {
			if (!ShowsReach(entity) || m_Context->OwningScene->IsHidden(entity)) continue;
			const auto& z = m_Context->Registry->get<AudioReverbZoneComponent>(entity);
			const glm::vec3 p = glm::vec3(GetWorldTransform(entity)[3]);
			if (z.Form == static_cast<int>(AudioReverbZoneComponent::Shape::Box)) {
				const glm::mat4 frame = AudioSpace::Frame(GetWorldTransform(entity));
				auto box = [&](const glm::vec3& half, const glm::vec4& color) {
					for (int axis = 0; axis < 3; axis++)
						for (int side = 0; side < 4; side++) {
							glm::vec3 a = -half;
							if (side & 1) a[(axis + 1) % 3] = half[(axis + 1) % 3];
							if (side & 2) a[(axis + 2) % 3] = half[(axis + 2) % 3];
							glm::vec3 b = a;
							b[axis] = half[axis];
							a = glm::vec3(frame * glm::vec4(a, 1.0f));
							b = glm::vec3(frame * glm::vec4(b, 1.0f));
							Renderer2D::DrawLine(a, b, color, static_cast<int>(entity));
						}
				};
				box(z.Size * 0.5f, { 0.55f, 0.75f, 0.96f, 0.8f });
				box(z.Size * 0.5f + z.Falloff, { 0.55f, 0.75f, 0.96f, 0.25f });
				continue;
			}
			for (int axis = 0; axis < 3; axis++) circle(p, z.Radius, axis, { 0.55f, 0.75f, 0.96f, 0.7f }, static_cast<int>(entity));
			circle(p, z.Radius + z.Falloff, 1, { 0.55f, 0.75f, 0.96f, 0.3f }, static_cast<int>(entity));
		}
	}

	// ========================================================================
	// Helpers
	// ========================================================================

	glm::mat4 SceneRenderSystem::GetWorldTransform(entt::entity entity) {
		if (!m_Context || !m_Context->OwningScene) {
			return glm::mat4(1.0f);
		}
		
		Entity e = { entity, m_Context->OwningScene };
		return m_Context->OwningScene->GetWorldTransform(e);
	}

} // namespace Lunex
