#include "stpch.h"
#include "DecalLooks.h"

#include "MaterialAsset.h"
#include "MaterialGraph.h"

namespace Lunex::DecalLooks {

	using namespace Graph;
	using namespace MaterialGraph;

	namespace {
		enum Kind { BulletHole, Crack, Splatter, Puddle, Dirt, Scorch, Moss, PaintLine };
		constexpr Look kAll[] = {
			{ "Bullet Hole", "A hole with the plaster chipped around it", { 0.14f, 0.14f, 0.14f }, BulletHole },
			{ "Crack", "Cracks that go out from a point", { 1.4f, 0.5f, 1.4f }, Crack },
			{ "Splatter", "Wet drops around a pool: blood, oil, paint", { 1.0f, 0.5f, 1.0f }, Splatter },
			{ "Puddle", "Still water that mirrors what is around", { 2.4f, 0.4f, 2.4f }, Puddle },
			{ "Dirt", "Dust and mud in patches", { 3.0f, 0.8f, 3.0f }, Dirt },
			{ "Scorch", "The black that an explosion leaves", { 2.6f, 1.0f, 2.6f }, Scorch },
			{ "Moss", "Green that grows in the damp", { 1.8f, 0.6f, 1.8f }, Moss },
			{ "Paint Line", "A worn line, for roads and warehouses", { 0.2f, 0.4f, 3.0f }, PaintLine },
		};

		struct Value { ID Node = 0; const char* Output = nullptr; float Number = 0.0f; Value(float number) : Number(number) {} Value(ID node, const char* output) : Node(node), Output(output) {} };

		struct Builder {
			std::shared_ptr<NodeGraph> Graph = std::make_shared<NodeGraph>(&GetRegistry());
			float X = -1500.0f, Y = -300.0f;
			ID Bsdf = 0, Output = 0;

			Builder() {
				Output = Graph->AddNode(MaterialOutput, { 700.0f, 0.0f })->NodeID;
				Bsdf = Graph->AddNode(PrincipledBSDF, { 380.0f, 0.0f })->NodeID;
				Link({ Bsdf, "BSDF" }, Output, "Surface");
			}
			// In columns, in the order they are made
			ID Add(const char* type) {
				const ID id = Graph->AddNode(type, { X, Y })->NodeID;
				Y += 230.0f;
				if (Y > 700.0f) { Y = -300.0f; X += 230.0f; }
				return id;
			}
			void Link(const Value& from, ID to, const char* input) {
				Pin* const pin = Graph->FindNode(to)->FindInput(input);
				if (from.Output) Graph->Connect(Graph->FindNode(from.Node)->FindOutput(from.Output)->PinID, pin->PinID);
				else pin->DefaultValue = glm::vec4(from.Number);
			}
			Value Math(const char* operation, const Value& a, const Value& b) {
				const ID n = Add(MathNode);
				Graph->FindNode(n)->Properties["Operation"] = operation;
				Link(a, n, "A"); Link(b, n, "B");
				return { n, "Value" };
			}
			Value Smooth(float from, float to, const Value& x) {
				const ID n = Add("Expr.SmoothStep");
				Link(from, n, "Min"); Link(to, n, "Max"); Link(x, n, "Value");
				return { n, "Result" };
			}
			Value Inside(float from, float to, const Value& x) { return Math("Subtract", 1.0f, Smooth(from, to, x)); }
			Value Noise(const Value& at, float scale, float detail) {
				const ID n = Add(NoiseTexture);
				Link(at, n, "Vector"); Link(scale, n, "Scale"); Link(detail, n, "Detail");
				return { n, "Fac" };
			}
			Value Cells(const Value& at, float scale, const char* feature) {
				const ID n = Add(VoronoiTexture);
				Graph->FindNode(n)->Properties["Feature"] = feature;
				Link(at, n, "Vector"); Link(scale, n, "Scale");
				return { n, "Distance" };
			}
			// The image of the decal, moved to where it is: no two of them are the same
			Value Place() {
				const ID uv = Add(TexCoordNode), where = Add("Expr.ObjectPosition"), sum = Add(VectorMathNode);
				Link({ uv, "UV" }, sum, "A"); Link({ where, "Position" }, sum, "B");
				return { sum, "Vector" };
			}
			// From its middle: 0.5 at its sides
			Value Radius() { return { Add("Expr.Polar"), "Radius" }; }
			// x + (noise - 0.5) * much
			Value Shaken(const Value& x, const Value& noise, float much) { return Math("Add", x, Math("Multiply", Math("Subtract", noise, 0.5f), much)); }
			Value Color(const char* name, const glm::vec3& c) {
				const ID n = Add(RGBNode);
				Graph->FindNode(n)->Properties["Name"] = name;
				Graph->FindNode(n)->Value = glm::vec4(c, 1.0f);
				return { n, "Color" };
			}
			Value Mix(const Value& factor, const Value& a, const Value& b) {
				const ID n = Add(MixNode);
				Link(factor, n, "Factor"); Link(a, n, "A"); Link(b, n, "B");
				return { n, "Result" };
			}
			void Bump(const Value& height, float strength, float distance) {
				const ID n = Add(BumpNode);
				Link(strength, n, "Strength"); Link(distance, n, "Distance"); Link(height, n, "Height");
				Link({ n, "Normal" }, Bsdf, "Normal");
			}
			void Finish(const Value& color, const Value& roughness, const Value& alpha) {
				Link(color, Bsdf, "Base Color"); Link(roughness, Bsdf, "Roughness"); Link(alpha, Bsdf, "Alpha");
			}
		};
	}

	std::span<const Look> All() { return kAll; }

	Ref<MaterialAsset> Create(const Look& look) {
		Builder b;
		switch (look.Kind) {
			case BulletHole: {
				const Value noise = b.Noise(b.Place(), 7.0f, 4.0f), radius = b.Radius();
				const Value chip = b.Shaken(radius, noise, 0.3f), hole = b.Inside(0.07f, 0.11f, b.Shaken(radius, noise, 0.08f));
				b.Bump(b.Smooth(0.06f, 0.36f, chip), 1.0f, 0.02f);
				b.Finish(b.Mix(hole, b.Mix(noise, b.Color("Chipped", { 0.20f, 0.19f, 0.17f }), b.Color("Dust", { 0.62f, 0.59f, 0.54f })), b.Color("Hole", glm::vec3(0.004f))), 0.92f, b.Inside(0.30f, 0.36f, chip));
				break;
			}
			case Crack: {
				const Value at = b.Place(), noise = b.Noise(at, 4.0f, 4.0f), radius = b.Radius();
				const Value edge = b.Cells(at, 3.5f, "Distance to Edge");
				// (wider near the middle)
				const Value line = b.Inside(0.0f, 0.045f, b.Math("Add", b.Shaken(edge, noise, 0.05f), b.Math("Multiply", radius, 0.07f)));
				const Value alpha = b.Math("Multiply", line, b.Inside(0.30f, 0.46f, b.Shaken(radius, noise, 0.4f)));
				b.Bump(b.Math("Subtract", 1.0f, line), 1.0f, 0.02f);
				b.Finish(b.Color("Inside", { 0.02f, 0.018f, 0.016f }), 1.0f, alpha);
				break;
			}
			case Splatter: {
				const Value at = b.Place(), noise = b.Noise(at, 3.5f, 3.0f), radius = b.Radius();
				const Value pool = b.Inside(0.19f, 0.22f, b.Shaken(radius, noise, 0.7f));
				const Value drops = b.Inside(0.30f, 0.34f, b.Math("Add", b.Cells(at, 9.0f, "F1"), b.Math("Multiply", radius, 0.5f)));
				const Value alpha = b.Math("Multiply", b.Math("Maximum", pool, drops), b.Inside(0.42f, 0.49f, radius));
				b.Bump(alpha, 0.6f, 0.004f);
				b.Finish(b.Mix(noise, b.Color("Thick", { 0.09f, 0.001f, 0.001f }), b.Color("Thin", { 0.34f, 0.004f, 0.003f })), 0.14f, alpha);
				break;
			}
			case Puddle: {
				const Value noise = b.Noise(b.Place(), 2.2f, 4.0f), shore = b.Shaken(b.Radius(), noise, 0.7f);
				// (the ground is dark where it is only wet)
				const Value water = b.Inside(0.24f, 0.29f, shore), wet = b.Math("Multiply", b.Inside(0.26f, 0.38f, shore), 0.55f);
				b.Finish(b.Color("Depth", { 0.012f, 0.012f, 0.011f }), b.Math("Subtract", 0.5f, b.Math("Multiply", water, 0.48f)), b.Math("Maximum", b.Math("Multiply", water, 0.96f), wet));
				break;
			}
			case Dirt: {
				const Value at = b.Place(), large = b.Noise(at, 2.5f, 6.0f), small = b.Noise(at, 24.0f, 3.0f);
				const Value there = b.Math("Multiply", b.Smooth(0.42f, 0.66f, b.Math("Add", large, b.Math("Multiply", b.Math("Subtract", small, 0.5f), 0.35f))), b.Inside(0.28f, 0.49f, b.Radius()));
				b.Bump(b.Math("Multiply", there, small), 0.5f, 0.02f);
				b.Finish(b.Mix(small, b.Color("Dark", { 0.055f, 0.038f, 0.024f }), b.Color("Light", { 0.19f, 0.14f, 0.09f })), 0.95f, b.Math("Multiply", there, 0.92f));
				break;
			}
			case Scorch: {
				const Value at = b.Place(), noise = b.Noise(at, 5.0f, 6.0f), away = b.Shaken(b.Radius(), noise, 0.35f);
				b.Finish(b.Mix(b.Smooth(0.05f, 0.4f, away), b.Color("Burnt", glm::vec3(0.004f)), b.Color("Soot", { 0.03f, 0.026f, 0.022f })), 0.96f, b.Math("Multiply", b.Inside(0.10f, 0.46f, away), 0.96f));
				break;
			}
			case Moss: {
				const Value at = b.Place(), large = b.Noise(at, 3.0f, 5.0f), small = b.Noise(at, 45.0f, 3.0f);
				// (thick in the middle, in patches towards its edge)
				const Value radius = b.Radius(), grown = b.Math("Subtract", b.Math("Add", large, b.Math("Multiply", b.Math("Subtract", small, 0.5f), 0.3f)), b.Math("Multiply", radius, 0.6f));
				const Value there = b.Math("Multiply", b.Smooth(0.26f, 0.38f, grown), b.Inside(0.38f, 0.49f, radius));
				b.Bump(b.Math("Multiply", there, small), 1.0f, 0.02f);
				b.Finish(b.Mix(small, b.Color("Deep", { 0.012f, 0.028f, 0.006f }), b.Color("Tips", { 0.12f, 0.18f, 0.035f })), 0.97f, there);
				break;
			}
			case PaintLine: {
				const Value at = b.Place(), worn = b.Noise(at, 9.0f, 7.0f), mask = { b.Add("Expr.Rectangle"), "Mask" };
				b.Link(0.92f, mask.Node, "Width"); b.Link(0.99f, mask.Node, "Height"); b.Link(0.02f, mask.Node, "Radius");
				b.Finish(b.Color("Paint", { 0.72f, 0.70f, 0.64f }), 0.62f, b.Math("Multiply", mask, b.Smooth(0.36f, 0.46f, worn)));
				break;
			}
		}
		auto material = CreateRef<MaterialAsset>(look.Name);
		material->SetNodeGraph(b.Graph);
		material->SetUseNodeGraph(true);
		material->RebuildGraph();
		return material;
	}

}
