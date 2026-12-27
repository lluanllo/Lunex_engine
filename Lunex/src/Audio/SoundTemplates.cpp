#include "stpch.h"
#include "SoundGraph.h"

#include <map>

// Sound graphs to start from, with the places for the files empty

namespace Lunex::Sound {

	using namespace Graph;

	namespace {
		struct Builder {
			std::shared_ptr<NodeGraph> Graph = CreateGraph();
			ID Output = Graph->FindNodeByType(OutputType)->NodeID;

			ID Add(const char* type, float x, float y, std::map<std::string, std::string> properties = {}) {
				Node* n = Graph->AddNode(type, { x, y });
				for (auto& [key, value] : properties) n->Properties[key] = value;
				Graph->SyncSockets(*n);
				return n->NodeID;
			}
			void Link(ID from, ID to, const std::string& input = "Sound") {
				Graph->Connect(Graph->FindNode(from)->Outputs[0].PinID, Graph->FindNode(to)->FindInput(input)->PinID);
			}
			void Set(ID node, const std::string& input, float value) { Graph->FindNode(node)->FindInput(input)->DefaultValue.x = value; }
			void Text(ID node, const std::string& input, const char* text) { Graph->FindNode(node)->FindInput(input)->StringValue = text; }
			void End(ID last, float x) { Graph->FindNode(Output)->Position = { x, 0.0f }; Link(last, Output); }
			// A Random with that many clips
			ID Some(int count, float x, float y) {
				const ID random = Add("Sound.Random", x + 260.0f, y, { { "Inputs", std::to_string(count) } });
				for (int i = 0; i < count; i++) Link(Add(ClipType, x, y + static_cast<float>(i) * 250.0f), random, "Sound " + std::to_string(i + 1));
				return random;
			}
		};

		std::shared_ptr<NodeGraph> Variations() {
			Builder b;
			const ID vary = b.Add("Sound.Vary", 280.0f, 0.0f);
			b.Link(b.Some(3, -260.0f, 0.0f), vary);
			b.End(vary, 500.0f);
			return b.Graph;
		}

		std::shared_ptr<NodeGraph> ByDistance() {
			Builder b;
			const ID distance = b.Add("Sound.Distance", -260.0f, -140.0f), blend = b.Add("Sound.Blend", 20.0f, 0.0f, { { "Inputs", "3" } }), vary = b.Add("Sound.Vary", 280.0f, 0.0f);
			b.Link(distance, blend, "Value");
			const float at[] = { 5.0f, 40.0f, 120.0f };
			for (int i = 0; i < 3; i++) {
				b.Link(b.Add(ClipType, -260.0f, static_cast<float>(i) * 250.0f), blend, "Sound " + std::to_string(i + 1));
				b.Set(blend, "At " + std::to_string(i + 1), at[i]);
			}
			b.Link(blend, vary);
			b.End(vary, 500.0f);
			return b.Graph;
		}

		std::shared_ptr<NodeGraph> ByRevs() {
			Builder b;
			const ID revs = b.Add("Sound.Parameter", -320.0f, -220.0f), blend = b.Add("Sound.Blend", 0.0f, 0.0f, { { "Inputs", "3" } });
			b.Text(revs, "Name", "Revs");
			b.Link(revs, blend, "Value");
			const float at[] = { 1000.0f, 3500.0f, 7000.0f };
			for (int i = 0; i < 3; i++) {
				b.Link(b.Add(ClipType, -320.0f, static_cast<float>(i) * 250.0f, { { "Loop", "1" } }), blend, "Sound " + std::to_string(i + 1));
				b.Set(blend, "At " + std::to_string(i + 1), at[i]);
			}
			const ID map = b.Add("Sound.MapRange", 0.0f, -300.0f), adjust = b.Add("Sound.Adjust", 280.0f, 0.0f);
			b.Link(revs, map, "Value");
			b.Set(map, "From Min", 1000.0f); b.Set(map, "From Max", 7000.0f); b.Set(map, "To Min", 0.8f); b.Set(map, "To Max", 1.5f);
			b.Link(map, adjust, "Pitch");
			b.Link(blend, adjust);
			b.End(adjust, 520.0f);
			return b.Graph;
		}

		std::shared_ptr<NodeGraph> Ambience() {
			Builder b;
			const ID mix = b.Add("Sound.Mix", 760.0f, 0.0f);
			b.Link(b.Add(ClipType, 480.0f, -260.0f, { { "Loop", "1" } }), mix, "Sounds");
			const ID vary = b.Add("Sound.Vary", 260.0f, 0.0f), repeat = b.Add("Sound.Repeat", 500.0f, 20.0f), gap = b.Add("Sound.RandomValue", 260.0f, 170.0f);
			b.Link(b.Some(3, -260.0f, 0.0f), vary);
			b.Set(vary, "Volume", 0.4f);
			b.Link(vary, repeat);
			b.Set(gap, "Min", 2.0f); b.Set(gap, "Max", 9.0f);
			b.Link(gap, repeat, "Gap");
			b.Link(repeat, mix, "Sounds");
			b.End(mix, 980.0f);
			return b.Graph;
		}

		std::shared_ptr<NodeGraph> Surfaces() {
			Builder b;
			const ID sw = b.Add("Sound.Switch", 340.0f, 0.0f, { { "Inputs", "3" } }), vary = b.Add("Sound.Vary", 620.0f, 0.0f);
			const char* names[] = { "Stone", "Wood", "Grass" };
			for (int i = 0; i < 3; i++) {
				b.Text(sw, "Case " + std::to_string(i + 1), names[i]);
				b.Link(b.Some(2, -260.0f, static_cast<float>(i) * 520.0f), sw, "Sound " + std::to_string(i + 1));
			}
			b.Link(sw, vary);
			b.End(vary, 840.0f);
			return b.Graph;
		}

		std::shared_ptr<NodeGraph> InARow() {
			Builder b;
			const ID after = b.Add("Sound.After", 60.0f, 0.0f), repeat = b.Add("Sound.Repeat", -220.0f, 170.0f);
			b.Link(b.Add(ClipType, -220.0f, -100.0f), after, "Sounds");
			b.Link(b.Add(ClipType, -480.0f, 170.0f), repeat);
			b.Set(repeat, "Times", 4.0f);
			b.Link(repeat, after, "Sounds");
			b.Link(b.Add(ClipType, -220.0f, 340.0f), after, "Sounds");
			b.End(after, 320.0f);
			return b.Graph;
		}
	}

	const std::vector<Template>& Templates() {
		static const std::vector<Template> list = {
			{ "Variations", "One of several each time, a little different: impacts, clicks, doors", Variations },
			{ "Near, halfway and far", "A shot or an explosion that sounds different from far away", ByDistance },
			{ "Engine by its revs", "Loops that pass from one to the next with a game parameter, and the pitch that goes up", ByRevs },
			{ "Ambience", "A background that repeats, and now and then something on top: birds, creaks, thunder", Ambience },
			{ "By surface", "Footsteps or impacts: other sounds on each surface", Surfaces },
			{ "Start, middle and end", "One after another: the middle repeats as many times as needed", InARow },
		};
		return list;
	}

}
