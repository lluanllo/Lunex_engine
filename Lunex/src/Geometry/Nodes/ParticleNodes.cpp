#include "stpch.h"
#include "NodeDefinitions.h"
#include "NodeHelpers.h"
#include "Geometry/Evaluation/ExecContext.h"
#include "Geometry/Operations/ParticleOperations.h"

#include <algorithm>

// Particles: Particle Emitter makes an emitter from a geometry; the others change the emitters of the geometry that
// passes through them, whatever else comes with it. Particle Life is the field to draw them with (Particles over Life).

namespace Lunex::GeometryNodes {

	using namespace Graph;
	using namespace Graph::PinBuilders;
	using namespace Geo;
	using DT = DataType;

	namespace {
		constexpr const char* kCategory = "Particles";
		constexpr const char* kLife = "particle_life";   // 0..1, attribute of the samples Particles over Life evaluates on

		Pin Seconds(Pin p) { p.Range = { 0.0f, 1000.0f }; return p; }

		// The emitters of what comes in "Particles", instances included, changed
		void ForEachEmitter(ExecContext& c, const std::function<void(ParticleEmitter&)>& change) {
			GeometrySet geometry = c.Geometry("Particles");
			size_t count = 0;
			ForEachGeometry(geometry, [&](GeometrySet& g) {
				if (!g.HasEmitters()) return;
				for (ParticleEmitter& e : g.EmittersForWrite()) { change(e); count++; }
			});
			if (count == 0 && c.Linked("Particles")) c.Error("No particles come in: link a Particle Emitter");
			c.Output("Particles", std::move(geometry));
		}
		Pin ParticlesIn() { return Implicit("Particles", PinType::Geometry); }
		Pin ParticlesOut() { return Out("Particles", PinType::Geometry); }

		void Emitter(ExecContext& c) {
			ParticleEmitter e;
			e.Key = static_cast<uint64_t>(c.Node().NodeID);
			e.Rate = std::max(c.Float("Rate"), 0.0f);
			e.Burst = std::max(c.Int("Burst"), 0);
			e.MaxParticles = std::clamp(c.Int("Max Particles"), 1, 1 << 20);
			e.Loop = c.Bool("Loop");
			e.Duration = std::max(c.Float("Duration"), 0.01f);
			e.Delay = std::max(c.Float("Delay"), 0.0f);
			e.WorldSpace = c.Prop("Space", "World") == "World";
			e.InheritVelocity = c.Float("Inherit Velocity");
			e.LifeRandom = std::clamp(c.Float("Lifetime Random"), 0.0f, 1.0f);
			e.SpeedRandom = std::clamp(c.Float("Speed Random"), 0.0f, 1.0f);
			e.SizeRandom = std::clamp(c.Float("Size Random"), 0.0f, 1.0f);
			e.Spread = std::clamp(c.Float("Spread"), 0.0f, 180.0f);
			const float rotation = c.Float("Rotation"), rotationRandom = std::clamp(c.Float("Rotation Random"), 0.0f, 1.0f) * 180.0f;
			e.Rotation = { rotation - rotationRandom, rotation + rotationRandom };
			const float spin = c.Float("Spin"), spinRandom = std::clamp(c.Float("Spin Random"), 0.0f, 1.0f) * 2.0f;
			e.Spin = { spin * (1.0f - spinRandom), spin };

			const std::string from = c.Prop("From", "Surface");
			const size_t samples = std::clamp(static_cast<size_t>(e.MaxParticles), size_t(256), size_t(8192));
			const GeometrySet points = ParticleOperations::BirthPoints(c.Geometry("Source"), from != "Vertices", samples, static_cast<uint32_t>(c.Int("Seed")), e.Jitter);
			const FieldContext at = FieldContext::Of(points, Component::Points, Domain::Point);
			const auto values = [&](const char* input, DT type) { return EvaluateAs(c.Field(input), at, type); };
			const Array positions = EvaluateAs(PositionField(), at, DT::Vector), normals = EvaluateAs(NormalField(), at, DT::Vector);
			const Array directions = EvaluateAs(c.FieldOr("Direction", NormalField()), at, DT::Vector);
			const Array selected = values("Selection", DT::Bool), lives = values("Lifetime", DT::Float), speeds = values("Speed", DT::Float);
			const Array sizes = values("Size", DT::Float), colors = values("Color", DT::Color), velocities = values("Velocity", DT::Vector);

			glm::vec3 centre(0.0f);
			for (const glm::vec3& p : Values<DT::Vector>(positions)) centre += p / static_cast<float>(at.Size);
			auto births = std::make_shared<std::vector<ParticleBirth>>();
			births->reserve(at.Size);
			for (size_t i = 0; i < at.Size; i++) {
				if (!Values<DT::Bool>(selected)[i]) continue;
				ParticleBirth b;
				b.Position = Values<DT::Vector>(positions)[i];
				if (from == "Inside") {
					const float r = std::cbrt(static_cast<float>((i * 2654435761u) >> 8 & 0xFFFFFFu) / 16777216.0f);
					b.Position = glm::mix(centre, b.Position, r);
				}
				const auto unit = [](const glm::vec3& v) { const float l = glm::length(v); return l > 1e-8f ? v / l : glm::vec3(0.0f); };
				b.Normal = unit(Values<DT::Vector>(normals)[i]);
				if (b.Normal == glm::vec3(0.0f)) b.Normal = glm::vec3(0.0f, 1.0f, 0.0f);
				b.Velocity = unit(Values<DT::Vector>(directions)[i]) * Values<DT::Float>(speeds)[i] + Values<DT::Vector>(velocities)[i];
				b.Life = std::max(Values<DT::Float>(lives)[i], 0.02f);
				b.Size = std::max(Values<DT::Float>(sizes)[i], 0.0f);
				b.Color = Values<DT::Color>(colors)[i];
				births->push_back(b);
			}
			GeometrySet out;
			if (!births->empty()) {
				e.Births = std::move(births);
				out.EmittersForWrite().push_back(std::move(e));
			}
			c.Output("Particles", std::move(out));
		}
	}

	void RegisterParticleNodes(NodeDefinitions& defs) {
		auto& emitter = defs.Add("Geo.ParticleEmitter", "Particle Emitter", kCategory, kParticleColor, 210.0f, [](Node& n) {
			n.Inputs = {
				Implicit("Source", PinType::Geometry), NodeHelpers::SelectionPin(),
				F("Rate", 50.0f, 0.0f, 1000000.0f), I("Burst", 0, 0, 1 << 20), I("Max Particles", 2000, 1, 1 << 20),
				B("Loop", true), Seconds(F("Duration", 5.0f)), Seconds(F("Delay", 0.0f)),
				P(Seconds(F("Lifetime", 2.0f)), "Birth"), P(F("Lifetime Random", 0.3f, 0.0f, 1.0f), "Birth"),
				P(F("Speed", 1.0f), "Birth"), P(F("Speed Random", 0.3f, 0.0f, 1.0f), "Birth"),
				P(Implicit("Direction", PinType::Vec3), "Birth"), P(F("Spread", 15.0f, 0.0f, 180.0f), "Birth"),
				P(V("Velocity"), "Birth"), P(F("Inherit Velocity", 0.0f, 0.0f, 1.0f), "Birth"),
				P(F("Size", 0.1f, 0.0f, 1000.0f), "Shape"), P(F("Size Random", 0.3f, 0.0f, 1.0f), "Shape"), P(C("Color", glm::vec4(1.0f)), "Shape"),
				P(F("Rotation", 0.0f), "Shape"), P(F("Rotation Random", 1.0f, 0.0f, 1.0f), "Shape"),
				P(F("Spin", 0.0f), "Shape"), P(F("Spin Random", 1.0f, 0.0f, 1.0f), "Shape"),
				P(I("Seed", 0), "Shape"),
			};
			n.Outputs = { ParticlesOut() };
			n.Properties["From"] = "Surface";
			n.Properties["Space"] = "World";
		}, Emitter);
		emitter.Enums = { { "From", { "Surface", "Inside", "Vertices" } }, { "Space", { "World", "Local" } } };
		emitter.Description = "Particles born from a geometry: the faces of a mesh, along a curve or at points (nothing linked: at the origin). They leave "
			"along its normals unless Direction is linked. Birth and Shape values can change from place to place (fields)";

		defs.Add("Geo.ParticleForces", "Particle Forces", kCategory, kParticleColor, 180.0f, [](Node& n) {
			n.Inputs = { ParticlesIn(), F("Gravity", 0.0f), F("Drag", 0.0f, 0.0f, 100.0f), V("Wind"), V("Force") };
			n.Outputs = { ParticlesOut() };
		}, [](ExecContext& c) {
			const float gravity = c.Float("Gravity"), drag = std::max(c.Float("Drag"), 0.0f);
			const glm::vec3 wind = c.Vector("Wind"), force = c.Vector("Force");
			ForEachEmitter(c, [&](ParticleEmitter& e) { e.Gravity = gravity; e.Drag = drag; e.Wind = wind; e.Force = force; });
		}).Description = "Gravity (times the world's: negative rises), Drag of the air, Wind it moves at (needs Drag) and a constant Force in m/s2";

		defs.Add("Geo.ParticleTurbulence", "Particle Turbulence", kCategory, kParticleColor, 180.0f, [](Node& n) {
			n.Inputs = { ParticlesIn(), F("Strength", 2.0f, 0.0f, 1000.0f), F("Size", 1.0f, 0.01f, 1000.0f), F("Speed", 0.3f, 0.0f, 100.0f) };
			n.Outputs = { ParticlesOut() };
		}, [](ExecContext& c) {
			const float strength = c.Float("Strength"), size = std::max(c.Float("Size"), 0.01f), speed = c.Float("Speed");
			ForEachEmitter(c, [&](ParticleEmitter& e) { e.Turbulence = strength; e.TurbulenceSize = size; e.TurbulenceSpeed = speed; });
		}).Description = "A flow of swirls of this Size that changes with Speed";

		const auto force = [](ExecContext& c, const ParticleForce& f) {
			bool full = false;
			ForEachEmitter(c, [&](ParticleEmitter& e) {
				if (e.Forces.size() < static_cast<size_t>(ParticleEmitter::kMaxForces)) e.Forces.push_back(f);
				else full = true;
			});
			if (full) c.Error("Up to " + std::to_string(ParticleEmitter::kMaxForces) + " attractors and vortices per emitter");
		};
		defs.Add("Geo.ParticleAttractor", "Particle Attractor", kCategory, kParticleColor, 180.0f, [](Node& n) {
			n.Inputs = { ParticlesIn(), V("Position"), F("Strength", 5.0f), F("Radius", 0.0f, 0.0f, 10000.0f) };
			n.Outputs = { ParticlesOut() };
		}, [force](ExecContext& c) {
			ParticleForce f;
			f.Position = c.Vector("Position"); f.Strength = c.Float("Strength"); f.Radius = std::max(c.Float("Radius"), 0.0f);
			force(c, f);
		}).Description = "Pulls towards a point (negative Strength pushes away). Radius 0 reaches everywhere";

		defs.Add("Geo.ParticleVortex", "Particle Vortex", kCategory, kParticleColor, 180.0f, [](Node& n) {
			n.Inputs = { ParticlesIn(), V("Position"), V("Axis", glm::vec3(0.0f, 1.0f, 0.0f)), F("Strength", 5.0f), F("Pull", 2.0f), F("Lift", 0.0f), F("Radius", 0.0f, 0.0f, 10000.0f) };
			n.Outputs = { ParticlesOut() };
		}, [force](ExecContext& c) {
			ParticleForce f;
			f.Type = ParticleForce::Kind::Vortex;
			const glm::vec3 axis = c.Vector("Axis");
			if (glm::length(axis) > 1e-6f) f.Axis = glm::normalize(axis);
			f.Position = c.Vector("Position"); f.Strength = c.Float("Strength"); f.Pull = c.Float("Pull"); f.Lift = c.Float("Lift");
			f.Radius = std::max(c.Float("Radius"), 0.0f);
			force(c, f);
		}).Description = "Turns them round an axis, pulls them to it and lifts them along it";

		defs.Add("Geo.ParticleCollide", "Particle Collision", kCategory, kParticleColor, 180.0f, [](Node& n) {
			n.Inputs = { ParticlesIn(), B("Scene", true), B("Ground", false), F("Ground Height", 0.0f), F("Bounce", 0.4f, 0.0f, 1.0f), F("Radius", 0.25f, 0.0f, 1.0f) };
			n.Outputs = { ParticlesOut() };
		}, [](ExecContext& c) {
			const bool scene = c.Bool("Scene"), ground = c.Bool("Ground");
			const float height = c.Float("Ground Height"), bounce = c.Float("Bounce"), radius = c.Float("Radius");
			ForEachEmitter(c, [&](ParticleEmitter& e) { e.CollideScene = scene; e.CollideGround = ground; e.GroundHeight = height; e.Bounce = bounce; e.CollisionRadius = radius; });
		}).Description = "Scene: with the surfaces the camera sees (Vulkan). Ground: with a height of the world. Radius: share of their size";

		defs.Add("Geo.ParticleOverLife", "Particles over Life", kCategory, kParticleColor, 190.0f, [](Node& n) {
			n.Inputs = { ParticlesIn(), F("Size", 1.0f, 0.0f, 1000.0f), C("Color", glm::vec4(1.0f)) };
			n.Outputs = { ParticlesOut() };
		}, [](ExecContext& c) {
			PointCloud samples;
			samples.Positions.resize(ParticleEmitter::kLifeSamples, glm::vec3(0.0f));
			std::vector<float> life(ParticleEmitter::kLifeSamples);
			for (int i = 0; i < ParticleEmitter::kLifeSamples; i++) life[i] = static_cast<float>(i) / static_cast<float>(ParticleEmitter::kLifeSamples - 1);
			samples.Attributes.Set(kLife, std::move(life));
			GeometrySet geometry;
			geometry.SetPoints(std::move(samples));
			const FieldContext at = FieldContext::Of(geometry, Component::Points, Domain::Point);
			const Array sizes = EvaluateAs(c.Field("Size"), at, DT::Float), colors = EvaluateAs(c.Field("Color"), at, DT::Color);
			ForEachEmitter(c, [&](ParticleEmitter& e) {
				std::copy_n(Values<DT::Float>(sizes).begin(), ParticleEmitter::kLifeSamples, e.SizeOverLife.begin());
				std::copy_n(Values<DT::Color>(colors).begin(), ParticleEmitter::kLifeSamples, e.ColorOverLife.begin());
			});
		}).Description = "Size and Color along the life of each particle, times those it was born with. Use Particle Life with Color Ramp, Float Curve, Math...";

		defs.Add("Geo.ParticleLife", "Particle Life", kCategory, kInputColor, 140.0f, [](Node& n) {
			n.Outputs = { Out("Life", PinType::Float) };
		}, [](ExecContext& c) {
			c.Output("Life", std::make_shared<InputField>(InputField::Kind::Named, DT::Float, kLife));
		}).Description = "From 0 when it is born to 1 when it dies, for Particles over Life";

		auto& sprite = defs.Add("Geo.ParticleSprite", "Particle Sprite", kCategory, kParticleColor, 200.0f, [](Node& n) {
			n.Inputs = { ParticlesIn(), In("Image", PinType::String), F("Intensity", 1.0f, 0.0f, 10000.0f), F("Softness", 0.3f, 0.0f, 100.0f),
				F("Break Up", 0.0f, 0.0f, 1.0f), F("Stretch", 0.0f, 0.0f, 10.0f),
				P(I("Columns", 1, 1, 64), "Sheet"), P(I("Rows", 1, 1, 64), "Sheet"), P(F("Cycles", 1.0f, 0.0f, 1000.0f), "Sheet"), P(B("Random Start", false), "Sheet"),
				B("Cast Shadow", false), F("Light", 0.0f, 0.0f, 1000.0f), I("Lights", 8, 1, 64) };
			n.Outputs = { ParticlesOut() };
			n.Properties["Shading"] = "Unlit";
		}, [](ExecContext& c) {
			using Look = ParticleEmitter::Look;
			const std::string shading = c.Prop("Shading", "Unlit"), image = c.Text("Image");
			const Look look = shading == "Lit" ? Look::Lit : shading == "Additive" ? Look::Additive : Look::Unlit;
			const float intensity = c.Float("Intensity"), softness = c.Float("Softness"), breakUp = c.Float("Break Up"), stretch = c.Float("Stretch"), cycles = c.Float("Cycles");
			const int columns = std::max(c.Int("Columns"), 1), rows = std::max(c.Int("Rows"), 1);
			const bool randomStart = c.Bool("Random Start"), shadow = c.Bool("Cast Shadow");
			const float light = std::max(c.Float("Light"), 0.0f);
			const int lights = std::clamp(c.Int("Lights"), 1, 64);
			ForEachEmitter(c, [&](ParticleEmitter& e) {
				e.Shading = look; e.Image = image; e.Intensity = intensity; e.Softness = softness; e.BreakUp = breakUp; e.Stretch = stretch;
				e.Columns = columns; e.Rows = rows; e.Cycles = cycles; e.RandomStart = randomStart;
				e.CastShadow = shadow; e.LightIntensity = light; e.LightCount = lights;
			});
		});
		sprite.Enums = { { "Shading", { "Unlit", "Lit", "Additive" } } };
		sprite.Description = "The image of each particle (a soft disc when empty) and how it is drawn: Lit takes the light of the scene (smoke), Additive only adds (fire, sparks). Cast Shadow: they darken what is behind them from the sun. Light: Lights of them light the scene in their color";

		defs.Add("Geo.ParticleGas", "Particles Feed Gas", kCategory, kParticleColor, 190.0f, [](Node& n) {
			n.Inputs = { ParticlesIn(), F("Fuel", 1.0f, 0.0f, 10.0f), F("Temperature", 1.0f, 0.0f, 10.0f), F("Smoke", 0.0f, 0.0f, 10.0f), F("Flow", 12.0f, 0.0f, 100.0f),
				F("Radius", 0.1f, 0.001f, 10.0f), F("Inherit Velocity", 1.0f, 0.0f, 10.0f), B("Show Sprite", false) };
			n.Outputs = { ParticlesOut() };
		}, [](ExecContext& c) {
			ParticleEmitter::GasFeed gas;
			gas.Fuel = std::max(c.Float("Fuel"), 0.0f);
			gas.Temperature = std::max(c.Float("Temperature"), 0.0f);
			gas.Smoke = std::max(c.Float("Smoke"), 0.0f);
			gas.Flow = std::max(c.Float("Flow"), 0.0f);
			gas.Radius = std::max(c.Float("Radius"), 0.001f);
			gas.InheritVelocity = std::max(c.Float("Inherit Velocity"), 0.0f);
			const bool show = c.Bool("Show Sprite");
			ForEachEmitter(c, [&](ParticleEmitter& e) { e.Gas = gas; e.ShowSprite = show; });
		}).Description = "Each particle leaves fire or smoke along its way in the Gas Domain it crosses (Vulkan): fire along a curve or over a mesh, burning debris. Fuel burns, Smoke is only smoke";

		defs.Add("Geo.ParticleTrail", "Particle Trail", kCategory, kParticleColor, 180.0f, [](Node& n) {
			n.Inputs = { ParticlesIn(), F("Length", 0.4f, 0.0f, 60.0f), F("Width", 0.5f, 0.0f, 100.0f), F("End Width", 0.0f, 0.0f, 100.0f),
				I("Points", 12, 3, ParticleEmitter::kMaxTrailPoints), B("Show Sprite", true) };
			n.Outputs = { ParticlesOut() };
		}, [](ExecContext& c) {
			const float length = std::max(c.Float("Length"), 0.0f), width = c.Float("Width"), end = c.Float("End Width");
			const int points = std::clamp(c.Int("Points"), 3, ParticleEmitter::kMaxTrailPoints);
			const bool show = c.Bool("Show Sprite");
			ForEachEmitter(c, [&](ParticleEmitter& e) { e.TrailLength = length; e.TrailWidth = width; e.TrailEnd = end; e.TrailPoints = points; e.ShowSprite = show; });
		}).Description = "A ribbon along the last Length seconds of its path (Vulkan). Widths: times the size of the particle";
	}

}
