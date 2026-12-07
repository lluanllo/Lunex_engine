#include "stpch.h"
#include "WireframeRenderer.h"

#include "Renderer/Shader.h"
#include "Renderer/UniformBuffer.h"
#include "Renderer/SkinningBuffer.h"
#include "Resources/Mesh/Model.h"
#include "Scene/Camera/CameraData.h"

#include <glad/glad.h>

namespace Lunex::WireframeRenderer {

	namespace {
		constexpr uint32_t kBinding = 8;   // the WireData block of opengl/editor/wire.glsl

		struct alignas(16) WireData {
			glm::mat4 ViewProjection;
			glm::mat4 Model;
			glm::vec4 Color;
			int Skinned = 0;
		};

		// Same colors as the Vulkan wireframe view (raster/editor/wire.frag)
		constexpr glm::vec4 kSelected(1.0f, 0.62f, 0.2f, 1.0f);
		constexpr glm::vec4 kOverlay(0.02f, 0.02f, 0.02f, 0.55f);
		constexpr glm::vec4 kXRay(0.78f, 0.78f, 0.8f, 0.9f);
		constexpr float kXRayBackground[4] = { 0.17f, 0.17f, 0.18f, 1.0f };

		struct Resources {
			Ref<Shader> Program;
			Ref<UniformBuffer> Buffer;
			bool Tried = false;
		};
		Resources s_Resources;

		bool Ensure() {
			if (!s_Resources.Tried) {
				s_Resources.Tried = true;
				s_Resources.Program = Shader::Create("assets/shaders/opengl/editor/wire.glsl");
				s_Resources.Buffer = UniformBuffer::Create(sizeof(WireData), kBinding);
			}
			return s_Resources.Program && s_Resources.Program->IsValid() && s_Resources.Buffer;
		}

		// The GL state the wires change, put back as it was when they are drawn
		class WireState {
		public:
			explicit WireState(WireframeStyle style) {
				m_DepthTest = glIsEnabled(GL_DEPTH_TEST);
				m_Blend = glIsEnabled(GL_BLEND);
				m_Cull = glIsEnabled(GL_CULL_FACE);
				glGetBooleanv(GL_DEPTH_WRITEMASK, &m_DepthWrite);
				glGetIntegerv(GL_DEPTH_FUNC, &m_DepthFunc);
				glGetIntegerv(GL_POLYGON_MODE, m_PolygonMode);

				if (style == WireframeStyle::XRay) glDisable(GL_DEPTH_TEST);
				else {
					glEnable(GL_DEPTH_TEST);
					glDepthFunc(GL_LEQUAL);
					// Pulled toward the camera so the wires win over the surface they lie on
					glEnable(GL_POLYGON_OFFSET_LINE);
					glPolygonOffset(-1.0f, -1.0f);
				}
				glDepthMask(GL_FALSE);
				glDisable(GL_CULL_FACE);
				glEnable(GL_BLEND);
				glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
				glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
				glColorMaski(1, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);   // entity IDs stay pickable
			}

			~WireState() {
				glColorMaski(1, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
				glPolygonMode(GL_FRONT_AND_BACK, static_cast<GLenum>(m_PolygonMode[0]));
				glDisable(GL_POLYGON_OFFSET_LINE);
				glDepthFunc(static_cast<GLenum>(m_DepthFunc));
				glDepthMask(m_DepthWrite);
				Set(GL_DEPTH_TEST, m_DepthTest);
				Set(GL_BLEND, m_Blend);
				Set(GL_CULL_FACE, m_Cull);
			}

		private:
			static void Set(GLenum cap, GLboolean on) { if (on) glEnable(cap); else glDisable(cap); }

			GLboolean m_DepthTest, m_Blend, m_Cull, m_DepthWrite = GL_TRUE;
			GLint m_DepthFunc = GL_LESS;
			GLint m_PolygonMode[2] = { GL_FILL, GL_FILL };
		};
	}

	void Render(const std::vector<WireframeDraw>& draws, const glm::mat4& viewProjection, WireframeStyle style) {
		if (style == WireframeStyle::XRay) glClearBufferfv(GL_COLOR, 0, kXRayBackground);
		if (draws.empty() || !Ensure()) return;

		WireState state(style);
		const ViewFrustum frustum = ViewFrustum::FromViewProjection(viewProjection);
		s_Resources.Program->Bind();
		WireData data;
		data.ViewProjection = viewProjection;
		const glm::vec4 color = style == WireframeStyle::XRay ? kXRay : kOverlay;
		for (const WireframeDraw& draw : draws) {
			if (!draw.Mesh) continue;
			data.Model = draw.Transform;
			data.Color = draw.Selected ? kSelected : color;
			data.Skinned = draw.Mesh->IsSkinned() ? SkinningBuffer::Upload(draw.Bones) : 0;
			s_Resources.Buffer->SetData(&data, sizeof(WireData));
			for (const Ref<Mesh>& mesh : draw.Mesh->GetMeshes()) {
				// Skinned meshes deform beyond their bind-pose bounds: never culled
				if (!mesh->IsSkinned()) {
					glm::vec3 lo, hi;
					Mesh::TransformAABB(draw.Transform, mesh->GetAABBMin(), mesh->GetAABBMax(), lo, hi);
					if (!frustum.IntersectsAABB(lo, hi)) continue;
				}
				mesh->DrawGeometry();
			}
		}
	}

	void Shutdown() {
		s_Resources = {};
	}

}
