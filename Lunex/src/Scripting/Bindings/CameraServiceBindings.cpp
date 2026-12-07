#include "stpch.h"
#include "ScriptBindings.h"

#include <glm/gtc/constants.hpp>

// "Lunex.Cameras": CameraComponent (angles in degrees for scripts)

namespace Lunex::ScriptBindings {

	namespace {
		CameraComponent* CameraOf(void* handle) {
			Entity e = EntityOf(handle);
			return e && e.HasComponent<CameraComponent>() ? &e.GetComponent<CameraComponent>() : nullptr;
		}
		using Projection = SceneCamera::ProjectionType;
	}

	void BindCameraService() {
		static CameraService t{};
		t.Size = sizeof(CameraService);
		t.Has = [](void* e) { return CameraOf(e) != nullptr; };
		t.GetFieldOfView = [](void* e) { auto* c = CameraOf(e); return c ? glm::degrees(c->Camera.GetPerspectiveVerticalFOV()) : 0.0f; };
		t.SetFieldOfView = [](void* e, float degrees) { if (auto* c = CameraOf(e)) c->Camera.SetPerspectiveVerticalFOV(glm::radians(glm::clamp(degrees, 1.0f, 179.0f))); };
		t.GetClip = [](void* e, float* nearFar) {
			auto* c = CameraOf(e);
			const bool ortho = c && c->Camera.GetProjectionType() == Projection::Orthographic;
			nearFar[0] = !c ? 0.0f : ortho ? c->Camera.GetOrthographicNearClip() : c->Camera.GetPerspectiveNearClip();
			nearFar[1] = !c ? 0.0f : ortho ? c->Camera.GetOrthographicFarClip() : c->Camera.GetPerspectiveFarClip();
		};
		t.SetClip = [](void* e, float nearClip, float farClip) {
			auto* c = CameraOf(e);
			if (!c || farClip <= nearClip) return;
			if (c->Camera.GetProjectionType() == Projection::Orthographic) { c->Camera.SetOrthographicNearClip(nearClip); c->Camera.SetOrthographicFarClip(farClip); }
			else { c->Camera.SetPerspectiveNearClip(nearClip); c->Camera.SetPerspectiveFarClip(farClip); }
		};
		t.IsOrthographic = [](void* e) { auto* c = CameraOf(e); return c && c->Camera.GetProjectionType() == Projection::Orthographic; };
		t.SetOrthographic = [](void* e, bool ortho) { if (auto* c = CameraOf(e)) c->Camera.SetProjectionType(ortho ? Projection::Orthographic : Projection::Perspective); };
		t.GetOrthographicSize = [](void* e) { auto* c = CameraOf(e); return c ? c->Camera.GetOrthographicSize() : 0.0f; };
		t.SetOrthographicSize = [](void* e, float size) { if (auto* c = CameraOf(e); c && size > 0.0f) c->Camera.SetOrthographicSize(size); };
		t.IsPrimary = [](void* e) { auto* c = CameraOf(e); return c && c->Primary; };
		t.MakePrimary = [](void* e) {
			if (!CameraOf(e)) return;
			for (auto other : CurrentScene()->GetAllEntitiesWith<CameraComponent>())
				Entity{ other, CurrentScene() }.GetComponent<CameraComponent>().Primary = false;
			CameraOf(e)->Primary = true;
		};
		t.SetDepthOfField = [](void* e, bool enabled, float focusDistance, float fStop) {
			if (auto* c = CameraOf(e)) {
				c->DepthOfField = enabled;
				if (focusDistance > 0.0f) c->FocusDistance = focusDistance;
				if (fStop > 0.0f) c->FStop = fStop;
			}
		};
		t.GetPrimary = []() -> void* {
			Scene* scene = CurrentScene();
			Entity e = scene ? scene->GetPrimaryCameraEntity() : Entity{};
			return e ? HandleOf(e) : nullptr;
		};
		RegisterService("Lunex.Cameras", &t);
	}

}
