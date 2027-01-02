#include "stpch.h"
#include "SimGraph.h"

#include "Graph/PinBuilders.h"
#include "Graph/RampCurve.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>

// The nodes of a simulation graph: their sockets, and what each one gives

namespace Lunex::Sim {

	using namespace Graph;
	using namespace Graph::PinBuilders;

	namespace {
		constexpr float kTurn = 6.2831853f;

		Pin Form(const char* name = "Shape") { return Implicit(name, PinType::Form); }
		Pin Gives(const char* name, PinType type) { return PinBuilders::Out(name, type); }

		float Random(uint32_t a, uint32_t b) {
			uint32_t h = a * 374761393u + b * 668265263u + 0x9E3779B9u;
			h = (h ^ (h >> 15)) * 2246822519u;
			h = (h ^ (h >> 13)) * 3266489917u;
			return static_cast<float>((h ^ (h >> 16)) & 0xFFFFFFu) / 16777215.0f;
		}
		// -1..1, smooth along x
		float Wander(float x, uint32_t seed) {
			const float i = std::floor(x), f = x - i, s = f * f * f * (f * (f * 6.0f - 15.0f) + 10.0f);
			const auto at = [&](float k) { return Random(static_cast<uint32_t>(static_cast<int>(k)) + 7919u, seed) * 2.0f - 1.0f; };
			return glm::mix(at(i), at(i + 1.0f), s);
		}
		glm::mat4 Placed(const glm::vec3& position, const glm::vec3& degrees) {
			return glm::translate(glm::mat4(1.0f), position) * glm::mat4_cast(glm::quat(glm::radians(degrees)));
		}
		glm::vec3 Unit(const glm::vec3& v, const glm::vec3& other) { const float l = glm::length(v); return l > 1e-6f ? v / l : other; }
		// Turns the Y axis to `to`
		glm::mat4 Along(const glm::vec3& to) {
			const glm::vec3 y = Unit(to, glm::vec3(0, 1, 0)), x = Unit(glm::cross(std::abs(y.y) > 0.95f ? glm::vec3(0, 0, 1) : glm::vec3(0, 1, 0), y), glm::vec3(1, 0, 0));
			return glm::mat4(glm::vec4(x, 0), glm::vec4(y, 0), glm::vec4(glm::cross(x, y), 0), glm::vec4(0, 0, 0, 1));
		}

		struct Nodes {
			NodeRegistry Types;
			std::map<std::string, ExecFn> Execs;

			struct Options {
				std::vector<NodeEnumProperty> Enums;
				std::vector<std::string> Toggles;
				std::function<bool(const Node&, const Pin&)> Visible;
				bool Unique = false;
			};
			void Add(const char* type, const char* title, const char* category, const char* help, float width, std::vector<Pin> in, std::vector<Pin> out, ExecFn exec,
				Options options = {}, std::map<std::string, std::string> properties = {}) {
				NodeTypeInfo info;
				info.TypeName = type; info.Title = title; info.Category = category; info.Description = help; info.Width = width;
				info.Unique = options.Unique; info.Enums = std::move(options.Enums); info.Toggles = std::move(options.Toggles); info.PinVisible = std::move(options.Visible);
				info.Build = [in = std::move(in), out = std::move(out), properties = std::move(properties)](Node& n) { n.Inputs = in; n.Outputs = out; n.Properties = properties; };
				Types.Register(info);
				Execs[type] = std::move(exec);
			}
		};

		Value Made(Shape shape) { Value v; v.Form = std::make_shared<const Shape>(std::move(shape)); return v; }
		Shape FormIn(Exec& c, const char* input = "Shape") { const auto form = c.In(input).Form; return form ? *form : Shape{}; }

		// ============================================================================
		// SHAPES
		// ============================================================================

		void AddShapes(Nodes& n) {
			n.Add("Sim.Primitive", "Primitive", "Shapes", "A simple shape. Its position is from the middle of the floor of the box, in meters", 190.0f,
				{ V("Position", { 0.0f, 0.5f, 0.0f }), V("Rotation"), V("Size", glm::vec3(1.0f)), F("Roundness", 0.0f, 0.0f, 1.0f) }, { Gives("Shape", PinType::Form) },
				[](Exec& c) {
					const std::string type = c.Prop("Type", "Sphere");
					const glm::vec3 half = glm::max(glm::abs(c.V("Size")) * 0.5f, glm::vec3(1e-3f));
					const float round = c.F("Roundness") * std::min(half.x, std::min(half.y, half.z));
					Shape s = type == "Box" ? Shape::Of(ShapeOp::Box, half, round) : type == "Cylinder" ? Shape::Of(ShapeOp::Cylinder, half, round) : type == "Capsule" ? Shape::Of(ShapeOp::Capsule, half) :
						type == "Cone" ? Shape::Of(ShapeOp::Cone, half) : type == "Ring" ? Shape::Of(ShapeOp::Torus, glm::vec3(std::max(half.x - half.y, 1e-3f), half.y, half.z)) : Shape::Of(ShapeOp::Sphere, half);
					s.Move(Placed(c.V("Position"), c.V("Rotation")));
					c.Out("Shape", Made(std::move(s)));
				}, { { { "Type", { "Sphere", "Box", "Cylinder", "Capsule", "Cone", "Ring" } } }, {}, [](const Node& node, const Pin& pin) { return pin.Name != "Roundness" || Prop(node, "Type") == "Box" || Prop(node, "Type") == "Cylinder"; } }, { { "Type", "Sphere" } });

			n.Add("Sim.Combine", "Combine", "Shapes", "Joins shapes, takes one out of the other, or keeps what both have", 180.0f,
				{ Form("A"), Multi(Form("B")), F("Blend", 0.0f, 0.0f, 2.0f) }, { Gives("Shape", PinType::Form) },
				[](Exec& c) {
					Shape s = FormIn(c, "A");
					const std::string how = c.Prop("Operation", "Join");
					for (const Value& b : c.All("B")) if (b.Form) s.Combine(*b.Form, how == "Cut" ? ShapeOp::Cut : how == "Overlap" ? ShapeOp::Overlap : ShapeOp::Join, std::max(c.F("Blend"), 0.0f));
					c.Out("Shape", Made(std::move(s)));
				}, { { { "Operation", { "Join", "Cut", "Overlap" } } } }, { { "Operation", "Join" } });

			n.Add("Sim.BreakUp", "Break Up", "Shapes", "Noise eats into the shape here and swells it there: uneven flames, torn smoke", 180.0f,
				{ Form(), F("Amount", 0.2f, 0.0f, 2.0f), F("Size", 0.2f, 0.01f, 5.0f), F("Speed", 1.0f, 0.0f, 10.0f), F("Detail", 0.6f, 0.0f, 1.0f), I("Seed", 0) }, { Gives("Shape", PinType::Form) },
				[](Exec& c) { Shape s = FormIn(c); s.BreakUp(c.F("Amount"), c.F("Size"), static_cast<float>(c.I("Seed")) * 3.7f, c.Time() * c.F("Speed"), c.F("Detail")); c.Out("Shape", Made(std::move(s))); });

			n.Add("Sim.Shell", "Shell", "Shapes", "Only the skin of the shape, so thick", 170.0f, { Form(), F("Thickness", 0.1f, 0.005f, 2.0f) }, { Gives("Shape", PinType::Form) },
				[](Exec& c) { Shape s = FormIn(c); s.Shell(c.F("Thickness")); c.Out("Shape", Made(std::move(s))); });
			n.Add("Sim.Grow", "Grow", "Shapes", "The shape so many meters larger (or smaller) all around", 170.0f, { Form(), F("By", 0.1f, -2.0f, 2.0f) }, { Gives("Shape", PinType::Form) },
				[](Exec& c) { Shape s = FormIn(c); s.Grow(c.F("By")); c.Out("Shape", Made(std::move(s))); });

			n.Add("Sim.Move", "Transform", "Shapes", "Moves, turns and stretches a shape. With a modulator it is a shape that moves, and its gas gets its speed", 190.0f,
				{ Form(), V("Position"), V("Rotation"), V("Scale", glm::vec3(1.0f)) }, { Gives("Shape", PinType::Form) },
				[](Exec& c) { Shape s = FormIn(c); s.Move(Placed(c.V("Position"), c.V("Rotation")) * glm::scale(glm::mat4(1.0f), glm::max(glm::abs(c.V("Scale")), glm::vec3(1e-3f)))); c.Out("Shape", Made(std::move(s))); });

			n.Add("Sim.Copies", "Copies", "Shapes", "The same shape many times: in a row, in a ring or here and there", 190.0f,
				{ Form(), I("Count", 5, 1, 48), V("Spacing", { 0.5f, 0.0f, 0.0f }), F("Radius", 1.0f, 0.0f, 20.0f), F("Random", 0.0f, 0.0f, 1.0f), F("Blend", 0.0f, 0.0f, 1.0f), I("Seed", 0) }, { Gives("Shape", PinType::Form) },
				[](Exec& c) {
					const Shape one = FormIn(c);
					const std::string layout = c.Prop("Layout", "Ring");
					const int count = std::clamp(c.I("Count"), 1, 48);
					const glm::vec3 spacing = c.V("Spacing");
					const float radius = c.F("Radius"), vary = c.F("Random");
					const uint32_t seed = c.Seed() * 131u + static_cast<uint32_t>(c.I("Seed"));
					Shape all;
					for (int i = 0; i < count; i++) {
						const auto r = [&](uint32_t k) { return Random(static_cast<uint32_t>(i) * 4u + k, seed); };
						const float a = kTurn * (layout == "Ring" ? static_cast<float>(i) / count + vary * (r(0) - 0.5f) / count : r(0));
						glm::vec3 at = layout == "Row" ? spacing * (static_cast<float>(i) - 0.5f * (count - 1)) : glm::vec3(std::sin(a), 0.0f, std::cos(a)) * radius * (layout == "Ring" ? 1.0f : std::sqrt(r(1)));
						if (layout == "Row") at += (glm::vec3(r(1), r(2), r(3)) - 0.5f) * vary * glm::length(spacing);
						Shape copy = one;
						copy.Move(glm::translate(glm::mat4(1.0f), at) * (layout == "Ring" ? glm::rotate(glm::mat4(1.0f), a, glm::vec3(0, 1, 0)) : glm::mat4(1.0f)) * glm::scale(glm::mat4(1.0f), glm::vec3(1.0f - 0.6f * vary * r(3))));
						all.Combine(copy, ShapeOp::Join, c.F("Blend"));
					}
					c.Out("Shape", Made(std::move(all)));
				}, { { { "Layout", { "Ring", "Row", "Scattered" } } }, {}, [](const Node& node, const Pin& pin) { return pin.Name == "Spacing" ? Prop(node, "Layout") == "Row" : pin.Name != "Radius" || Prop(node, "Layout") != "Row"; } }, { { "Layout", "Ring" } });

			n.Add("Sim.Burst", "Burst", "Shapes", "Pieces that fly out from a point and fall: fed with fire and smoke, each one leaves a trail", 200.0f,
				{ I("Count", 14, 1, 48), V("Position", { 0.0f, 0.3f, 0.0f }), V("Direction", { 0.0f, 1.0f, 0.0f }), F("Spread", 80.0f, 0.0f, 180.0f), F("Hollow", 0.0f, 0.0f, 1.0f), F("Speed", 9.0f, 0.0f, 100.0f), F("Random", 0.5f, 0.0f, 1.0f),
					F("Size", 0.16f, 0.01f, 3.0f), F("Gravity", 1.0f, -2.0f, 3.0f), F("Drag", 0.3f, 0.0f, 10.0f), F("Start", 0.0f, 0.0f, 60.0f), F("Life", 1.4f, 0.05f, 30.0f), F("Repeat", 0.0f, 0.0f, 60.0f), I("Seed", 0) },
				{ Gives("Shape", PinType::Form) },
				[](Exec& c) {
					Shape all;
					const float life = std::max(c.F("Life"), 0.05f), every = c.F("Repeat");
					float age = c.Time() - c.F("Start");
					uint32_t round = 0;
					if (age >= 0.0f && every > 0.0f) { round = static_cast<uint32_t>(age / std::max(every, 0.05f)); age = std::fmod(age, std::max(every, 0.05f)); }
					if (age >= 0.0f && age < life) {
						const uint32_t seed = c.Seed() * 977u + static_cast<uint32_t>(c.I("Seed")) * 31u + round * 7u;
						const glm::mat4 along = Along(c.V("Direction"));
						const glm::vec3 from = c.V("Position");
						const float hollow = glm::clamp(c.F("Hollow"), 0.0f, 1.0f);   // (1: all of them on the edge of the cone, a crown)
						const float drag = std::max(c.F("Drag"), 0.0f), vary = c.F("Random"), widest = std::cos(glm::radians(glm::clamp(c.F("Spread"), 0.0f, 180.0f)));
						const int count = std::clamp(c.I("Count"), 1, 48);
						for (int i = 0; i < count; i++) {
							const auto r = [&](uint32_t k) { return Random(static_cast<uint32_t>(i) * 8u + k, seed); };
							const float own = life * (1.0f - 0.5f * vary * r(0));
							const float h = glm::mix(1.0f, widest, glm::mix(r(1), 1.0f, hollow)), a = kTurn * (i + 0.7f * r(2)) / count * 2.618f, w = std::sqrt(std::max(1.0f - h * h, 0.0f));
							const glm::vec3 speed = glm::vec3(along * glm::vec4(w * std::cos(a), h, w * std::sin(a), 0.0f)) * (c.F("Speed") * (1.0f - vary * r(3)));
							const float k = drag > 1e-3f ? (1.0f - std::exp(-drag * age)) / drag : age;
							glm::vec3 at = from + speed * k + glm::vec3(0.0f, -4.905f * c.F("Gravity") * k * age, 0.0f);
							// (one that is over stays as a point: all of them have to be there for their speed to be known)
							const float size = c.F("Size") * (1.0f - 0.6f * vary * r(4)) * std::sqrt(std::max(1.0f - age / own, 0.0f));
							at.y = std::max(at.y, size * 0.5f);
							Shape piece = Shape::Of(ShapeOp::Sphere, glm::vec3(std::max(size * 0.5f, 1e-3f)));
							piece.Move(glm::translate(glm::mat4(1.0f), at));
							all.Combine(piece, ShapeOp::Join, 0.0f);
						}
					}
					c.Out("Shape", Made(std::move(all)));
				});
		}

		// ============================================================================
		// EMITTERS, FORCES
		// ============================================================================

		void AddEmitters(Nodes& n) {
			n.Add("Sim.Emitter", "Emitter", "Emitters", "Fills a shape: what burns, how hot it is, its smoke and where it goes", 210.0f,
				{ Form(), F("Fuel", 1.0f, 0.0f, 8.0f), F("Temperature", 1.0f, 0.0f, 8.0f), F("Smoke", 0.0f, 0.0f, 16.0f), C("Smoke Color", glm::vec4(1.0f)), F("Flow", 12.0f, 0.0f, 200.0f),
					P(V("Velocity", { 0.0f, 1.0f, 0.0f }), "Motion"), P(F("Outward", 0.0f, -50.0f, 50.0f), "Motion"), P(F("Spin", 0.0f, -30.0f, 30.0f), "Motion"), P(F("Inherit Velocity", 0.5f, 0.0f, 2.0f), "Motion"),
					P(F("Start", 0.0f, 0.0f, 60.0f), "When"), P(F("Duration", 0.0f, 0.0f, 60.0f), "When"), P(F("Repeat", 0.0f, 0.0f, 60.0f), "When") },
				{ Gives("Emitter", PinType::Feed) },
				[](Exec& c) {
					Emitter e;
					e.Where = c.In("Shape").Form;
					e.Fuel = std::max(c.F("Fuel"), 0.0f); e.Temperature = std::max(c.F("Temperature"), 0.0f); e.Smoke = std::max(c.F("Smoke"), 0.0f); e.Flow = std::max(c.F("Flow"), 0.0f);
					e.Color = glm::clamp(glm::vec3(c.C("Smoke Color")), glm::vec3(0.0f), glm::vec3(1.0f));
					e.Velocity = c.V("Velocity"); e.Outward = c.F("Outward"); e.Spin = c.F("Spin"); e.Inherit = c.F("Inherit Velocity");
					e.Feeds = e.Where && !e.Where->Empty() && e.Flow > 0.0f && IsOn(c.Time(), c.F("Start"), c.F("Duration"), c.F("Repeat"));
					if (!e.Where) c.Error("It needs a shape");
					Value v; v.Feed = std::make_shared<const Emitter>(std::move(e));
					c.Out("Emitter", v);
				});
		}

		// Sockets every field has: where it acts
		std::vector<Pin> Reaching(std::vector<Pin> own) {
			own.push_back(P(V("Position", { 0.0f, 1.0f, 0.0f }), "Where"));
			own.push_back(P(V("Area", glm::vec3(4.0f)), "Where"));
			own.push_back(P(F("Falloff", 0.5f, 0.0f, 1.0f), "Where"));
			return own;
		}
		void Reach(Exec& c, ForceField::Shape& f) {
			const std::string area = c.Prop("Area", "Everywhere");
			const glm::vec3 at = c.V("Position");
			f.Middle = glm::vec4(at, area == "Box" ? 1.0f : area == "Sphere" ? 2.0f : 0.0f);
			f.ToArea = glm::inverse(glm::translate(glm::mat4(1.0f), at) * glm::scale(glm::mat4(1.0f), glm::max(glm::abs(c.V("Area")), glm::vec3(1e-3f))));
			f.Power.w = c.F("Falloff");
			f.Gust.z = c.Time();
		}
		Value Made(const Force& force) { Value v; v.Pull = std::make_shared<const Force>(force); return v; }

		void AddLiquidEmitter(Nodes& n) {
			n.Add("Sim.LiquidEmitter", "Liquid Emitter", "Emitters", "Keeps a shape full of liquid. With a short Duration it is filled once: a tank, a drop", 210.0f,
				{ Form(), P(V("Velocity"), "Motion"), P(F("Outward", 0.0f, -50.0f, 50.0f), "Motion"), P(F("Spin", 0.0f, -30.0f, 30.0f), "Motion"), P(F("Inherit Velocity", 1.0f, 0.0f, 2.0f), "Motion"),
					P(F("Start", 0.0f, 0.0f, 60.0f), "When"), P(F("Duration", 0.0f, 0.0f, 60.0f), "When"), P(F("Repeat", 0.0f, 0.0f, 60.0f), "When") },
				{ Gives("Emitter", PinType::Feed) },
				[](Exec& c) {
					Emitter e;
					e.Where = c.In("Shape").Form;
					e.Velocity = c.V("Velocity"); e.Outward = c.F("Outward"); e.Spin = c.F("Spin"); e.Inherit = c.F("Inherit Velocity");
					e.Feeds = e.Where && !e.Where->Empty() && IsOn(c.Time(), c.F("Start"), c.F("Duration"), c.F("Repeat"));
					if (!e.Where) c.Error("It needs a shape");
					Value v; v.Feed = std::make_shared<const Emitter>(std::move(e));
					c.Out("Emitter", v);
				});
		}

		void AddForces(Nodes& n) {
			using Kind = ForceField::Kind;
			const Nodes::Options where{ { { "Area", { "Everywhere", "Sphere", "Box" } } }, {}, [](const Node& node, const Pin& pin) { return (pin.Name != "Area" && pin.Name != "Falloff") || Prop(node, "Area", "Everywhere") != "Everywhere"; } };
			const auto field = [&n, &where](const char* type, const char* title, const char* help, std::vector<Pin> own, Kind kind, std::function<void(Exec&, ForceField::Shape&)> fill, const char* area = "Everywhere") {
				n.Add(type, title, "Forces", help, 190.0f, Reaching(std::move(own)), { Gives("Force", PinType::Pull) }, [kind, fill = std::move(fill)](Exec& c) {
					Force f;
					Reach(c, f.Field);
					f.Field.Axis = glm::vec4(0.0f, 1.0f, 0.0f, 0.0f);
					fill(c, f.Field);
					f.Field.Axis.w = static_cast<float>(kind);
					c.Out("Force", Made(f));
				}, where, { { "Area", area } });
			};
			field("Sim.Wind", "Wind", "The air goes that way", { V("Direction", { 1.0f, 0.0f, 0.0f }), F("Speed", 2.0f, 0.0f, 60.0f), F("Gusts", 0.3f, 0.0f, 1.0f), F("Gust Size", 3.0f, 0.1f, 30.0f) }, Kind::Wind, [](Exec& c, ForceField::Shape& f) {
				f.Axis = glm::vec4(Unit(c.V("Direction"), glm::vec3(1, 0, 0)), 0.0f);
				f.Power.x = c.F("Speed");
				f.Gust = glm::vec4(c.F("Gusts"), 1.0f / std::max(c.F("Gust Size"), 0.05f), c.Time(), 0.0f);
			});
			field("Sim.PushForce", "Push", "Pushes the gas that way, whatever the air does", { V("Direction", { 0.0f, 1.0f, 0.0f }), F("Strength", 10.0f, -100.0f, 100.0f) }, Kind::Push, [](Exec& c, ForceField::Shape& f) {
				f.Axis = glm::vec4(Unit(c.V("Direction"), glm::vec3(0, 1, 0)), 0.0f);
				f.Power.x = c.F("Strength");
			});
			field("Sim.Attract", "Attract", "Pulls the gas to a point (below 0: away from it)", { F("Strength", 20.0f, -200.0f, 200.0f) }, Kind::Attract, [](Exec& c, ForceField::Shape& f) { f.Power.x = c.F("Strength"); }, "Sphere");
			field("Sim.Vortex", "Vortex", "A whirl about an axis, that can pull in and lift", { V("Axis", { 0.0f, 1.0f, 0.0f }), F("Speed", 4.0f, -50.0f, 50.0f), F("Pull", 1.0f, -20.0f, 20.0f), F("Lift", 1.0f, -20.0f, 20.0f) }, Kind::Vortex, [](Exec& c, ForceField::Shape& f) {
				f.Axis = glm::vec4(Unit(c.V("Axis"), glm::vec3(0, 1, 0)), 0.0f);
				f.Power = glm::vec4(c.F("Speed"), c.F("Pull"), c.F("Lift"), f.Power.w);
			}, "Sphere");
			field("Sim.Stir", "Turbulence", "Eddies that move the gas around", { F("Speed", 2.0f, 0.0f, 50.0f), F("Size", 0.8f, 0.05f, 20.0f), F("Change", 1.0f, 0.0f, 10.0f) }, Kind::Turbulence, [](Exec& c, ForceField::Shape& f) {
				f.Power.x = c.F("Speed");
				f.Gust = glm::vec4(0.0f, 1.0f / std::max(c.F("Size"), 0.02f), c.Time() * c.F("Change"), 0.0f);
			});
			field("Sim.Slow", "Thick Air", "Slows down what goes through it", { F("Amount", 2.0f, 0.0f, 30.0f) }, Kind::Thick, [](Exec& c, ForceField::Shape& f) { f.Power.x = c.F("Amount"); }, "Sphere");

			n.Add("Sim.Shock", "Shock Wave", "Forces", "The front of a blast: it sweeps smoke away, lifts dust from the ground, pushes the bodies and is seen for an instant", 210.0f,
				{ V("Position", { 0.0f, 0.5f, 0.0f }), F("Start", 0.0f, 0.0f, 60.0f), F("Repeat", 0.0f, 0.0f, 60.0f), F("Reach", 8.0f, 0.1f, 200.0f), F("Speed", 40.0f, 1.0f, 400.0f), F("Thickness", 0.35f, 0.02f, 5.0f),
					F("Push Gas", 20.0f, 0.0f, 200.0f), F("Dust", 6.0f, 0.0f, 50.0f), F("Haze", 1.0f, 0.0f, 10.0f), F("Push Bodies", 400.0f, 0.0f, 100000.0f) }, { Gives("Force", PinType::Pull) },
				[](Exec& c) {
					Force f;
					f.IsField = false;
					const float reach = std::max(c.F("Reach"), 0.1f), every = c.F("Repeat");
					float age = c.Time() - c.F("Start");
					f.Body = { c.V("Position"), reach, std::max(c.F("Push Bodies"), 0.0f), c.F("Start"), every };
					if (age >= 0.0f && every > 0.0f) age = std::fmod(age, std::max(every, 0.05f));
					// (it slows down as it opens: its radius goes as r = R (1 - e^(-v t / R)) )
					const float done = age >= 0.0f ? 1.0f - std::exp(-std::max(c.F("Speed"), 1.0f) * age / reach) : 0.0f, left = 1.0f - done;
					if (age >= 0.0f && left > 0.04f) f.Front = { c.V("Position"), reach * done, std::max(c.F("Thickness"), 0.02f), c.F("Push Gas") * left, c.F("Dust") * left, c.F("Haze") * left * left };
					c.Out("Force", Made(f));
				});
		}

		// ============================================================================
		// THE GAS
		// ============================================================================

		void AddSimulation(Nodes& n) {
			const GasSettings d;
			n.Add("Sim.Gas", "Gas", "Simulation", "Fire and smoke in a box of voxels: what is fed to it burns, rises, turns and goes out", 230.0f,
				{ Multi(Implicit("Emitters", PinType::Feed)), Multi(Implicit("Forces", PinType::Pull)), Multi(Form("Obstacles")),
					V("Size", glm::vec3(4.0f)), I("Resolution", d.Resolution, 32, 256), F("Speed", 1.0f, 0.0f, 3.0f),
					P(F("Ignition", d.Ignition, 0.0f, 1.0f), "Burning"), P(F("Burn Rate", d.BurnRate, 0.0f, 50.0f), "Burning"), P(F("Heat", d.Heat, 0.0f, 10.0f), "Burning"), P(F("Soot", d.Soot, 0.0f, 10.0f), "Burning"),
					P(F("Expansion", d.Expansion, 0.0f, 20.0f), "Burning"), P(F("Oxygen", 0.3f, 0.0f, 1.0f), "Burning"), P(F("Cooling", d.Cooling, 0.0f, 20.0f), "Burning"),
					P(F("Lift", d.Lift, -1.0f, 3.0f), "Motion"), P(F("Smoke Weight", d.SmokeWeight, 0.0f, 1.0f), "Motion"), P(V("Wind"), "Motion"), P(F("Air Drag", d.AirDrag, 0.0f, 10.0f), "Motion"),
					P(F("Swirl", d.Swirl, 0.0f, 3.0f), "Detail"), P(F("Large Swirl", 0.3f, 0.0f, 3.0f), "Detail"), P(F("Turbulence", d.Turbulence, 0.0f, 100.0f), "Detail"), P(F("Turbulence Size", d.TurbulenceSize, 0.02f, 10.0f), "Detail"),
					P(F("Only Where Hot", 0.0f, 0.0f, 1.0f), "Detail"), P(F("Shred", 0.0f, 0.0f, 60.0f), "Detail"),
					P(F("Smoke Fade", d.SmokeFade, 0.0f, 5.0f), "Going Away"), P(F("Thin Smoke Fade", 0.05f, 0.0f, 5.0f), "Going Away") },
				{ Gives("Gas", PinType::Matter) },
				[](Exec& c) {
					auto frame = std::make_shared<Frame>();
					frame->Size = glm::max(glm::abs(c.V("Size")), glm::vec3(0.05f));
					GasSettings& g = frame->Gas;
					g.Resolution = std::clamp(c.I("Resolution"), 32, 256); g.TimeScale = c.F("Speed");
					g.Ignition = c.F("Ignition"); g.BurnRate = c.F("Burn Rate"); g.Heat = c.F("Heat"); g.Soot = c.F("Soot"); g.Expansion = c.F("Expansion"); g.Oxygen = c.F("Oxygen"); g.Cooling = c.F("Cooling");
					g.Lift = c.F("Lift"); g.SmokeWeight = c.F("Smoke Weight"); g.Wind = c.V("Wind"); g.AirDrag = c.F("Air Drag");
					g.Swirl = c.F("Swirl"); g.SwirlLarge = c.F("Large Swirl"); g.Turbulence = c.F("Turbulence"); g.TurbulenceSize = c.F("Turbulence Size"); g.HotDetail = c.F("Only Where Hot"); g.Shred = c.F("Shred");
					g.SmokeFade = c.F("Smoke Fade"); g.ThinFade = c.F("Thin Smoke Fade");
					g.OpenTop = c.Prop("Open Top", "1") == "1"; g.OpenSides = c.Prop("Open Sides", "1") == "1"; g.OpenBottom = c.On("Open Bottom"); g.Collide = c.Prop("Collide With Scene", "1") == "1";
					for (const Value& v : c.All("Emitters")) if (v.Feed) frame->Emitters.push_back(*v.Feed);
					for (const Value& v : c.All("Forces")) {
						if (!v.Pull) continue;
						if (v.Pull->IsField) { frame->Fields.push_back(v.Pull->Field); continue; }
						if (v.Pull->Front.Radius > 0.0f) frame->Shocks.push_back(v.Pull->Front);
						if (v.Pull->Body.Force > 0.0f) frame->Pushes.push_back(v.Pull->Body);
					}
					for (const Value& v : c.All("Obstacles")) if (v.Form) frame->Obstacles.Combine(*v.Form, ShapeOp::Join, 0.0f);
					if (frame->Emitters.empty()) c.Error("Nothing feeds it: connect an emitter");
					Value v; v.Whole = frame;
					c.Out("Gas", v);
				}, { {}, { "Open Top", "Open Sides", "Open Bottom", "Collide With Scene" } }, { { "Open Top", "1" }, { "Open Sides", "1" }, { "Open Bottom", "0" }, { "Collide With Scene", "1" } });

			n.Add("Sim.Look", "Gas Look", "Simulation", "How the gas is seen: its smoke, the color of its fire and the light it gives", 240.0f,
				{ Implicit("Gas", PinType::Matter), C("Smoke Color", glm::vec4(d.SmokeColor, 1.0f)), F("Smoke Density", d.SmokeDensity, 0.0f, 60.0f), F("Toward The Light", d.Anisotropy, -0.9f, 0.9f), F("Deep Light", 0.35f, 0.0f, 1.0f),
					F("Flame Temperature", d.FlameTemperature, 600.0f, 10000.0f), C("Fire Tint", glm::vec4(1.0f)), F("Fire Intensity", d.FireIntensity, 0.0f, 40.0f), F("Light On The Scene", d.LightIntensity, 0.0f, 4.0f) },
				{ Gives("Gas", PinType::Matter) },
				[](Exec& c) {
					const auto in = c.In("Gas").Whole;
					if (!in || in->Is != Matter::Gas) { c.Error("Connect a gas"); return; }
					auto frame = std::make_shared<Frame>(*in);
					GasSettings& g = frame->Gas;
					g.SmokeColor = glm::vec3(c.C("Smoke Color")); g.SmokeDensity = c.F("Smoke Density"); g.Anisotropy = c.F("Toward The Light"); g.Scattering = c.F("Deep Light");
					g.FlameTemperature = c.F("Flame Temperature"); g.FireTint = glm::vec3(c.C("Fire Tint")); g.FireIntensity = c.F("Fire Intensity"); g.LightIntensity = c.F("Light On The Scene");
					g.CastShadow = c.Prop("Smoke Casts Shadow", "1") == "1"; g.LightShadows = c.Prop("Light Casts Shadows", "1") == "1";
					if (c.Prop("Fire Color") == "Colors") {
						const auto stops = ParseRamp(c.Prop("Stops"));
						const std::string how = c.Prop("Interpolation", "Linear");
						frame->FireStops = static_cast<int>(frame->FireRamp.size());
						for (int i = 0; i < frame->FireStops; i++) { const float x = static_cast<float>(i) / (frame->FireStops - 1); frame->FireRamp[i] = glm::vec4(glm::vec3(EvaluateRamp(stops, how, x)), 0.15f + 1.25f * x); }
					}
					Value v; v.Whole = frame;
					c.Out("Gas", v);
				}, { { { "Fire Color", { "Hot Body", "Colors" } } }, { "Smoke Casts Shadow", "Light Casts Shadows" }, [](const Node& node, const Pin& pin) { return pin.Name != "Flame Temperature" || Prop(node, "Fire Color") != "Colors"; } },
				{ { "Fire Color", "Hot Body" }, { "Smoke Casts Shadow", "1" }, { "Light Casts Shadows", "1" }, { "Stops", "0:0.05,0,0.1,1;0.5:0.2,0.1,1,1;1:0.7,0.9,1,1" }, { "Interpolation", "Linear" } });

			const LiquidSettings l;
			n.Add("Sim.Liquid", "Liquid", "Simulation", "Water, honey or lava in a box: it falls, splashes, fills what holds it and pushes what floats", 230.0f,
				{ Multi(Implicit("Emitters", PinType::Feed)), Multi(Implicit("Forces", PinType::Pull)), Multi(Form("Obstacles")), Multi(Form("Drains")),
					V("Size", glm::vec3(4.0f, 2.5f, 2.0f)), I("Resolution", 96, 24, 192), F("Speed", 1.0f, 0.0f, 3.0f), I("Most Drops", l.Drops, 1000, 2000000),
					P(F("Viscosity", l.Viscosity, 0.0f, 0.5f), "Motion"), P(F("Friction", l.Friction, 0.0f, 1.0f), "Motion"), P(F("Gravity", l.Gravity, -20.0f, 30.0f), "Motion") },
				{ Gives("Liquid", PinType::Matter) },
				[](Exec& c) {
					auto frame = std::make_shared<Frame>();
					frame->Is = Matter::Liquid;
					frame->Size = glm::max(glm::abs(c.V("Size")), glm::vec3(0.05f));
					GasSettings& g = frame->Gas;
					g.Resolution = std::clamp(c.I("Resolution"), 24, 192); g.TimeScale = c.F("Speed"); g.LightIntensity = 0.0f; g.CastShadow = false;
					g.OpenTop = c.Prop("Open Top", "1") == "1"; g.OpenSides = c.On("Open Sides"); g.OpenBottom = c.On("Open Bottom"); g.Collide = c.Prop("Collide With Scene", "1") == "1";
					LiquidSettings& w = frame->Liquid;
					w.Drops = std::clamp(c.I("Most Drops"), 1000, 2000000); w.Viscosity = std::max(c.F("Viscosity"), 0.0f); w.Friction = c.F("Friction"); w.Gravity = c.F("Gravity");
					for (const Value& v : c.All("Emitters")) if (v.Feed) frame->Emitters.push_back(*v.Feed);
					for (const Value& v : c.All("Forces")) {
						if (!v.Pull) continue;
						if (v.Pull->IsField) { frame->Fields.push_back(v.Pull->Field); continue; }
						if (v.Pull->Body.Force > 0.0f) frame->Pushes.push_back(v.Pull->Body);
					}
					for (const Value& v : c.All("Obstacles")) if (v.Form) frame->Obstacles.Combine(*v.Form, ShapeOp::Join, 0.0f);
					for (const Value& v : c.All("Drains")) if (v.Form) frame->Drains.Combine(*v.Form, ShapeOp::Join, 0.0f);
					if (frame->Emitters.empty()) c.Error("Nothing feeds it: connect an emitter");
					Value v; v.Whole = frame;
					c.Out("Liquid", v);
				}, { {}, { "Open Top", "Open Sides", "Open Bottom", "Collide With Scene" } }, { { "Open Top", "1" }, { "Open Sides", "0" }, { "Open Bottom", "0" }, { "Collide With Scene", "1" } });

			n.Add("Sim.LiquidLook", "Liquid Look", "Simulation", "How the liquid is seen: its color, what floats in it, its foam and the light it gives", 240.0f,
				{ Implicit("Liquid", PinType::Matter), C("Color", glm::vec4(l.Color, 1.0f)), F("Clarity", l.Clarity, 0.01f, 20.0f), C("Body Color", glm::vec4(l.Body, 1.0f)), F("Cloudiness", l.Cloudiness, 0.0f, 100.0f),
					F("Refraction", l.Refraction, 1.0f, 2.5f), F("Roughness", l.Roughness, 0.0f, 1.0f), C("Glow", glm::vec4(0.0f, 0.0f, 0.0f, 1.0f)), F("Glow Strength", 0.0f, 0.0f, 50.0f), F("Crust Time", 0.0f, 0.0f, 60.0f),
					P(F("Foam", l.Foam, 0.0f, 4.0f), "Foam"), P(F("Foam Life", l.FoamLife, 0.05f, 20.0f), "Foam"), F("Drop Size", l.DropSize, 0.3f, 3.0f),
					P(C("Obstacle Color", glm::vec4(glm::vec3(l.Obstacles), 1.0f)), "Obstacles"), P(F("Obstacle Opacity", l.Obstacles.w, 0.0f, 1.0f), "Obstacles") },
				{ Gives("Liquid", PinType::Matter) },
				[](Exec& c) {
					const auto in = c.In("Liquid").Whole;
					if (!in || in->Is != Matter::Liquid) { c.Error("Connect a liquid"); return; }
					auto frame = std::make_shared<Frame>(*in);
					LiquidSettings& w = frame->Liquid;
					w.Color = glm::vec3(c.C("Color")); w.Clarity = c.F("Clarity"); w.Body = glm::vec3(c.C("Body Color")); w.Cloudiness = c.F("Cloudiness"); w.Refraction = c.F("Refraction"); w.Roughness = c.F("Roughness");
					w.Glow = glm::vec3(c.C("Glow")) * c.F("Glow Strength"); w.Foam = c.F("Foam"); w.FoamLife = c.F("Foam Life"); w.Crust = c.F("Crust Time"); w.DropSize = c.F("Drop Size");
					w.Obstacles = glm::vec4(glm::vec3(c.C("Obstacle Color")), glm::clamp(c.F("Obstacle Opacity"), 0.0f, 1.0f)); w.CastShadow = c.Prop("Casts Shadow", "1") == "1";
					Value v; v.Whole = frame;
					c.Out("Liquid", v);
				}, { {}, { "Casts Shadow" } }, { { "Casts Shadow", "1" } });

			n.Add("Sim.Output", "Output", "Output", "What the effect is: how long it lasts and whether it starts again", 170.0f,
				{ Implicit("Simulation", PinType::Matter), F("Duration", 0.0f, 0.0f, 600.0f) }, {}, [](Exec&) {}, { {}, { "Loop" }, {}, true }, { { "Loop", "0" } });
		}

		// ============================================================================
		// MODULATORS
		// ============================================================================

		void AddModulators(Nodes& n) {
			n.Add("Sim.Time", "Time", "Modulators", "Seconds since the effect started", 140.0f, { F("Speed", 1.0f), F("Offset", 0.0f) }, { Gives("Seconds", PinType::Float) }, [](Exec& c) { c.Out("Seconds", c.Time() * c.F("Speed") + c.F("Offset")); });
			n.Add("Sim.Curve", "Curve", "Modulators", "A value along time, drawn by hand", 240.0f, { F("Start", 0.0f), F("Duration", 1.0f, 0.01f, 60.0f), F("Low", 0.0f), F("High", 1.0f) }, { Gives("Value", PinType::Float) }, [](Exec& c) {
				float x = (c.Time() - c.F("Start")) / std::max(c.F("Duration"), 1e-3f);
				x = c.On("Repeat") ? x - std::floor(x) : glm::clamp(x, 0.0f, 1.0f);
				c.Out("Value", glm::mix(c.F("Low"), c.F("High"), EvaluateCurve(ParseCurve(c.Prop("Curve V", "0,0;1,1")), x)));
			}, { {}, { "Repeat" } }, { { "Curve V", "0,0;0.2,1;1,0" }, { "Channel", "V" }, { "Repeat", "0" } });
			n.Add("Sim.Envelope", "Envelope", "Modulators", "Goes up, stays and goes down once", 180.0f, { F("Start", 0.0f), F("Rise", 0.1f, 0.0f, 10.0f), F("Hold", 0.5f, 0.0f, 30.0f), F("Fall", 0.5f, 0.0f, 30.0f), F("Repeat", 0.0f, 0.0f, 60.0f), F("Low", 0.0f), F("High", 1.0f) }, { Gives("Value", PinType::Float) }, [](Exec& c) {
				float t = c.Time() - c.F("Start");
				const float rise = std::max(c.F("Rise"), 1e-4f), hold = std::max(c.F("Hold"), 0.0f), fall = std::max(c.F("Fall"), 1e-4f), every = c.F("Repeat");
				if (t > 0.0f && every > 0.0f) t = std::fmod(t, every);
				const float x = t <= 0.0f ? 0.0f : t < rise ? t / rise : t < rise + hold ? 1.0f : std::max(1.0f - (t - rise - hold) / fall, 0.0f);
				c.Out("Value", glm::mix(c.F("Low"), c.F("High"), x * x * (3.0f - 2.0f * x)));
			});
			n.Add("Sim.Oscillator", "Oscillator", "Modulators", "Goes up and down again and again", 180.0f, { F("Per Second", 1.0f, 0.0f, 30.0f), F("Phase", 0.0f, 0.0f, 1.0f), F("Low", 0.0f), F("High", 1.0f) }, { Gives("Value", PinType::Float) }, [](Exec& c) {
				const float x = c.Time() * c.F("Per Second") + c.F("Phase"), f = x - std::floor(x);
				const std::string wave = c.Prop("Wave", "Sine");
				const float y = wave == "Square" ? (f < 0.5f ? 1.0f : 0.0f) : wave == "Triangle" ? 1.0f - std::abs(2.0f * f - 1.0f) : wave == "Saw" ? f : 0.5f - 0.5f * std::cos(kTurn * f);
				c.Out("Value", glm::mix(c.F("Low"), c.F("High"), y));
			}, { { { "Wave", { "Sine", "Triangle", "Square", "Saw" } } } }, { { "Wave", "Sine" } });
			n.Add("Sim.Flicker", "Flicker", "Modulators", "Wanders between two values, never the same", 180.0f, { F("Per Second", 4.0f, 0.0f, 60.0f), F("Low", 0.5f), F("High", 1.0f), I("Seed", 0) }, { Gives("Value", PinType::Float) }, [](Exec& c) {
				const float x = c.Time() * c.F("Per Second");
				const uint32_t seed = c.Seed() * 17u + static_cast<uint32_t>(c.I("Seed"));
				c.Out("Value", glm::mix(c.F("Low"), c.F("High"), glm::clamp(0.5f + 0.42f * Wander(x, seed) + 0.25f * Wander(x * 2.3f + 11.0f, seed + 1u), 0.0f, 1.0f)));
			});
			n.Add("Sim.Random", "Random", "Modulators", "A number of its own, always the same for its seed", 160.0f, { F("Low", 0.0f), F("High", 1.0f), I("Seed", 0) }, { Gives("Value", PinType::Float) }, [](Exec& c) { c.Out("Value", glm::mix(c.F("Low"), c.F("High"), Random(static_cast<uint32_t>(c.I("Seed")), c.Seed()))); });
			n.Add("Sim.Orbit", "Orbit", "Modulators", "A point that goes around another one", 190.0f, { V("Middle", { 0.0f, 1.0f, 0.0f }), F("Radius", 1.0f, 0.0f, 50.0f), F("Turns Per Second", 0.5f, -10.0f, 10.0f), F("Phase", 0.0f, 0.0f, 1.0f), F("Rise", 0.0f, -20.0f, 20.0f) }, { Gives("Position", PinType::Vec3) }, [](Exec& c) {
				const float a = kTurn * (c.Time() * c.F("Turns Per Second") + c.F("Phase"));
				c.Out("Position", glm::vec4(c.V("Middle") + glm::vec3(std::sin(a), 0.0f, std::cos(a)) * c.F("Radius") + glm::vec3(0.0f, c.F("Rise") * c.Time(), 0.0f), 0.0f));
			});
			n.Add("Sim.Value", "Value", "Modulators", "A number to use in several places", 140.0f, { F("Value", 1.0f) }, { Gives("Result", PinType::Float) }, [](Exec& c) { c.Out("Result", c.F("Value")); });
			n.Add("Sim.Math", "Math", "Modulators", "Two numbers together", 160.0f, { F("A", 0.0f), F("B", 1.0f) }, { Gives("Result", PinType::Float) }, [](Exec& c) {
				const float a = c.F("A"), b = c.F("B");
				const std::string op = c.Prop("Operation", "Multiply");
				c.Out("Result", op == "Add" ? a + b : op == "Subtract" ? a - b : op == "Divide" ? (b != 0.0f ? a / b : 0.0f) : op == "Power" ? std::pow(std::max(a, 0.0f), b) : op == "Minimum" ? std::min(a, b) : op == "Maximum" ? std::max(a, b) :
					op == "Sine" ? std::sin(a * b) : op == "Modulo" ? (b != 0.0f ? a - b * std::floor(a / b) : 0.0f) : a * b);
			}, { { { "Operation", { "Add", "Subtract", "Multiply", "Divide", "Power", "Minimum", "Maximum", "Modulo", "Sine" } } } }, { { "Operation", "Multiply" } });
			n.Add("Sim.Range", "Map Range", "Modulators", "From one range to another", 180.0f, { F("Value", 0.5f), F("From Low", 0.0f), F("From High", 1.0f), F("To Low", 0.0f), F("To High", 1.0f) }, { Gives("Result", PinType::Float) }, [](Exec& c) {
				const float a = c.F("From Low"), b = c.F("From High"), x = a != b ? glm::clamp((c.F("Value") - a) / (b - a), 0.0f, 1.0f) : 0.0f;
				c.Out("Result", glm::mix(c.F("To Low"), c.F("To High"), x));
			});
			n.Add("Sim.Vector", "Combine XYZ", "Modulators", "Three numbers as a position or a direction", 150.0f, { F("X", 0.0f), F("Y", 0.0f), F("Z", 0.0f) }, { Gives("Vector", PinType::Vec3) }, [](Exec& c) { c.Out("Vector", glm::vec4(c.F("X"), c.F("Y"), c.F("Z"), 0.0f)); });
			n.Add("Sim.Ramp", "Color Ramp", "Modulators", "A color for each value from 0 to 1", 240.0f, { F("Factor", 0.5f, 0.0f, 1.0f) }, { Gives("Color", PinType::Color) }, [](Exec& c) { c.Out("Color", EvaluateRamp(ParseRamp(c.Prop("Stops")), c.Prop("Interpolation", "Linear"), c.F("Factor"))); },
				{ { { "Interpolation", { "Linear", "Ease", "Constant" } } } }, { { "Stops", "0:0.9,0.15,0.1,1;1:0.15,0.3,0.95,1" }, { "Interpolation", "Linear" } });
		}

		const Nodes& All() {
			static const Nodes nodes = [] { Nodes n; AddShapes(n); AddEmitters(n); AddLiquidEmitter(n); AddForces(n); AddSimulation(n); AddModulators(n); return n; }();
			return nodes;
		}
	}

	const NodeRegistry& Registry() { return All().Types; }
	const ExecFn* ExecOf(const std::string& type) { const auto it = All().Execs.find(type); return it != All().Execs.end() ? &it->second : nullptr; }

}
