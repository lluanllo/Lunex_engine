#include "stpch.h"
#include "ScriptBindings.h"
#include "ScriptWarnings.h"
#include "Scene/Systems/UISystem.h"
#include "Scene/SaveGame.h"

// Game UI, save games, time scale and quitting, joints and cloth

namespace Lunex::ScriptBindings {

	void BindGameServices(GameServices& services) {
		// ---------------- Game services ----------------
		static auto uiOf = [](const char* name) -> UIElementComponent* { return name && CurrentScene() ? UISystem::Find(*CurrentScene(), name) : nullptr; };
		static auto canvasOf = [](const char* name) -> UICanvasComponent* {
			if (!name || !CurrentScene()) return nullptr;
			for (auto h : CurrentScene()->GetAllEntitiesWith<UICanvasComponent, TagComponent>()) {
				Entity e{ h, CurrentScene() };
				if (e.GetComponent<TagComponent>().Tag == name) return &e.GetComponent<UICanvasComponent>();
			}
			return nullptr;
		};
		static auto jointOf = [](void* entity) -> JointComponent* {
			Entity ent = EntityOf(entity);
			return ent && ent.HasComponent<JointComponent>() ? &ent.GetComponent<JointComponent>() : nullptr;
		};
		static auto uiFor = [](const char* name, const char* function) -> UIElementComponent* {
			UIElementComponent* u = uiOf(name);
			if (!u && name && CurrentScene()) WarnCall(function, "there is no interface element called", name);
			return u;
		};
		static constexpr const char* kNoJoint = "has no Joint component";
		services.UIWasClicked = [](const char* e) { auto* u = uiOf(e); return u && u->Clicked; };
		services.UIWasChanged = [](const char* e) { auto* u = uiOf(e); return u && u->Changed; };
		services.UIIsHovered = [](const char* e) { auto* u = uiOf(e); return u && u->Hovered; };
		services.UISetText = [](const char* e, const char* text) { if (auto* u = uiFor(e, "ui.SetText"); u && text) u->Text = text; };
		services.UIGetText = [](const char* e, char* out, int size) { auto* u = uiOf(e); return CopyText(u ? u->Text : std::string(), out, size); };
		services.UISetValue = [](const char* e, float v) { if (auto* u = uiFor(e, "ui.SetValue")) u->Value = v; };
		services.UIGetValue = [](const char* e) { auto* u = uiOf(e); return u ? u->Value : 0.0f; };
		services.UISetChecked = [](const char* e, bool v) { if (auto* u = uiFor(e, "ui.SetChecked")) u->Checked = v; };
		services.UIGetChecked = [](const char* e) { auto* u = uiOf(e); return u && u->Checked; };
		// An element, or a whole canvas
		services.UISetVisible = [](const char* e, bool v) {
			if (auto* u = uiOf(e)) { u->Visible = v; return; }
			if (auto* canvas = canvasOf(e)) { canvas->Visible = v; return; }
			if (e && CurrentScene()) WarnCall(v ? "ui.Show" : "ui.Hide", "there is no interface element or canvas called", e);
		};
		services.UIIsVisible = [](const char* e) {
			if (auto* u = uiOf(e)) return u->Visible;
			auto* canvas = canvasOf(e);
			return canvas && canvas->Visible;
		};
		services.UISetInteractable = [](const char* e, bool v) { if (auto* u = uiFor(e, "ui.SetInteractable")) u->Interactable = v; };
		services.UISetColor = [](const char* e, const float* c, bool text) { if (auto* u = uiFor(e, text ? "ui.SetTextColor" : "ui.SetColor"); u && c) (text ? u->TextColor : u->Color) = glm::vec4(c[0], c[1], c[2], c[3]); };
		services.UIPointerOver = [] { return UISystem::IsPointerOverUI(); };
		services.SaveGame = [](const char* slot) { return slot && CurrentScene() && SaveGame::Save(*CurrentScene(), slot); };
		services.LoadGame = [](const char* slot) { return slot && SaveGame::RequestLoad(slot); };
		services.SaveExists = [](const char* slot) { return slot && SaveGame::Exists(slot); };
		services.DeleteSave = [](const char* slot) { return slot && SaveGame::Delete(slot); };
		services.SetNumber = [](const char* key, double v) { if (key) SaveGame::SetNumber(key, v); };
		services.GetNumber = [](const char* key, double fallback) { return key ? SaveGame::GetNumber(key, fallback) : fallback; };
		services.SetString = [](const char* key, const char* v) { if (key && v) SaveGame::SetString(key, v); };
		services.GetString = [](const char* key, char* out, int size, const char* fallback) { return CopyText(key ? SaveGame::GetString(key, fallback ? fallback : "") : std::string(), out, size); };
		services.HasKey = [](const char* key) { return key && SaveGame::HasKey(key); };
		services.SetTimeScale = [](float scale) { Scene::SetTimeScale(scale); };
		services.GetTimeScale = [] { return Scene::GetTimeScale(); };
		services.QuitGame = [] { Scene::RequestQuit(); };
		services.JointIsBroken = [](void* e) { auto* j = jointOf(e); return j && j->Broken; };
		services.JointBrokeThisFrame = [](void* e) { auto* j = jointOf(e); return j && j->BrokeThisFrame; };
		services.BreakJoint = [](void* e) { if (auto* j = ComponentFor<JointComponent>(e, "BreakJoint", kNoJoint)) j->BreakRequested = true; };
		services.SetClothWind = [](void* entity, const float* w) {
			auto* cloth = ComponentFor<ClothComponent>(entity, "SetClothWind", "has no Cloth component");
			if (cloth && w) cloth->Wind = { w[0], w[1], w[2] };
		};

	}

}
