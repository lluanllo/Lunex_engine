// Sound graphs without a device: what starts, when, and how it is heard

#include "../Suite.h"
#include "stpch.h"
#include "Audio/SoundGraph.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>

namespace Suite_SoundGraph {

	using namespace Lunex;
	using namespace Lunex::Graph;

	int g_Pass = 0, g_Fail = 0;
	void Check(bool ok, const char* what) {
		if (ok) { g_Pass++; return; }
		g_Fail++;
		printf("FAIL %s\n", what);
	}
	bool Near(double a, double b, double by = 1e-3) { return std::abs(a - b) < by; }

	// A game that is only its values: every clip "n" lasts n seconds ("2.5" two and a half)
	struct Game {
		std::map<std::string, float> Parameters;
		std::map<std::string, std::string> Switches;
		Sound::Listening In;
		Game() {
			In.Parameter = [this](const std::string& n) { return Parameters.count(n) ? Parameters[n] : 0.0f; };
			In.Switch = [this](const std::string& n) { return Switches.count(n) ? Switches[n] : std::string(); };
			In.Length = [](const std::string& f) { return std::atof(f.c_str()); };
		}
	};

	Node* Add(NodeGraph& g, const char* type) { return g.AddNode(type); }
	ID Clip(NodeGraph& g, const char* file) { Node* n = Add(g, Sound::ClipType); n->Properties["File"] = file; return n->NodeID; }
	void Link(NodeGraph& g, ID from, ID to, const char* input) {
		const Node* a = g.FindNode(from);
		Check(g.Connect(a->Outputs[0].PinID, g.FindNode(to)->FindInput(input)->PinID) != nullptr, "two sockets that go together are linked");
	}
	void Out(NodeGraph& g, ID from) { Link(g, from, g.FindNodeByType(Sound::OutputType)->NodeID, "Sound"); }
	void Set(NodeGraph& g, ID node, const char* input, float value) { g.FindNode(node)->FindInput(input)->DefaultValue.x = value; }

	struct Start { std::string File; double At; };
	// Goes through it as the engine does, 60 times a second
	std::vector<Start> Play(Sound::Run& run, const Game& game, double seconds, double from = 0.0) {
		std::vector<Start> out;
		std::set<uint32_t> seen;
		for (double t = from; t <= from + seconds && !run.Done(); t += 1.0 / 60.0) {
			run.Step(t, game.In);
			for (const Sound::Part& p : run.Parts()) if (seen.insert(p.ID).second) out.push_back({ p.File, p.Start });
		}
		return out;
	}

	void Row() {
		auto g = Sound::CreateGraph();
		const ID a = Clip(*g, "1"), b = Clip(*g, "2"), c = Clip(*g, "0.5"), after = Add(*g, "Sound.After")->NodeID;
		for (ID id : { a, b, c }) Link(*g, id, after, "Sounds");
		Out(*g, after);
		Game game;
		{
			Sound::Run run(Sound::Compile(*g), 1);
			const auto s = Play(run, game, 10.0);
			Check(s.size() == 3 && s[0].File == "1" && s[1].File == "2" && s[2].File == "0.5", "one after another, in the order they are linked");
			Check(s.size() == 3 && Near(s[1].At, 1.0) && Near(s[2].At, 3.0), "each one starts exactly where the last one ends");
			Check(run.Done(), "it ends with the last one");
		}
		Set(*g, after, "Overlap", 0.25f);
		{
			Sound::Run run(Sound::Compile(*g), 1);
			const auto s = Play(run, game, 10.0);
			Check(s.size() == 3 && Near(s[1].At, 0.75) && Near(s[2].At, 2.5), "overlap");
		}
		// Only a stretch of the second one
		{
			Set(*g, after, "Overlap", 0.0f);
			g->FindNode(b)->Properties["From"] = "0.5";
			g->FindNode(b)->Properties["To"] = "1.25";
			Sound::Run run(Sound::Compile(*g), 1);
			const auto s = Play(run, game, 10.0);
			Check(s.size() == 3 && Near(s[1].At, 1.0) && Near(s[2].At, 1.75), "a stretch of a file lasts what the stretch does");
			g->FindNode(b)->Properties["From"] = g->FindNode(b)->Properties["To"] = "0";
		}
		// The engine knows better when a clip ends: the pitch went up halfway
		{
			Set(*g, after, "Overlap", 0.0f);
			Sound::Run run(Sound::Compile(*g), 1);
			run.Step(0.0, game.In);
			run.Parts()[0].End = 0.6;
			const auto s = Play(run, game, 10.0, 0.1);
			Check(std::any_of(s.begin(), s.end(), [](const Start& x) { return x.File == "2" && Near(x.At, 0.6); }), "the next one follows the end it really had");
		}
	}

	void Choice() {
		auto g = Sound::CreateGraph();
		Node* random = Add(*g, "Sound.Random");
		const ID id = random->NodeID;
		Check(random->FindInput("Sound 3") && !random->FindInput("Sound 4"), "three sockets at the start");
		random->Properties["Inputs"] = "4";
		Check(g->SyncSockets(*random) && random->FindInput("Sound 4"), "and one more when it is asked for");
		const char* files[] = { "1", "1.1", "1.2", "1.3" };
		for (int i = 0; i < 4; i++) Link(*g, Clip(*g, files[i]), id, ("Sound " + std::to_string(i + 1)).c_str());
		Out(*g, id);
		Game game;
		auto program = Sound::Compile(*g);
		auto one = [&](uint32_t seed) { Sound::Run run(program, seed); run.Step(0.0, game.In); return run.Parts().empty() ? std::string() : run.Parts()[0].File; };
		bool all = true, twice = false;
		std::string last;
		for (int round = 0; round < 20; round++) {
			std::set<std::string> seen;
			for (int i = 0; i < 4; i++) { const std::string now = one(static_cast<uint32_t>(round * 4 + i)); twice |= now == last; last = now; seen.insert(now); }
			all &= seen.size() == 4;
		}
		Check(all, "no repeats: all of them before one comes back");
		Check(!twice, "and never the same one twice in a row");

		g->FindNode(id)->Properties["Order"] = "In order";
		program = Sound::Compile(*g);
		Check(one(1) == "1" && one(2) == "1.1" && one(3) == "1.2" && one(4) == "1.3" && one(5) == "1", "in order, and round again");

		g->FindNode(id)->Properties["Order"] = "Random";
		for (int i = 1; i <= 4; i++) Set(*g, id, ("Chance " + std::to_string(i)).c_str(), i == 2 ? 0.75f : i == 3 ? 0.25f : 0.0f);
		program = Sound::Compile(*g);
		std::map<std::string, int> times;
		for (uint32_t i = 0; i < 4000; i++) times[one(i)]++;
		Check(times.size() == 2 && std::abs(times["1.1"] / 4000.0 - 0.75) < 0.04, "by chance: as often as they say");
	}

	void Switches() {
		auto g = Sound::CreateGraph();
		const ID sw = Add(*g, "Sound.Switch")->NodeID;
		g->FindNode(sw)->FindInput("Case 1")->StringValue = "Wood";
		g->FindNode(sw)->FindInput("Case 2")->StringValue = "Snow";
		Link(*g, Clip(*g, "1"), sw, "Sound 1");
		Link(*g, Clip(*g, "2"), sw, "Sound 2");
		Link(*g, Clip(*g, "3"), sw, "Any other");
		Out(*g, sw);
		Node* node = g->FindNode(sw);
		node->Properties["Inputs"] = "3";
		g->SyncSockets(*node);
		Check(g->FindNode(sw)->FindInput("Case 2")->StringValue == "Snow", "what was written stays when there are more sockets");
		Game game;
		const auto now = [&](const char* surface) {
			game.Switches["Surface"] = surface;
			Sound::Run run(Sound::Compile(*g), 5);
			run.Step(0.0, game.In);
			return run.Parts().empty() ? std::string() : run.Parts()[0].File;
		};
		Check(now("Wood") == "1" && now("Snow") == "2" && now("Glass") == "3" && now("") == "3", "a switch: its own sound, or that of any other");
		Check(Sound::Compile(*g)->Switches == std::vector<std::string>{ "Surface" }, "it says which switches it uses");

		// Saved and read
		NodeGraph copy(&Sound::Registry());
		Check(copy.FromText(g->ToText()), "it is read back");
		game.Switches["Surface"] = "Snow";
		Sound::Run run(Sound::Compile(copy), 5);
		run.Step(0.0, game.In);
		Check(run.Parts().size() == 1 && run.Parts()[0].File == "2", "and it does the same");
	}

	void Repeats() {
		Game game;
		auto g = Sound::CreateGraph();
		const ID repeat = Add(*g, "Sound.Repeat")->NodeID;
		Link(*g, Clip(*g, "0.5"), repeat, "Sound");
		Out(*g, repeat);
		Set(*g, repeat, "Times", 3.0f);
		Set(*g, repeat, "Gap", 0.25f);
		{
			Sound::Run run(Sound::Compile(*g), 2);
			const auto s = Play(run, game, 10.0);
			Check(s.size() == 3 && Near(s[1].At, 0.75) && Near(s[2].At, 1.5) && run.Done(), "three times with a gap, and it ends");
		}
		Set(*g, repeat, "Times", 0.0f);
		{
			Sound::Run run(Sound::Compile(*g), 2);
			const auto s = Play(run, game, 60.0);
			Check(s.size() >= 80 && !run.Done(), "times 0: until it is stopped");
			Check(run.Parts().size() <= 2, "what ended does not pile up");
		}
		// An irregular gap
		const ID gap = Add(*g, "Sound.RandomValue")->NodeID;
		Set(*g, gap, "Min", 1.0f);
		Set(*g, gap, "Max", 3.0f);
		Link(*g, gap, repeat, "Gap");
		{
			Sound::Run run(Sound::Compile(*g), 2);
			const auto s = Play(run, game, 60.0);
			std::set<int> different;
			bool inside = true;
			for (size_t i = 1; i < s.size(); i++) { const double d = s[i].At - s[i - 1].At - 0.5; inside &= d > 0.99 && d < 3.01; different.insert(static_cast<int>(d * 100.0)); }
			Check(inside && different.size() > s.size() / 2, "a random gap is another one each time");
		}
		// What makes no sound does not hang
		auto silent = Sound::CreateGraph();
		const ID loop = Add(*silent, "Sound.Repeat")->NodeID, never = Add(*silent, "Sound.Chance")->NodeID;
		Set(*silent, never, "Chance", 0.0f);
		Link(*silent, Clip(*silent, "1"), never, "Sound");
		Link(*silent, never, loop, "Sound");
		Out(*silent, loop);
		Sound::Run run(Sound::Compile(*silent), 3);
		Check(Play(run, game, 5.0).empty(), "to repeat nothing is silence, and it goes on");
	}

	void Layers() {
		Game game;
		auto g = Sound::CreateGraph();
		const ID blend = Add(*g, "Sound.Blend")->NodeID, distance = Add(*g, "Sound.Distance")->NodeID;
		Link(*g, distance, blend, "Value");
		Link(*g, Clip(*g, "9"), blend, "Sound 1");
		Link(*g, Clip(*g, "8"), blend, "Sound 2");
		Set(*g, blend, "At 1", 10.0f);
		Set(*g, blend, "At 2", 50.0f);
		Out(*g, blend);
		Sound::Run run(Sound::Compile(*g), 4);
		run.Step(0.0, game.In);
		Check(run.Parts().size() == 2, "both layers sound");
		const auto at = [&](float metres) { game.In.Distance = metres; return std::pair(run.Evaluate(run.Parts()[0], 1.0, game.In).Volume, run.Evaluate(run.Parts()[1], 1.0, game.In).Volume); };
		Check(Near(at(2.0f).first, 1.0) && Near(at(2.0f).second, 0.0), "near: only the first");
		Check(Near(at(80.0f).first, 0.0) && Near(at(80.0f).second, 1.0), "far: only the second");
		const auto [a, b] = at(30.0f);
		Check(Near(a, b) && Near(a * a + b * b, 1.0), "halfway: the two, with the same power as one");
	}

	void Moving() {
		Game game;
		auto g = Sound::CreateGraph();
		const ID adjust = Add(*g, "Sound.Adjust")->NodeID, revs = Add(*g, "Sound.Parameter")->NodeID, map = Add(*g, "Sound.MapRange")->NodeID;
		g->FindNode(revs)->FindInput("Name")->StringValue = "Revs";
		Link(*g, revs, map, "Value");
		Set(*g, map, "From Min", 1000.0f); Set(*g, map, "From Max", 7000.0f); Set(*g, map, "To Min", 0.5f); Set(*g, map, "To Max", 2.0f);
		Link(*g, map, adjust, "Pitch");
		Set(*g, adjust, "Low Pass", 800.0f);
		const ID clip = Clip(*g, "4");
		g->FindNode(clip)->Properties["Loop"] = "1";
		Link(*g, clip, adjust, "Sound");
		Out(*g, adjust);
		const auto program = Sound::Compile(*g);
		Check(program->Parameters == std::vector<std::string>{ "Revs" } && program->Problems.empty(), "it says which parameters it uses");
		Sound::Run run(program, 5);
		game.Parameters["Revs"] = 1000.0f;
		run.Step(0.0, game.In);
		Check(run.Parts().size() == 1 && run.Parts()[0].Loop, "a loop");
		const auto pitch = [&](float r) { game.Parameters["Revs"] = r; return run.Evaluate(run.Parts()[0], 2.0, game.In).Pitch; };
		Check(Near(pitch(1000.0f), 0.5) && Near(pitch(7000.0f), 2.0) && Near(pitch(4000.0f), 1.25), "the pitch follows a parameter while it sounds");
		Check(Near(run.Evaluate(run.Parts()[0], 2.0, game.In).LowPass, 800.0), "muffled");
		// A number changed in the editor is heard without starting again
		Set(*g, adjust, "Low Pass", 400.0f);
		Check(run.Replace(Sound::Compile(*g)) && Near(run.Evaluate(run.Parts()[0], 2.0, game.In).LowPass, 400.0), "a number is changed while it sounds");
		Clip(*g, "7");
		Check(run.Replace(Sound::Compile(*g)), "a node that is not linked changes nothing");
		g->FindNode(clip)->Properties["File"] = "5";
		Check(!run.Replace(Sound::Compile(*g)), "another file needs to start again");
	}

	void Fades() {
		Game game;
		auto g = Sound::CreateGraph();
		const ID fade = Add(*g, "Sound.Fade")->NodeID, after = Add(*g, "Sound.After")->NodeID;
		Link(*g, Clip(*g, "2"), after, "Sounds");
		Link(*g, Clip(*g, "2"), after, "Sounds");
		Link(*g, after, fade, "Sound");
		Out(*g, fade);
		Set(*g, fade, "In", 1.0f);
		Set(*g, fade, "Out", 1.0f);
		Sound::Run run(Sound::Compile(*g), 6);
		std::map<int, float> volume;
		for (int i = 0; i <= 400; i++) {
			const double t = i / 100.0;
			run.Step(t, game.In);
			for (const Sound::Part& p : run.Parts()) if (p.Start <= t && t < p.End) volume[i] = run.Evaluate(p, t, game.In).Volume;
		}
		Check(Near(volume[50], 0.5, 0.02) && Near(volume[190], 1.0) && Near(volume[210], 1.0) && Near(volume[350], 0.5, 0.02), "in at the beginning and out at the end of the whole, not of each clip");
	}

	void Groups() {
		Game game;
		auto g = Sound::CreateGraph();
		const ID clip = Clip(*g, "1"), vary = Add(*g, "Sound.Vary")->NodeID, delay = Add(*g, "Sound.Delay")->NodeID;
		Link(*g, clip, vary, "Sound");
		Link(*g, vary, delay, "Sound");
		Set(*g, delay, "Seconds", 2.0f);
		Out(*g, delay);
		const ID group = g->MakeGroup({ vary, delay });
		Check(group != 0, "a group");
		Sound::Run run(Sound::Compile(*g), 7);
		const auto s = Play(run, game, 10.0);
		Check(s.size() == 1 && s[0].File == "1" && Near(s[0].At, 2.0), "the nodes of a group work the same");
	}

	void Wrong() {
		auto g = Sound::CreateGraph();
		Check(Sound::Compile(*g)->Problems.size() == 1 && Sound::Run(Sound::Compile(*g), 1).Done(), "nothing linked: it says so, and ends");
		const ID a = Add(*g, "Sound.Vary")->NodeID, b = Add(*g, "Sound.Fade")->NodeID;
		Link(*g, a, b, "Sound");
		Link(*g, b, a, "Sound");
		Out(*g, a);
		Check(!Sound::Compile(*g)->Problems.empty(), "a circle is a problem, not a hang");
		const Node* clip = g->FindNode(Clip(*g, "1"));
		const Node* number = Add(*g, "Sound.Distance");
		Check(!g->CanConnect(g->FindNode(number->NodeID)->Outputs[0].PinID, g->FindNode(a)->FindInput("Sound")->PinID), "a number is not a sound");
		(void)clip;
	}

	void Templates() {
		Game game;
		for (const Sound::Template& t : Sound::Templates()) {
			auto g = t.Make();
			for (Node& n : g->GetNodes()) if (n.TypeName == Sound::ClipType) n.Properties["File"] = "0.4";
			g->Touch();
			const auto program = Sound::Compile(*g);
			Check(program->Problems.empty(), t.Name);
			// Every node reaches the output
			Check(program->Used.size() == g->GetNodes().size(), t.Name);
			Sound::Run run(program, 9);
			Check(!Play(run, game, 1.0).empty() || std::string(t.Name) == "By surface", t.Name);
		}
	}

	int Run() {
		g_Pass = g_Fail = 0;
		Row();
		Choice();
		Switches();
		Repeats();
		Layers();
		Moving();
		Fades();
		Groups();
		Wrong();
		Templates();
		printf("%d ok, %d failed\n", g_Pass, g_Fail);
		return g_Fail;
	}

	static LunexTests::Registrar s_Registrar("SoundGraph", Run);

}
