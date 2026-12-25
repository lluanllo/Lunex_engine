#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"

#include <glm/gtc/constants.hpp>

// "Lunex.Cameras": CameraComponent (angles in degrees for scripts)

namespace Lunex::ScriptBindings {

	namespace {
		CameraComponent* CameraOf(void* handle) {
			Entity e = EntityOf(handle);
			return e && e.HasComponent<CameraComponent>() ? &e.GetComponent<CameraComponent>() : nullptr;
		}
		CameraComponent* CameraFor(void* handle, const char* function) {
			return ComponentFor<CameraComponent>(handle, function, "has no Camera component");
		}
		using Projection = SceneCamera::ProjectionType;
	}

	void BindCameraService() {
		static CameraService t{};
		t.Size = sizeof(CameraService);
		t.Has = [](void* e) { return CameraOf(e) != nullptr; };
		t.GetFieldOfView = [](void* e) { auto* c = CameraOf(e); return c ? glm::degrees(c->Camera.GetPerspectiveVerticalFOV()) : 0.0f; };
		t.SetFieldOfView = [](void* e, float degrees) { if (auto* c = CameraFor(e, "camera.SetFieldOfView")) c->Camera.SetPerspectiveVerticalFOV(glm::radians(glm::clamp(degrees, 1.0f, 179.0f))); };
		t.GetClip = [](void* e, float* nearFar) {
			auto* c = CameraOf(e);
			const bool ortho = c && c->Camera.GetProjectionType() == Projection::Orthographic;
			nearFar[0] = !c ? 0.0f : ortho ? c->Camera.GetOrthographicNearClip() : c->Camera.GetPerspectiveNearClip();
			nearFar[1] = !c ? 0.0f : ortho ? c->Camera.GetOrthographicFarClip() : c->Camera.GetPerspectiveFarClip();
		};
		t.SetClip = [](void* e, float nearClip, float farClip) {
			auto* c = CameraFor(e, "camera.SetClip");
			if (!c) return;
			if (farClip <= nearClip) { Warn("camera.SetClip", e, "was given a far distance that is not beyond the near one"); return; }
			if (c->Camera.GetProjectionType() == Projection::Orthographic) { c->Camera.SetOrthographicNearClip(nearClip); c->Camera.SetOrthographicFarClip(farClip); }
			else { c->Camera.SetPerspectiveNearClip(nearClip); c->Camera.SetPerspectiveFarClip(farClip); }
		};
		t.IsOrthographic = [](void* e) { auto* c = CameraOf(e); return c && c->Camera.GetProjectionType() == Projection::Orthographic; };
		t.SetOrthographic = [](void* e, bool ortho) { if (auto* c = CameraFor(e, "camera.SetOrthographic")) c->Camera.SetProjectionType(ortho ? Projection::Orthographic : Projection::Perspective); };
		t.GetOrthographicSize = [](void* e) { auto* c = CameraOf(e); return c ? c->Camera.GetOrthographicSize() : 0.0f; };
		t.SetOrthographicSize = [](void* e, float size) {
			auto* c = CameraFor(e, "camera.SetOrthographicSize");
			if (!c) return;
			if (size > 0.0f) c->Camera.SetOrthographicSize(size);
			else Warn("camera.SetOrthographicSize", e, "was given a size that is not above 0");
		};
		t.IsPrimary = [](void* e) { auto* c = CameraOf(e); return c && c->Primary; };
		t.MakePrimary = [](void* e) { if (CameraFor(e, "camera.MakePrimary")) CurrentScene()->SetPrimaryCamera(EntityOf(e)); };
		t.SetDepthOfField = [](void* e, bool enabled, float focusDistance, float fStop) {
			if (auto* c = CameraFor(e, "camera.SetDepthOfField")) {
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
