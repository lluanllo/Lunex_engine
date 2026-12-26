#include "stpch.h"
#include "BlueprintExec.h"

#include "Project/Project.h"
#include "Scene/Systems/BoneAttachmentSystem.h"
#include "Renderer/Style/StyleControl.h"
#include "Scene/Lighting/Light.h"

#include <glm/gtc/constants.hpp>

// Blueprint nodes for what is drawn: lights, cameras, 3D text, sprites, materials, animation.
// Angles are in degrees, as in the inspector.

namespace Lunex::Blueprint::Detail {

	namespace {
		using Projection = SceneCamera::ProjectionType;

		Light* LightOf(Entity e) {
			auto* l = Get<LightComponent>(e);
			return l ? l->LightInstance.get() : nullptr;
		}
		bool IsOrthographic(const CameraComponent& c) { return c.Camera.GetProjectionType() == Projection::Orthographic; }
	}

	void RegisterRenderingNodes(NodeRegistry& r) {
		auto action = [&](const char* type, const char* title, const char* category, float width, Pins inputs, Pins outputs, ActFn run) -> NodeTypeInfo& {
			return DefineAction(r, type, title, category, width, std::move(inputs), std::move(outputs), std::move(run));
		};
		auto pure = [&](const char* type, const char* title, const char* category, float width, Pins inputs, Pins outputs, ActFn run) -> NodeTypeInfo& {
			return DefinePure(r, type, title, category, width, std::move(inputs), std::move(outputs), std::move(run));
		};

		// ================ LIGHTS ================
		action("BP.SetLight", "Set Light", "Rendering", 170.0f, { Target(), P("Color", PinType::Color, glm::vec4(1.0f)), PF("Intensity", 1.0f), PF("Range", 10.0f) }, {}, [](Exec& x, const Node& n) {
			if (Light* l = LightOf(x.E(n))) { l->SetColor(glm::vec3(x.C(n, "Color"))); l->SetIntensity(x.F(n, "Intensity")); l->SetRange(x.F(n, "Range")); }
		});
		action("BP.SetLightIntensity", "Set Light Intensity", "Rendering", 180.0f, { Target(), PF("Intensity", 1.0f) }, {}, [](Exec& x, const Node& n) { if (Light* l = LightOf(x.E(n))) l->SetIntensity(x.F(n, "Intensity")); });
		pure("BP.GetLight", "Get Light", "Rendering", 160.0f, { Target() }, { P("Color", PinType::Color), P("Intensity", PinType::Float) }, [](Exec& x, const Node& n) {
			Light* l = LightOf(x.E(n));
			x.SetC(n, "Color", l ? glm::vec4(l->GetColor(), 1.0f) : glm::vec4(0.0f));
			x.SetF(n, "Intensity", l ? l->GetIntensity() : 0.0f);
		});
		action("BP.SetSpotCone", "Set Spot Cone", "Rendering", 170.0f, { Target(), PF("Inner", 20.0f, 0.0f, 90.0f), PF("Outer", 30.0f, 0.0f, 90.0f) }, {}, [](Exec& x, const Node& n) {
			if (Light* l = LightOf(x.E(n))) l->SetCone(x.F(n, "Inner"), x.F(n, "Outer"));
		}).Description = "Degrees; the inner one is never wider than the outer one";
		action("BP.SetLightShadows", "Set Light Shadows", "Rendering", 180.0f, { Target(), P("Cast", PinType::Bool, glm::vec4(1.0f)) }, {}, [](Exec& x, const Node& n) {
			if (Light* l = LightOf(x.E(n))) l->SetCastShadows(x.B(n, "Cast"));
		});
		{
			Pins outputs = { P("Type", PinType::Int), P("Range", PinType::Float), P("Inner", PinType::Float), P("Outer", PinType::Float), P("Shadows", PinType::Bool) };
			pure("BP.GetLightShape", "Get Light Shape", "Rendering", 170.0f, { Target() }, outputs, [](Exec& x, const Node& n) {
				Light* l = LightOf(x.E(n));
				x.SetF(n, "Type", l ? static_cast<float>(l->GetType()) : -1.0f);
				x.SetF(n, "Range", l ? l->GetRange() : 0.0f);
				x.SetF(n, "Inner", l ? l->GetInnerConeAngle() : 0.0f);
				x.SetF(n, "Outer", l ? l->GetOuterConeAngle() : 0.0f);
				x.SetB(n, "Shadows", l && l->GetCastShadows());
			}).Description = "Type: 0 directional, 1 point, 2 spot (-1: no light)";
		}

		// ================ CAMERAS ================
		action("BP.SetCamera", "Set Primary Camera", "Rendering", 180.0f, { Target() }, {}, [](Exec& x, const Node& n) { x.SceneRef->SetPrimaryCamera(x.E(n)); });
		pure("BP.GetPrimaryCamera", "Get Primary Camera", "Rendering", 180.0f, {}, { P("Camera", PinType::Entity) }, [](Exec& x, const Node& n) { x.SetE(n, "Camera", x.SceneRef->GetPrimaryCameraEntity()); });
		action("BP.SetDepthOfField", "Set Depth Of Field", "Rendering", 190.0f, { Target(), P("Enabled", PinType::Bool, glm::vec4(1.0f)), PF("Focus Distance", 10.0f, 0.0f, 10000.0f), PF("F-Stop", 2.8f, 0.05f, 64.0f) }, {}, [](Exec& x, const Node& n) {
			if (auto* c = Get<CameraComponent>(x.E(n))) { c->DepthOfField = x.B(n, "Enabled"); c->FocusDistance = x.F(n, "Focus Distance"); c->FStop = x.F(n, "F-Stop"); }
		});
		action("BP.SetFOV", "Set Camera FOV", "Rendering", 170.0f, { Target(), PF("FOV", 60.0f, 1.0f, 170.0f) }, {}, [](Exec& x, const Node& n) { if (auto* c = Get<CameraComponent>(x.E(n))) c->Camera.SetPerspectiveVerticalFOV(glm::radians(x.F(n, "FOV"))); });
		action("BP.SetCameraClip", "Set Camera Clip", "Rendering", 180.0f, { Target(), PF("Near", 0.1f, 0.001f, 100.0f), PF("Far", 1000.0f, 1.0f, 100000.0f) }, {}, [](Exec& x, const Node& n) {
			auto* c = Get<CameraComponent>(x.E(n));
			const float nearClip = x.F(n, "Near"), farClip = x.F(n, "Far");
			if (!c || farClip <= nearClip) return;
			if (IsOrthographic(*c)) { c->Camera.SetOrthographicNearClip(nearClip); c->Camera.SetOrthographicFarClip(farClip); }
			else { c->Camera.SetPerspectiveNearClip(nearClip); c->Camera.SetPerspectiveFarClip(farClip); }
		}).Description = "Of the projection the camera uses now";
		action("BP.SetCameraProjection", "Set Camera Projection", "Rendering", 200.0f, { Target(), P("Orthographic", PinType::Bool), PF("Size", 10.0f, 0.01f, 1000.0f) }, {}, [](Exec& x, const Node& n) {
			auto* c = Get<CameraComponent>(x.E(n));
			if (!c) return;
			c->Camera.SetProjectionType(x.B(n, "Orthographic") ? Projection::Orthographic : Projection::Perspective);
			if (x.F(n, "Size") > 0.0f) c->Camera.SetOrthographicSize(x.F(n, "Size"));
		}).Description = "Size: height the orthographic view covers";
		{
			Pins outputs = { P("FOV", PinType::Float), P("Near", PinType::Float), P("Far", PinType::Float), P("Orthographic", PinType::Bool), P("Size", PinType::Float), P("Primary", PinType::Bool) };
			pure("BP.GetCamera", "Get Camera", "Rendering", 160.0f, { Target() }, outputs, [](Exec& x, const Node& n) {
				auto* c = Get<CameraComponent>(x.E(n));
				const bool ortho = c && IsOrthographic(*c);
				x.SetF(n, "FOV", c ? glm::degrees(c->Camera.GetPerspectiveVerticalFOV()) : 0.0f);
				x.SetF(n, "Near", !c ? 0.0f : ortho ? c->Camera.GetOrthographicNearClip() : c->Camera.GetPerspectiveNearClip());
				x.SetF(n, "Far", !c ? 0.0f : ortho ? c->Camera.GetOrthographicFarClip() : c->Camera.GetPerspectiveFarClip());
				x.SetB(n, "Orthographic", ortho);
				x.SetF(n, "Size", c ? c->Camera.GetOrthographicSize() : 0.0f);
				x.SetB(n, "Primary", c && c->Primary);
			});
		}

		// ================ TEXT AND SPRITES ================
		action("BP.SetText", "Set 3D Text", "Rendering", 180.0f, { Target(), Str("Text", "Text") }, {}, [](Exec& x, const Node& n) { if (auto* t = Get<TextComponent>(x.E(n))) t->Text = x.S(n, "Text"); });
		action("BP.SetTextStyle", "Set 3D Text Style", "Rendering", 190.0f, { Target(), P("Color", PinType::Color, glm::vec4(1.0f)), PF("Size", 1.0f, 0.01f, 100.0f) }, {}, [](Exec& x, const Node& n) {
			if (auto* t = Get<TextComponent>(x.E(n))) { t->Color = x.C(n, "Color"); if (x.F(n, "Size") > 0.0f) t->Size = x.F(n, "Size"); }
		});
		pure("BP.GetText", "Get 3D Text", "Rendering", 170.0f, { Target() }, { P("Text", PinType::String), P("Color", PinType::Color), P("Size", PinType::Float) }, [](Exec& x, const Node& n) {
			auto* t = Get<TextComponent>(x.E(n));
			x.SetS(n, "Text", t ? t->Text : std::string());
			x.SetC(n, "Color", t ? t->Color : glm::vec4(0.0f));
			x.SetF(n, "Size", t ? t->Size : 0.0f);
		});
		action("BP.SetSprite", "Set Sprite", "Rendering", 170.0f, { Target(), P("Color", PinType::Color, glm::vec4(1.0f)), PF("Tiling", 1.0f, 0.01f, 100.0f) }, {}, [](Exec& x, const Node& n) {
			if (auto* s = Get<SpriteRendererComponent>(x.E(n))) { s->Color = x.C(n, "Color"); s->TilingFactor = x.F(n, "Tiling"); }
		});
		pure("BP.GetSprite", "Get Sprite", "Rendering", 160.0f, { Target() }, { P("Color", PinType::Color), P("Tiling", PinType::Float) }, [](Exec& x, const Node& n) {
			auto* s = Get<SpriteRendererComponent>(x.E(n));
			x.SetC(n, "Color", s ? s->Color : glm::vec4(0.0f));
			x.SetF(n, "Tiling", s ? s->TilingFactor : 0.0f);
		});

		// ================ SHADERS OF THE IMAGE ================
		action("BP.SetStyleValue", "Set Style Value", "Rendering", 200.0f, { Str("Shader", ""), Str("Name", "Amount"), PF("Value", 1.0f) }, {}, [](Exec& x, const Node& n) {
			if (auto* style = StyleControl::Find(*x.SceneRef, x.Self)) StyleControl::SetValue(*style, x.S(n, "Shader"), x.S(n, "Name"), glm::vec4(x.F(n, "Value")));
		}).Description = "A value of the shaders of the image (Render Style), by the name of its uniform. Shader: its file name; empty, every one that has it";
		action("BP.SetStyleColor", "Set Style Color", "Rendering", 200.0f, { Str("Shader", ""), Str("Name", "Tint"), P("Value", PinType::Color, glm::vec4(1.0f)) }, {}, [](Exec& x, const Node& n) {
			if (auto* style = StyleControl::Find(*x.SceneRef, x.Self)) StyleControl::SetValue(*style, x.S(n, "Shader"), x.S(n, "Name"), x.C(n, "Value"));
		}).Description = "The same for a colour, or a vector";
		pure("BP.GetStyleValue", "Get Style Value", "Rendering", 200.0f, { Str("Shader", ""), Str("Name", "Amount") }, { P("Value", PinType::Float), P("Vector", PinType::Vec3) }, [](Exec& x, const Node& n) {
			auto* style = StyleControl::Find(*x.SceneRef, x.Self);
			const glm::vec4 v = style ? StyleControl::GetValue(*style, x.S(n, "Shader"), x.S(n, "Name")) : glm::vec4(0.0f);
			x.SetF(n, "Value", v.x);
			x.SetV(n, "Vector", glm::vec3(v));
		});
		action("BP.EnableEffect", "Enable Image Effect", "Rendering", 210.0f, { Str("Shader", "Shaders/Outline.lushader"), P("On", PinType::Bool, glm::vec4(1.0f)) }, {}, [](Exec& x, const Node& n) {
			StyleControl::Enable(StyleControl::FindOrMake(*x.SceneRef, x.Self), x.S(n, "Shader"), x.B(n, "On"));
		}).Description = "An effect shader over the image. The path of one that is not in the Render Style adds it";
		action("BP.SetStyleLighting", "Set Style Lighting", "Rendering", 210.0f, { Str("Shader", "Shaders/Cartoon.lushader") }, {}, [](Exec& x, const Node& n) {
			StyleControl::SetLighting(StyleControl::FindOrMake(*x.SceneRef, x.Self), x.S(n, "Shader"));
		}).Description = "The lighting shader of the scene. Empty: the light of the engine";

		// ================ MATERIALS ================
		action("BP.SetMaterial", "Set Material", "Material", 190.0f, { Target(), Str("Material", "Materials/New.lumat") }, {}, [](Exec& x, const Node& n) { if (auto* m = Get<MaterialComponent>(x.E(n))) m->SetMaterialAsset(Project::ResolveAssetPath(x.S(n, "Material"))); });
		action("BP.SetEmission", "Set Emission", "Material", 180.0f, { Target(), P("Color", PinType::Color, glm::vec4(1.0f)), PF("Strength", 1.0f) }, {}, [](Exec& x, const Node& n) {
			if (auto* m = UniqueMaterial(x.E(n))) {
				m->SetEmissionColor(glm::vec3(x.C(n, "Color")), true);
				m->SetEmissionIntensity(x.F(n, "Strength"), true);
				m->SetGraphParameter("Emission Color", x.C(n, "Color"));
				m->SetGraphParameter("Emission Strength", glm::vec4(x.F(n, "Strength")));
			}
		});

		// ================ ANIMATION ================
		action("BP.SetAnimationSpeed", "Set Animation Speed", "Animation", 190.0f, { Target(), PF("Speed", 1.0f) }, {}, [](Exec& x, const Node& n) { if (auto* a = Get<AnimatorComponent>(x.E(n))) a->Speed = x.F(n, "Speed"); });
		action("BP.HideBone", "Hide Bone", "Animation", 180.0f, { Target(), Str("Bone", "Head"), P("Hide", PinType::Bool, glm::vec4(1.0f)) }, {}, [](Exec& x, const Node& n) { if (auto* a = Get<AnimatorComponent>(x.E(n))) a->HideBone(x.S(n, "Bone"), x.B(n, "Hide")); }).Description =
			"Stops drawing a bone and all that hangs from it: the skin closes on the joint";
		action("BP.AttachToBone", "Attach To Bone", "Animation", 200.0f, { Target(), P("To", PinType::Entity), Str("Bone", "hand_r"), P("Offset", PinType::Vec3), P("Rotation", PinType::Vec3), P("Keep Place", PinType::Bool) }, {}, [](Exec& x, const Node& n) {
			Entity e = x.E(n), to = x.E(n, "To");
			glm::mat4 at;
			if (!e || !to || e == to || !BoneAttachmentSystem::BoneInWorld(to, x.S(n, "Bone"), at)) return;
			auto& c = e.AddOrReplaceComponent<BoneAttachmentComponent>();
			c.Target = to.GetUUID();
			c.Bone = x.S(n, "Bone");
			c.Offset = x.V3(n, "Offset");
			c.Rotation = glm::radians(x.V3(n, "Rotation"));
			if (x.B(n, "Keep Place")) BoneAttachmentSystem::KeepPlace(e);
		}).Description = "Target goes with a bone of To from now on: a weapon in a hand. Rotation in degrees. Keep Place: from where it is now";
		action("BP.ReleaseFromBone", "Release From Bone", "Animation", 180.0f, { Target() }, {}, [](Exec& x, const Node& n) {
			if (Entity e = x.E(n); e && e.HasComponent<BoneAttachmentComponent>()) e.RemoveComponent<BoneAttachmentComponent>();
		}).Description = "It stops going with a bone, and stays where it is";
		pure("BP.GetAnimation", "Get Animation", "Animation", 160.0f, { Target() }, { P("Playing", PinType::Bool), P("Clip", PinType::Int), P("Time", PinType::Float) }, [](Exec& x, const Node& n) {
			auto* a = Get<AnimatorComponent>(x.E(n));
			x.SetB(n, "Playing", a && a->Playing); x.SetF(n, "Clip", a ? static_cast<float>(a->ClipIndex) : -1.0f); x.SetF(n, "Time", a ? a->Time : 0.0f);
		});
	}

}
