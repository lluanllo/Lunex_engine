#include "stpch.h"
#include "SoundGraph.h"

#include "Graph/MathOperations.h"
#include "Graph/PinBuilders.h"

#include <algorithm>
#include <cstdlib>

// The nodes of sound graphs: what they are called, their sockets and their help

namespace Lunex::Sound {

	using namespace Graph;
	using namespace Graph::PinBuilders;

	namespace {
		const glm::vec4 kSounds{ 0.70f, 0.28f, 0.45f, 1.0f }, kChoose{ 0.56f, 0.38f, 0.12f, 1.0f }, kTime{ 0.24f, 0.36f, 0.62f, 1.0f },
			kLayers{ 0.40f, 0.26f, 0.56f, 1.0f }, kShape{ 0.14f, 0.44f, 0.42f, 1.0f }, kValues{ 0.26f, 0.42f, 0.24f, 1.0f };

		Pin Sound(const char* name = "Sound") { Pin p; p.Name = name; p.Type = PinType::Sound; p.HideValue = true; return p; }
		Pin Text(const char* name, const char* text) { Pin p; p.Name = name; p.Type = PinType::String; p.StringValue = text; return p; }
		int Count(const Node& n) { return std::clamp(std::atoi(Prop(n, "Inputs", "2").c_str()), 2, 12); }

		NodeTypeInfo Make(const char* type, const char* title, const char* category, const glm::vec4& color, const char* help, std::function<void(Node&)> build, float width = 190.0f) {
			NodeTypeInfo info;
			info.TypeName = type;
			info.Title = title;
			info.Category = category;
			info.HeaderColor = color;
			info.Description = help;
			info.Width = width;
			info.Build = std::move(build);
			return info;
		}
		// The ones that take a sound and give it back changed
		std::function<void(Node&)> Through(std::vector<Pin> values) {
			return [values = std::move(values)](Node& n) {
				n.Outputs = { Sound() };
				n.Inputs = { Sound() };
				n.Inputs.insert(n.Inputs.end(), values.begin(), values.end());
			};
		}
		std::function<void(Node&)> Gives(std::vector<Pin> values) {
			return [values = std::move(values)](Node& n) { n.Outputs = { Out("Value", PinType::Float) }; n.Inputs = values; };
		}

		NodeRegistry Build() {
			NodeRegistry r;
			{
				NodeTypeInfo info = Make(OutputType, "Output", "Output", { 0.36f, 0.36f, 0.40f, 1.0f }, "What is heard. The volume, bus and distance of the asset go on top", [](Node& n) { n.Inputs = { Sound() }; }, 130.0f);
				info.Unique = info.HiddenInMenu = true;
				r.Register(info);
			}

			// ---- Sounds ----
			{
				NodeTypeInfo info = Make(ClipType, "Clip", "Sounds", kSounds, "An audio file, or a stretch of it (From, To: seconds; To 0 is its end). Loop: over and over, without a gap", [](Node& n) {
					n.Outputs = { Sound() };
					n.Inputs = { F("Volume", 1.0f, 0.0f, 2.0f), F("Pitch", 1.0f, 0.25f, 4.0f) };
					n.Properties["File"] = "";
					n.Properties["Loop"] = "0";
					n.Properties["From"] = "0";
					n.Properties["To"] = "0";
				}, 210.0f);
				info.Toggles = { "Loop" };
				info.Numbers = { { "From", 0.0f, 3600.0f, false }, { "To", 0.0f, 3600.0f, false } };
				r.Register(info);
			}

			// ---- Choose ----
			{
				NodeTypeInfo info = Make("Sound.Random", "Random", "Choose", kChoose, "Plays one of its sounds. No repeats: all of them before one comes back. In order: the next one each time",
					[](Node& n) { n.Outputs = { Sound() }; n.Properties["Order"] = "No repeats"; n.Properties["Inputs"] = "3"; });
				info.Enums = { { "Order", { "No repeats", "Random", "In order" } } };
				info.Numbers = { { "Inputs", 2.0f, 12.0f, true } };
				info.Sockets = [](Node& n) {
					for (int i = 1; i <= Count(n); i++) {
						n.Inputs.push_back(Sound(("Sound " + std::to_string(i)).c_str()));
						n.Inputs.push_back(Labeled(F(("Chance " + std::to_string(i)).c_str(), 1.0f, 0.0f, 1.0f), "chance"));
					}
					return true;
				};
				info.PinVisible = [](const Node& n, const Pin& p) { return p.Type != PinType::Float || Prop(n, "Order") == "Random"; };
				r.Register(info);
			}
			{
				NodeTypeInfo info = Make("Sound.Switch", "Switch", "Choose", kChoose, "Plays the sound of the value that a switch of the entity (or a state of the game) has now: Surface = Wood, Weather = Rain",
					[](Node& n) { n.Outputs = { Sound() }; n.Inputs = { Text("Group", "Surface"), Sound("Any other") }; n.Properties["Inputs"] = "2"; }, 210.0f);
				info.Numbers = { { "Inputs", 2.0f, 12.0f, true } };
				info.Sockets = [](Node& n) {
					for (int i = 1; i <= Count(n); i++) {
						n.Inputs.push_back(Labeled(Text(("Case " + std::to_string(i)).c_str(), ""), "when it is..."));
						n.Inputs.push_back(Labeled(Sound(("Sound " + std::to_string(i)).c_str()), "plays"));
					}
					return true;
				};
				r.Register(info);
			}
			r.Register(Make("Sound.Chance", "Chance", "Choose", kChoose, "Sometimes it plays and sometimes it does not", Through({ F("Chance", 0.5f, 0.0f, 1.0f) }), 160.0f));
			r.Register(Make("Sound.OnlyIf", "Only If", "Choose", kChoose, "Plays only when the value is between the two, at the moment it has to begin", Through({ F("Value", 0.0f), F("From", 0.5f), F("To", 1.0f) }), 160.0f));

			// ---- Time ----
			r.Register(Make("Sound.After", "One After Another", "Time", kTime, "Its sounds in a row, in the order they are linked. Overlap: seconds that each one begins before the last one ends",
				[](Node& n) { n.Outputs = { Sound() }; n.Inputs = { Multi(Sound("Sounds")), F("Overlap", 0.0f, 0.0f, 10.0f) }; }));
			r.Register(Make("Sound.Repeat", "Repeat", "Time", kTime, "Again and again: each time it chooses anew. Times 0: until it is stopped. Gap: seconds in between (a Random value makes it irregular)",
				Through({ I("Times", 0, 0, 100), F("Gap", 0.0f, 0.0f, 60.0f) }), 160.0f));
			r.Register(Make("Sound.Delay", "Delay", "Time", kTime, "Waits before it begins", Through({ F("Seconds", 0.5f, 0.0f, 30.0f) }), 160.0f));

			// ---- Layers ----
			r.Register(Make("Sound.Mix", "Mix", "Layers", kLayers, "All its sounds at once", [](Node& n) { n.Outputs = { Sound() }; n.Inputs = { Multi(Sound("Sounds")) }; }, 150.0f));
			{
				NodeTypeInfo info = Make("Sound.Blend", "Blend", "Layers", kLayers,
					"Layers that pass from one to the next as the value moves: a shot heard near, halfway and far (Distance), or an engine by its revs (Parameter). Each one is heard alone at its own value",
					[](Node& n) { n.Outputs = { Sound() }; n.Inputs = { F("Value", 0.0f) }; n.Properties["Inputs"] = "2"; });
				info.Numbers = { { "Inputs", 2.0f, 12.0f, true } };
				info.Sockets = [](Node& n) {
					for (int i = 1; i <= Count(n); i++) {
						n.Inputs.push_back(Sound(("Sound " + std::to_string(i)).c_str()));
						n.Inputs.push_back(Labeled(F(("At " + std::to_string(i)).c_str(), static_cast<float>(i - 1) * 20.0f), "at"));
					}
					return true;
				};
				r.Register(info);
			}

			// ---- Shape ----
			r.Register(Make("Sound.Adjust", "Adjust", "Shape", kShape, "Volume, pitch and muffling of what is under it. Link values to move them while it sounds. Low Pass: only what is under those Hz is heard (20000: everything)",
				Through({ F("Volume", 1.0f, 0.0f, 2.0f), F("Pitch", 1.0f, 0.25f, 4.0f), F("Low Pass", 20000.0f, 40.0f, 20000.0f) })));
			r.Register(Make("Sound.Vary", "Vary", "Shape", kShape, "A little different every time, so that it does not tire. Pitch in semitones", Through({ F("Volume", 0.1f, 0.0f, 1.0f), F("Pitch", 1.0f, 0.0f, 12.0f) }), 160.0f));
			r.Register(Make("Sound.Fade", "Fade", "Shape", kShape, "Comes in and goes out little by little, in seconds", Through({ F("In", 0.5f, 0.0f, 30.0f), F("Out", 0.5f, 0.0f, 30.0f) }), 160.0f));

			// ---- Values ----
			r.Register(Make("Sound.Parameter", "Parameter", "Values", kValues, "A game parameter: that of the entity that plays it, or the global one. Scripts and blueprints set them, and Audio Parameter components",
				Gives({ Text("Name", "Intensity") }), 160.0f));
			r.Register(Make("Sound.Distance", "Distance", "Values", kValues, "Metres to who is listening", Gives({}), 140.0f));
			r.Register(Make("Sound.Time", "Time", "Values", kValues, "Seconds since the node it feeds began", Gives({}), 140.0f));
			r.Register(Make("Sound.RandomValue", "Random Value", "Values", kValues, "A different number each time the node it feeds begins", Gives({ F("Min", 0.0f), F("Max", 1.0f) }), 160.0f));
			{
				NodeTypeInfo info = Make("Sound.Wave", "Wave", "Values", kValues, "Goes up and down on its own: a siren, a flutter, wind. Wander has no pattern", Gives({ F("Rate", 1.0f, 0.0f, 30.0f), F("Min", 0.0f), F("Max", 1.0f) }), 160.0f);
				info.Enums = { { "Shape", { "Sine", "Triangle", "Square", "Wander" } } };
				r.Register(info);
			}
			{
				NodeTypeInfo info = Make("Sound.Math", "Math", "Values", kValues, "", Gives({ F("A", 0.0f), F("B", 0.0f), F("C", 0.0f) }), 160.0f);
				info.Enums = { { "Operation", MathOperations::MathList() } };
				info.PinVisible = MathOperations::MathPinVisible;
				r.Register(info);
			}
			{
				NodeTypeInfo info = Make("Sound.MapRange", "Map Range", "Values", kValues, "From one range to another: revs 1000..7000 to pitch 0.8..2",
					Gives({ F("Value", 0.0f), F("From Min", 0.0f), F("From Max", 1.0f), F("To Min", 0.0f), F("To Max", 1.0f) }), 170.0f);
				info.Enums = { { "Interpolation", { "Linear", "Stepped Linear", "Smooth Step", "Smoother Step" } } };
				r.Register(info);
			}
			r.Register(Make("Sound.Curve", "Curve", "Values", kValues, "Draw how it changes. The curve goes from 0 to 1 on both sides; the numbers say what those are",
				[](Node& n) {
					n.Outputs = { Out("Value", PinType::Float) };
					n.Inputs = { F("Value", 0.0f), F("From Min", 0.0f), F("From Max", 1.0f), F("To Min", 0.0f), F("To Max", 1.0f) };
					n.Properties["Curve C"] = "0,0;1,1";
				}, 190.0f));
			return r;
		}
	}

	const NodeRegistry& Registry() { static const NodeRegistry registry = Build(); return registry; }

	std::shared_ptr<NodeGraph> CreateGraph() {
		auto graph = std::make_shared<NodeGraph>(&Registry());
		graph->AddNode(OutputType, { 420.0f, 0.0f });
		return graph;
	}

}
