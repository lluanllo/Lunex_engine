#include "stpch.h"
#include "SequenceProperties.h"

#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Scene/Systems/UISystem.h"

#include <glm/glm.hpp>

namespace Lunex::Cinematics {

	namespace {
		using Def = PropertyDef;
		using Kind = PropertyDef::Kind;

		template<typename T>
		std::function<bool(Entity)> Having() { return [](Entity e) { return e && e.HasComponent<T>(); }; }

		// A number of a component; `access` gives where it is (null: not now)
		template<typename T>
		Def Number(const char* name, const char* group, std::function<float*(T&)> access, float step = 0.05f, float min = 0.0f, float max = 0.0f) {
			Def d;
			d.Name = name; d.Group = group; d.Channels = { "Value" };
			d.Step = step; d.Min = min; d.Max = max;
			d.Has = Having<T>();
			d.Get = [access](Entity e, const std::string&, float* out) { const float* v = access(e.GetComponent<T>()); if (v) out[0] = *v; return v != nullptr; };
			d.Set = [access](Entity e, const std::string&, const float* in) { if (float* v = access(e.GetComponent<T>())) *v = in[0]; };
			return d;
		}

		// 2 to 4 numbers in a row
		template<typename T>
		Def Vector(const char* name, const char* group, std::vector<const char*> channels, std::function<float*(T&)> access, float step = 0.05f) {
			Def d = Number<T>(name, group, access, step);
			d.Channels = std::move(channels);
			const int n = d.Count();
			d.Get = [access, n](Entity e, const std::string&, float* out) { const float* v = access(e.GetComponent<T>()); for (int i = 0; v && i < n; i++) out[i] = v[i]; return v != nullptr; };
			d.Set = [access, n](Entity e, const std::string&, const float* in) { float* v = access(e.GetComponent<T>()); for (int i = 0; v && i < n; i++) v[i] = in[i]; };
			return d;
		}

		template<typename T>
		Def Switch(const char* name, const char* group, std::function<bool*(T&)> access) {
			Def d;
			d.Name = name; d.Group = group; d.Channels = { "On" }; d.What = Kind::Switch;
			d.Has = Having<T>();
			d.Get = [access](Entity e, const std::string&, float* out) { out[0] = *access(e.GetComponent<T>()) ? 1.0f : 0.0f; return true; };
			d.Set = [access](Entity e, const std::string&, const float* in) { *access(e.GetComponent<T>()) = in[0] >= 0.5f; };
			return d;
		}

		// Through functions, for what is not a plain field
		template<typename T>
		Def Custom(const char* name, const char* group, std::vector<const char*> channels, std::function<void(T&, float*)> get, std::function<void(T&, const float*)> set, float step = 0.05f) {
			Def d;
			d.Name = name; d.Group = group; d.Channels = std::move(channels); d.Step = step;
			d.Has = Having<T>();
			d.Get = [get](Entity e, const std::string&, float* out) { get(e.GetComponent<T>(), out); return true; };
			d.Set = [set](Entity e, const std::string&, const float* in) { set(e.GetComponent<T>(), in); };
			return d;
		}

		Def Color(Def d) { d.What = Kind::Color; d.Step = 0.01f; return d; }
		Def Range(Def d, float min, float max) { d.Min = min; d.Max = max; return d; }

		Def Screen(const char* name, std::vector<const char*> channels, std::vector<float> usual, std::function<void(ScreenState&, const float*)> set, float max = 1.0f) {
			Def d;
			d.Name = name; d.Channels = std::move(channels); d.Usual = std::move(usual); d.SetScreen = std::move(set);
			d.Step = 0.01f; d.Max = max;
			return d;
		}

		std::vector<Def> Build() {
			std::vector<Def> all;
			const std::vector<const char*> xyz = { "X", "Y", "Z" }, rgb = { "R", "G", "B" }, rgba = { "R", "G", "B", "A" };

			// ---- The entity
			all.push_back(Vector<TransformComponent>("Position", "Transform", xyz, [](TransformComponent& c) { return &c.Translation.x; }));
			all.push_back(Custom<TransformComponent>("Rotation", "Transform", xyz,
				[](TransformComponent& c, float* out) { for (int i = 0; i < 3; i++) out[i] = glm::degrees(c.Rotation[i]); },
				[](TransformComponent& c, const float* in) { for (int i = 0; i < 3; i++) c.Rotation[i] = glm::radians(in[i]); }, 0.5f));
			all.push_back(Vector<TransformComponent>("Scale", "Transform", xyz, [](TransformComponent& c) { return &c.Scale.x; }, 0.02f));
			{
				Def d;
				d.Name = "Visible"; d.Group = "Transform"; d.Channels = { "On" }; d.What = Kind::Switch;
				d.Has = Having<TransformComponent>();
				// As the game sees it. out[1] (not a channel) remembers a hide that is only for editing, so that
				// the preview of the editor gives it back when it restores what it changed
				d.Get = [](Entity e, const std::string&, float* out) {
					const bool has = e.HasComponent<HiddenComponent>();
					const bool inGame = has && e.GetComponent<HiddenComponent>().InGame;
					out[0] = inGame ? 0.0f : 1.0f;
					out[1] = has && !inGame ? 1.0f : 0.0f;
					return true;
				};
				d.Set = [](Entity e, const std::string&, const float* in) {
					Scene& scene = *e.GetScene();
					if (in[0] < 0.5f) scene.SetHidden(e, true);
					else if (in[1] > 0.5f) scene.SetHidden(e, true, false);
					// (what is hidden only while editing is visible for the game already, and stays)
					else if (e.HasComponent<HiddenComponent>() && e.GetComponent<HiddenComponent>().InGame) scene.SetHidden(e, false);
				};
				all.push_back(d);
			}

			// (with its Mode in Held: a camera on a rail, a train, a lift)
			all.push_back(Number<RouteComponent>("Place on Curve", "Route", [](RouteComponent& c) { return &c.Start; }, 0.005f, 0.0f, 1.0f));
			all.push_back(Number<RouteComponent>("Route Speed", "Route", [](RouteComponent& c) { return &c.Speed; }, 0.05f, 0.0f, 1000.0f));

			// ---- Camera
			using Cam = CameraComponent;
			all.push_back(Range(Custom<Cam>("Field of View", "Camera", { "Degrees" },
				[](Cam& c, float* out) { out[0] = glm::degrees(c.Camera.GetPerspectiveVerticalFOV()); },
				[](Cam& c, const float* in) { c.Camera.SetPerspectiveVerticalFOV(glm::radians(glm::clamp(in[0], 1.0f, 175.0f))); }, 0.2f), 1.0f, 175.0f));
			all.push_back(Switch<Cam>("Depth of Field", "Camera", [](Cam& c) { return &c.DepthOfField; }));
			all.push_back(Number<Cam>("Focus Distance", "Camera", [](Cam& c) { return &c.FocusDistance; }, 0.05f, 0.01f, 10000.0f));
			all.push_back(Number<Cam>("F-Stop", "Camera", [](Cam& c) { return &c.FStop; }, 0.05f, 0.1f, 64.0f));
			all.push_back(Range(Custom<Cam>("Orthographic Size", "Camera", { "Value" },
				[](Cam& c, float* out) { out[0] = c.Camera.GetOrthographicSize(); },
				[](Cam& c, const float* in) { c.Camera.SetOrthographicSize(std::max(in[0], 0.01f)); }), 0.01f, 10000.0f));

			// ---- Light
			using L = LightComponent;
			all.push_back(Range(Custom<L>("Light Intensity", "Light", { "Value" }, [](L& c, float* out) { out[0] = c.GetIntensity(); }, [](L& c, const float* in) { c.SetIntensity(std::max(in[0], 0.0f)); }), 0.0f, 100000.0f));
			all.push_back(Color(Custom<L>("Light Color", "Light", rgb, [](L& c, float* out) { for (int i = 0; i < 3; i++) out[i] = c.GetColor()[i]; }, [](L& c, const float* in) { c.SetColor({ in[0], in[1], in[2] }); })));
			all.push_back(Range(Custom<L>("Light Range", "Light", { "Value" }, [](L& c, float* out) { out[0] = c.GetRange(); }, [](L& c, const float* in) { c.SetRange(std::max(in[0], 0.0f)); }), 0.0f, 100000.0f));
			all.push_back(Range(Custom<L>("Light Cone", "Light", { "Inner", "Outer" },
				[](L& c, float* out) { out[0] = c.GetInnerConeAngle(); out[1] = c.GetOuterConeAngle(); },
				[](L& c, const float* in) { c.SetInnerConeAngle(in[0]); c.SetOuterConeAngle(std::max(in[1], in[0])); }, 0.2f), 0.0f, 89.0f));

			// ---- Material (of this entity only)
			using M = MaterialComponent;
			all.push_back(Color(Custom<M>("Material Color", "Material", rgba,
				[](M& c, float* out) { const glm::vec4 v = c.Instance ? c.Instance->GetAlbedo() : glm::vec4(1.0f); for (int i = 0; i < 4; i++) out[i] = v[i]; },
				[](M& c, const float* in) { if (c.Instance) c.Instance->SetAlbedo({ in[0], in[1], in[2], in[3] }, true); })));
			all.push_back(Range(Custom<M>("Metallic", "Material", { "Value" }, [](M& c, float* out) { out[0] = c.Instance ? c.Instance->GetMetallic() : 0.0f; },
				[](M& c, const float* in) { if (c.Instance) c.Instance->SetMetallic(glm::clamp(in[0], 0.0f, 1.0f), true); }, 0.01f), 0.0f, 1.0f));
			all.push_back(Range(Custom<M>("Roughness", "Material", { "Value" }, [](M& c, float* out) { out[0] = c.Instance ? c.Instance->GetRoughness() : 0.5f; },
				[](M& c, const float* in) { if (c.Instance) c.Instance->SetRoughness(glm::clamp(in[0], 0.0f, 1.0f), true); }, 0.01f), 0.0f, 1.0f));
			all.push_back(Color(Custom<M>("Emission Color", "Material", rgb,
				[](M& c, float* out) { const glm::vec3 v = c.Instance ? c.Instance->GetEmissionColor() : glm::vec3(0.0f); for (int i = 0; i < 3; i++) out[i] = v[i]; },
				[](M& c, const float* in) { if (c.Instance) c.Instance->SetEmissionColor({ in[0], in[1], in[2] }, true); })));
			all.push_back(Range(Custom<M>("Emission Strength", "Material", { "Value" }, [](M& c, float* out) { out[0] = c.Instance ? c.Instance->GetEmissionIntensity() : 0.0f; },
				[](M& c, const float* in) { if (c.Instance) c.Instance->SetEmissionIntensity(std::max(in[0], 0.0f), true); }), 0.0f, 100000.0f));
			{
				// A parameter of its node graph ("Glow")
				Def d;
				d.Name = "Material Parameter"; d.Group = "Material"; d.Channels = rgba; d.NeedsParam = true;
				d.Has = Having<M>();
				d.Get = [](Entity e, const std::string& param, float* out) {
					const auto& m = e.GetComponent<M>().Instance;
					glm::vec4 v(0.0f);
					if (!m || !m->GetGraphParameter(param, v)) return false;
					for (int i = 0; i < 4; i++) out[i] = v[i];
					return true;
				};
				d.Set = [](Entity e, const std::string& param, const float* in) { if (const auto& m = e.GetComponent<M>().Instance) m->SetGraphParameter(param, { in[0], in[1], in[2], in[3] }); };
				d.Params = [](Entity e) {
					std::vector<std::string> names;
					if (const auto& m = e.GetComponent<M>().Instance) for (const auto& [name, value] : m->GetGraphParameters()) names.push_back(name);
					std::sort(names.begin(), names.end());
					return names;
				};
				all.push_back(d);
			}

			// ---- Animation
			{
				Def d;
				d.Name = "Shape Key"; d.Group = "Animation"; d.Channels = { "Value" }; d.NeedsParam = true; d.Step = 0.01f;
				d.Has = Having<ShapeKeysComponent>();
				d.Get = [](Entity e, const std::string& param, float* out) {
					const auto& c = e.GetComponent<ShapeKeysComponent>();
					const int i = c.Find(param);
					if (i >= 0) out[0] = c.Keys[static_cast<size_t>(i)].Value;
					return i >= 0;
				};
				d.Set = [](Entity e, const std::string& param, const float* in) { e.GetComponent<ShapeKeysComponent>().SetValue(param, in[0]); };
				d.Params = [](Entity e) {
					std::vector<std::string> names;
					for (const auto& key : e.GetComponent<ShapeKeysComponent>().Keys) names.push_back(key.Name);
					return names;
				};
				all.push_back(d);

				d.Name = "Anim Parameter"; d.Step = 0.02f; d.Live = true;
				d.Has = [](Entity e) { return e && e.HasComponent<AnimatorComponent>() && !e.GetComponent<AnimatorComponent>().Graph.empty(); };
				d.Get = [](Entity e, const std::string& param, float* out) { out[0] = e.GetComponent<AnimatorComponent>().GetParameter(param); return true; };
				d.Set = [](Entity e, const std::string& param, const float* in) { e.GetComponent<AnimatorComponent>().SetParameter(param, in[0]); };
				d.Params = [](Entity e) {
					std::vector<std::string> names;
					if (const auto& run = e.GetComponent<AnimatorComponent>().GraphRun.Instance; run && run->Document())
						for (const auto& p : run->Document()->Parameters) names.push_back(p.Name);
					return names;
				};
				all.push_back(d);
			}
			all.push_back(Number<AnimatorComponent>("Animation Speed", "Animation", [](AnimatorComponent& c) { return &c.Speed; }, 0.02f));

			// ---- Sound
			all.push_back(Number<AudioSourceComponent>("Sound Volume", "Sound", [](AudioSourceComponent& c) { return &c.Volume; }, 0.01f, 0.0f, 4.0f));
			all.push_back(Number<AudioSourceComponent>("Sound Pitch", "Sound", [](AudioSourceComponent& c) { return &c.Pitch; }, 0.01f, 0.01f, 8.0f));

			// ---- Particles, smoke
			all.push_back(Number<ParticleSystemComponent>("Particle Rate", "Particles", [](ParticleSystemComponent& c) { return &c.Rate; }, 0.5f, 0.0f, 100000.0f));
			all.push_back(Switch<ParticleSystemComponent>("Particles Playing", "Particles", [](ParticleSystemComponent& c) { return &c.Playing; }));
			all.back().Live = true;

			// ---- Fire, smoke
			all.push_back(Switch<GasSourceComponent>("Gas Source On", "Fire and Smoke", [](GasSourceComponent& c) { return &c.Enabled; }));
			all.push_back(Number<GasSourceComponent>("Fuel", "Fire and Smoke", [](GasSourceComponent& c) { return &c.Fuel; }, 0.02f, 0.0f, 100.0f));
			all.push_back(Number<GasSourceComponent>("Gas Temperature", "Fire and Smoke", [](GasSourceComponent& c) { return &c.Temperature; }, 0.02f, 0.0f, 10.0f));
			all.push_back(Number<GasSourceComponent>("Smoke", "Fire and Smoke", [](GasSourceComponent& c) { return &c.Smoke; }, 0.02f, 0.0f, 100.0f));
			all.push_back(Number<GasDomainComponent>("Gas Speed", "Fire and Smoke", [](GasDomainComponent& c) { return &c.TimeScale; }, 0.02f, 0.0f, 10.0f));
			all.push_back(Vector<GasDomainComponent>("Gas Wind", "Fire and Smoke", xyz, [](GasDomainComponent& c) { return &c.Wind.x; }));
			all.push_back(Color(Vector<GasDomainComponent>("Smoke Color", "Fire and Smoke", rgb, [](GasDomainComponent& c) { return &c.SmokeColor.x; })));
			all.push_back(Number<GasDomainComponent>("Fire Brightness", "Fire and Smoke", [](GasDomainComponent& c) { return &c.FireIntensity; }, 0.05f, 0.0f, 100.0f));
			all.push_back(Number<VolumeComponent>("Volume Density", "Fire and Smoke", [](VolumeComponent& c) { return &c.Density; }, 0.02f, 0.0f, 1000.0f));
			all.push_back(Color(Vector<VolumeComponent>("Volume Color", "Fire and Smoke", rgb, [](VolumeComponent& c) { return &c.Color.x; })));

			// ---- Water
			all.push_back(Number<WaterComponent>("Water Speed", "Water", [](WaterComponent& c) { return &c.Speed; }, 0.05f, 0.0f, 100.0f));
			all.push_back(Number<WaterComponent>("Water Waves", "Water", [](WaterComponent& c) { return &c.Waves; }, 0.005f, 0.0f, 10.0f));
			all.push_back(Color(Vector<WaterComponent>("Water Color", "Water", rgb, [](WaterComponent& c) { return &c.Color.x; })));
			all.push_back(Number<WaterComponent>("Water Clarity", "Water", [](WaterComponent& c) { return &c.Clarity; }, 0.05f, 0.01f, 1000.0f));
			all.push_back(Number<WaterComponent>("Water Foam", "Water", [](WaterComponent& c) { return &c.Foam; }, 0.02f, 0.0f, 10.0f));

			all.push_back(Number<DecalComponent>("Decal Opacity", "Rendering", [](DecalComponent& c) { return &c.Tint.a; }, 0.01f, 0.0f, 1.0f));
			all.push_back(Color(Vector<DecalComponent>("Decal Color", "Rendering", rgb, [](DecalComponent& c) { return &c.Tint.x; })));

			// ---- Wind, snow, what is soft
			all.push_back(Switch<PostProcessZoneComponent>("Post Process On", "Rendering", [](PostProcessZoneComponent& c) { return &c.Enabled; }));
			all.push_back(Number<PostProcessZoneComponent>("Post Process Weight", "Rendering", [](PostProcessZoneComponent& c) { return &c.Weight; }, 0.01f, 0.0f, 1.0f));
			all.push_back(Switch<ForceFieldComponent>("Force Field On", "Physics", [](ForceFieldComponent& c) { return &c.Enabled; }));
			all.push_back(Number<ForceFieldComponent>("Force Field Strength", "Physics", [](ForceFieldComponent& c) { return &c.Strength; }, 0.1f, 0.0f, 0.0f));
			all.push_back(Number<LooseGroundComponent>("Snowfall", "Physics", [](LooseGroundComponent& c) { return &c.Falls; }, 0.05f, -1000.0f, 1000.0f));
			all.push_back(Color(Vector<LooseGroundComponent>("Snow Color", "Physics", rgb, [](LooseGroundComponent& c) { return &c.Color.x; })));
			all.push_back(Number<SoftBodyComponent>("Inflation", "Physics", [](SoftBodyComponent& c) { return &c.Inflation; }, 0.02f, 0.05f, 10.0f));
			all.push_back(Number<SoftBodyComponent>("Softness (kPa)", "Physics", [](SoftBodyComponent& c) { return &c.Stiffness; }, 0.5f, 0.1f, 100000.0f));
			all.push_back(Vector<ClothComponent>("Cloth Wind", "Physics", xyz, [](ClothComponent& c) { return &c.Wind.x; }));

			// ---- 2D and text
			all.push_back(Color(Vector<SpriteRendererComponent>("Sprite Color", "Sprite", rgba, [](SpriteRendererComponent& c) { return &c.Color.x; })));
			all.push_back(Color(Vector<CircleRendererComponent>("Circle Color", "Sprite", rgba, [](CircleRendererComponent& c) { return &c.Color.x; })));
			all.push_back(Color(Vector<TextComponent>("Text Color", "Text", rgba, [](TextComponent& c) { return &c.Color.x; })));
			all.push_back(Number<TextComponent>("Text Size", "Text", [](TextComponent& c) { return &c.Size; }, 0.02f, 0.001f, 10000.0f));

			// ---- Interface: the ones the game can animate too
			for (const std::string& name : UISystem::AnimatedProperties()) {
				Def d;
				d.Name = "UI " + name; d.Group = "Interface"; d.Channels = { "Value" };
				d.Step = name == "Opacity" || name == "Scale" || name == "Value" ? 0.01f : 1.0f;
				d.Has = Having<UIElementComponent>();
				d.Get = [name](Entity e, const std::string&, float* out) { const float* v = UISystem::Property(e.GetComponent<UIElementComponent>(), name); if (v) out[0] = *v; return v != nullptr; };
				d.Set = [name](Entity e, const std::string&, const float* in) { if (float* v = UISystem::Property(e.GetComponent<UIElementComponent>(), name)) *v = in[0]; };
				all.push_back(d);
			}
			all.push_back(Switch<UIElementComponent>("UI Visible", "Interface", [](UIElementComponent& c) { return &c.Visible; }));
			all.push_back(Switch<UICanvasComponent>("Canvas Visible", "Interface", [](UICanvasComponent& c) { return &c.Visible; }));
			all.push_back(Number<UICanvasComponent>("Canvas Opacity", "Interface", [](UICanvasComponent& c) { return &c.Opacity; }, 0.01f, 0.0f, 1.0f));

			// ---- The sequence itself
			all.push_back(Screen("Fade", { "Value" }, { 0.0f }, [](ScreenState& s, const float* v) { s.Fade = glm::clamp(v[0], 0.0f, 1.0f); }));
			all.push_back(Color(Screen("Fade Color", rgb, { 0.0f, 0.0f, 0.0f }, [](ScreenState& s, const float* v) { s.FadeColor = { v[0], v[1], v[2] }; })));
			all.push_back(Screen("Black Bars", { "Value" }, { 0.0f }, [](ScreenState& s, const float* v) { s.Bars = glm::clamp(v[0], 0.0f, 1.0f); }));
			all.push_back(Screen("Interface Opacity", { "Value" }, { 1.0f }, [](ScreenState& s, const float* v) { s.Interface = glm::clamp(v[0], 0.0f, 1.0f); }));
			all.push_back(Screen(kTimeScale, { "Value" }, { 1.0f }, {}, 10.0f));   // (SequencePlayer sets it)
			return all;
		}
	}

	const std::vector<PropertyDef>& Properties() {
		static const std::vector<PropertyDef> all = Build();
		return all;
	}

	const PropertyDef* FindProperty(const std::string& name) {
		for (const PropertyDef& d : Properties()) if (d.Name == name) return &d;
		return nullptr;
	}

}
