#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"
#include "Core/Input.h"
#include "Scene/Systems/CharacterSystem3D.h"

// Character controllers and the locked mouse of first person cameras

namespace Lunex::ScriptBindings {

	void BindCharacters(GameServices& services) {
		static auto characterOf = [](void* handle) -> CharacterController3DComponent* {
			Entity e = EntityOf(handle);
			return e && e.HasComponent<CharacterController3DComponent>() ? &e.GetComponent<CharacterController3DComponent>() : nullptr;
		};
		static constexpr const char* kNone = "has no Character Controller component";
		static auto characterFor = [](void* handle, const char* function) {
			return ComponentFor<CharacterController3DComponent>(handle, function, kNone);
		};
		services.CharacterMove = [](void* handle, const float* xyz, float speed) {
			auto* c = characterFor(handle, "character.Move");
			if (!c || !xyz) return;
			const float l = std::sqrt(xyz[0] * xyz[0] + xyz[2] * xyz[2]);
			c->MoveInput = glm::vec3(xyz[0], 0.0f, xyz[2]) * ((speed > 0.0f ? speed : c->MoveSpeed) / std::max(l, 1.0f));
		};
		services.CharacterJump = [](void* handle, float speed) { if (auto* c = characterFor(handle, "character.Jump")) c->JumpRequest = speed > 0.0f ? speed : c->JumpForce; };
		services.CharacterIsGrounded = [](void* handle) { auto* c = characterOf(handle); return c && c->IsGrounded; };
		services.CharacterGetVelocity = [](void* handle, float* xyz) {
			auto* c = characterOf(handle);
			for (int i = 0; i < 3; i++) xyz[i] = c ? c->Velocity[i] : 0.0f;
		};
		// (false with the component: there is no room)
		services.CharacterSetHeight = [](void* handle, float height) {
			return characterFor(handle, "character.SetHeight") && CharacterSystem3D::SetHeight(EntityOf(handle), height);
		};
		services.CharacterSetVelocity = [](void* handle, const float* xyz) { if (auto* c = characterFor(handle, "character.SetVelocity"); c && xyz) CharacterSystem3D::SetVelocity(*c, { xyz[0], xyz[1], xyz[2] }); };
		services.CharacterSetGravityScale = [](void* handle, float scale) { if (auto* c = characterFor(handle, "character.SetGravityScale")) c->GravityScale = scale; };
		services.InputEdge = [](int kind, int code, int state) {
			if (code < 0) return false;
			if (kind == 1) return state ? Input::WasMouseButtonPressed(static_cast<MouseCode>(code)) : Input::WasMouseButtonReleased(static_cast<MouseCode>(code));
			return state ? Input::WasKeyPressed(static_cast<KeyCode>(code)) : Input::WasKeyReleased(static_cast<KeyCode>(code));
		};
		services.LockMouse = [](bool locked) { Input::SetCursorLocked(locked); };
		services.IsMouseLocked = [] { return Input::IsCursorLocked(); };
		services.GetMouseDelta = [](float* x, float* y) { const auto [dx, dy] = Input::GetMouseDelta(); *x = Input::IsCursorLocked() ? dx : 0.0f; *y = Input::IsCursorLocked() ? dy : 0.0f; };
		services.GetMouseWheel = [](float* x, float* y) { const auto [wx, wy] = Input::GetMouseWheel(); *x = wx; *y = wy; };
	}

}
