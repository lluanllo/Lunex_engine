#include "stpch.h"
#include "SoundGraph.h"

#include "Graph/MathOperations.h"
#include "Graph/PinBuilders.h"
#include "Graph/RampCurve.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <deque>
#include <map>

namespace Lunex::Sound {

	using namespace Graph;
	using PinBuilders::Prop;

	namespace {
		constexpr double kForever = std::numeric_limits<double>::infinity();
		constexpr double kShortest = 0.05;   // of what repeats: something that makes no sound would repeat without end

		uint32_t Mix(uint32_t x) { x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16; return x; }
		// 0..1, always the same for the same two
		float Chance(uint32_t seed, uint32_t of) { return static_cast<float>(Mix(seed * 0x9E3779B9u + of * 0x85EBCA6Bu + 1u) >> 8) / 16777216.0f; }

		int OptionOf(const std::vector<std::string>& options, const std::string& text) {
			const auto it = std::find(options.begin(), options.end(), text);
			return it == options.end() ? 0 : static_cast<int>(it - options.begin());
		}

		// ---- Compiler ----
		// Where a node is: the graph, and the group node it is inside of
		struct Scope { const NodeGraph* Graph = nullptr; const Node* Group = nullptr; const Scope* Up = nullptr; };
		// What feeds an input: a node, or the number written in a socket
		struct Source { const Scope* In = nullptr; const Node* From = nullptr; const Pin* Written = nullptr; };

		struct Compiler {
			std::shared_ptr<Program> Out = std::make_shared<Program>();
			std::deque<Scope> Scopes;
			std::map<std::pair<const Scope*, ID>, int> Ops, Values;
			int Depth = 0;
			static constexpr int kBusy = -2;

			template<typename T> static void Once(std::vector<T>& list, const T& item) { if (std::find(list.begin(), list.end(), item) == list.end()) list.push_back(item); }
			void Problem(const Node& node, const char* text) { Out->Problems.emplace_back(node.NodeID, text); }

			const Scope* Inside(const Scope* up, const Node& group) {
				for (const Scope& s : Scopes) if (s.Up == up && s.Group == &group) return &s;
				return &Scopes.emplace_back(Scope{ group.Subgraph.get(), &group, up });
			}

			// Goes in and out of groups until a node of sounds
			Source Follow(const Scope* scope, const Node* node, const Pin* pin) {
				for (int i = 0; node && i < 64; i++) {
					const Pin* input = nullptr;
					if (node->IsGroup() && node->Subgraph) {
						scope = Inside(scope, *node);
						const Node* end = scope->Graph->FindNodeByType(GroupOutputType);
						input = end ? end->FindInput(pin->Name) : nullptr;
					}
					else if (node->TypeName == GroupInputType && scope->Group) {
						input = scope->Group->FindInput(pin->Name);
						scope = scope->Up;
					}
					else return { scope, node, nullptr };
					if (!input) return {};
					std::tie(node, pin) = scope->Graph->GetSource(input->PinID);
					if (!node) return { scope, nullptr, input };
				}
				return {};
			}
			Source Of(const Scope* scope, const Pin& input) {
				const auto [node, pin] = scope->Graph->GetSource(input.PinID);
				return node ? Follow(scope, node, pin) : Source{ scope, nullptr, &input };
			}

			int Constant(float number) { Value v; v.Number = number; Out->Values.push_back(v); return static_cast<int>(Out->Values.size()) - 1; }

			int Number(const Scope* scope, const Node& node, const char* name) {
				const Pin* pin = node.FindInput(name);
				if (!pin) return Constant(0.0f);
				const Source source = Of(scope, *pin);
				if (!source.From) return Constant(source.Written ? source.Written->DefaultValue.x : 0.0f);
				return ValueOf(source.In, *source.From);
			}

			int ValueOf(const Scope* scope, const Node& node) {
				const auto key = std::make_pair(scope, node.NodeID);
				if (const auto it = Values.find(key); it != Values.end()) {
					if (it->second != kBusy) return it->second;
					Problem(node, "goes around in a circle");
					return Constant(0.0f);
				}
				Values[key] = kBusy;
				Once(Out->Used, node.NodeID);
				Value v;
				const auto take = [&](std::initializer_list<const char*> names) { int i = 0; for (const char* n : names) v.In[i++] = Number(scope, node, n); };
				const std::string& type = node.TypeName;
				if (type == "Sound.Parameter") {
					v.What = Value::Kind::Parameter;
					if (const Pin* name = node.FindInput("Name")) v.Name = name->StringValue;
					if (v.Name.empty()) Problem(node, "no name");
					else Once(Out->Parameters, v.Name);
				}
				else if (type == "Sound.Distance") v.What = Value::Kind::Distance;
				else if (type == "Sound.Time") v.What = Value::Kind::Time;
				else if (type == "Sound.RandomValue") { v.What = Value::Kind::Random; take({ "Min", "Max" }); }
				else if (type == "Sound.Wave") {
					v.What = Value::Kind::Wave;
					v.Option = OptionOf({ "Sine", "Triangle", "Square", "Wander" }, Prop(node, "Shape"));
					take({ "Rate", "Min", "Max" });
				}
				else if (type == "Sound.Math") { v.What = Value::Kind::Math; v.Option = std::max(MathOperations::MathIndex(Prop(node, "Operation", "Add")), 0); take({ "A", "B", "C" }); }
				else if (type == "Sound.MapRange" || type == "Sound.Curve") {
					v.What = type == "Sound.Curve" ? Value::Kind::Curve : Value::Kind::MapRange;
					if (v.What == Value::Kind::Curve) v.Points = ParseCurve(Prop(node, "Curve C", "0,0;1,1"));
					else v.Option = OptionOf({ "Linear", "Stepped Linear", "Smooth Step", "Smoother Step" }, Prop(node, "Interpolation"));
					take({ "Value", "From Min", "From Max", "To Min", "To Max" });
				}
				Out->Values.push_back(std::move(v));
				return Values[key] = static_cast<int>(Out->Values.size()) - 1;
			}

			int SoundOf(const Scope* scope, const Pin* input) {
				if (!input) return -1;
				const Source source = Of(scope, *input);
				return source.From ? OpOf(source.In, *source.From) : -1;
			}

			int OpOf(const Scope* scope, const Node& node) {
				const auto key = std::make_pair(scope, node.NodeID);
				if (const auto it = Ops.find(key); it != Ops.end()) {
					if (it->second == kBusy) { Problem(node, "goes around in a circle"); return -1; }
					return it->second;
				}
				static const std::map<std::string, Op::Kind> kinds = { { ClipType, Op::Kind::Clip }, { "Sound.Random", Op::Kind::Random }, { "Sound.Switch", Op::Kind::Switch }, { "Sound.Chance", Op::Kind::Chance },
					{ "Sound.OnlyIf", Op::Kind::OnlyIf }, { "Sound.After", Op::Kind::After }, { "Sound.Repeat", Op::Kind::Repeat }, { "Sound.Delay", Op::Kind::Delay }, { "Sound.Mix", Op::Kind::Mix },
					{ "Sound.Blend", Op::Kind::Blend }, { "Sound.Adjust", Op::Kind::Adjust }, { "Sound.Vary", Op::Kind::Vary }, { "Sound.Fade", Op::Kind::Fade } };
				const auto kind = kinds.find(node.TypeName);
				if (kind == kinds.end()) return -1;
				Ops[key] = kBusy;
				Once(Out->Used, node.NodeID);

				Op op;
				op.What = kind->second;
				op.Node = node.NodeID;
				const auto take = [&](std::initializer_list<const char*> names) { for (const char* n : names) op.Values.push_back(Number(scope, node, n)); };
				const int count = std::clamp(std::atoi(Prop(node, "Inputs", "2").c_str()), 2, 12);
				const auto numbered = [&](const char* name, int i) { return node.FindInput(std::string(name) + " " + std::to_string(i)); };
				switch (op.What) {
					case Op::Kind::Clip:
						op.Text = Prop(node, "File");
						op.Loop = Prop(node, "Loop") == "1";
						op.Slice = { static_cast<float>(std::atof(Prop(node, "From").c_str())), static_cast<float>(std::atof(Prop(node, "To").c_str())) };
						take({ "Volume", "Pitch" });
						if (op.Text.empty()) Problem(node, "no file");
						else Once(Out->Files, op.Text);
						break;
					case Op::Kind::Random:
						op.Option = OptionOf({ "No repeats", "Random", "In order" }, Prop(node, "Order"));
						for (int i = 1; i <= count; i++) { op.Sounds.push_back(SoundOf(scope, numbered("Sound", i))); op.Values.push_back(Number(scope, node, ("Chance " + std::to_string(i)).c_str())); }
						break;
					case Op::Kind::Switch:
						if (const Pin* group = node.FindInput("Group")) op.Text = group->StringValue;
						if (op.Text.empty()) Problem(node, "no switch");
						else Once(Out->Switches, op.Text);
						op.Sounds.push_back(SoundOf(scope, node.FindInput("Any other")));
						op.Cases.emplace_back();
						for (int i = 1; i <= count; i++) {
							const Pin* name = numbered("Case", i);
							op.Cases.push_back(name ? name->StringValue : "");
							op.Sounds.push_back(SoundOf(scope, numbered("Sound", i)));
						}
						break;
					case Op::Kind::Blend:
						take({ "Value" });
						for (int i = 1; i <= count; i++) { op.Sounds.push_back(SoundOf(scope, numbered("Sound", i))); op.Values.push_back(Number(scope, node, ("At " + std::to_string(i)).c_str())); }
						break;
					case Op::Kind::After: case Op::Kind::Mix:
						if (const Pin* many = node.FindInput("Sounds"))
							for (const auto& [from, pin] : scope->Graph->GetSources(many->PinID))
								if (const Source source = Follow(scope, from, pin); source.From)
									if (const int sound = OpOf(source.In, *source.From); sound >= 0) op.Sounds.push_back(sound);
						if (op.What == Op::Kind::After) take({ "Overlap" });
						break;
					default:
						op.Sounds.push_back(SoundOf(scope, node.FindInput("Sound")));
						switch (op.What) {
							case Op::Kind::Chance: take({ "Chance" }); break;
							case Op::Kind::OnlyIf: take({ "Value", "From", "To" }); break;
							case Op::Kind::Repeat: take({ "Times", "Gap" }); break;
							case Op::Kind::Delay: take({ "Seconds" }); break;
							case Op::Kind::Adjust: take({ "Volume", "Pitch", "Low Pass" }); break;
							case Op::Kind::Vary: take({ "Volume", "Pitch" }); break;
							case Op::Kind::Fade: take({ "In", "Out" }); break;
							default: break;
						}
				}
				if (op.What != Op::Kind::Clip && std::none_of(op.Sounds.begin(), op.Sounds.end(), [](int s) { return s >= 0; })) Problem(node, "no sound linked");
				Out->Ops.push_back(std::move(op));
				Out->Turns.emplace_back();
				return Ops[key] = static_cast<int>(Out->Ops.size()) - 1;
			}
		};
	}

	std::shared_ptr<Program> Compile(const NodeGraph& graph) {
		Compiler c;
		const Scope* root = &c.Scopes.emplace_back(Scope{ &graph });
		if (const Node* output = graph.FindNodeByType(OutputType)) {
			c.Out->Root = c.SoundOf(root, output->FindInput("Sound"));
			c.Out->Used.push_back(output->NodeID);
			if (c.Out->Root < 0) c.Problem(*output, "no sound linked");
		}
		return c.Out;
	}

	bool Program::SameShape(const Program& o) const {
		if (Root != o.Root || Ops.size() != o.Ops.size() || Values.size() != o.Values.size()) return false;
		for (size_t i = 0; i < Ops.size(); i++) {
			const Op& a = Ops[i], & b = o.Ops[i];
			if (a.What != b.What || a.Node != b.Node || a.Sounds != b.Sounds || a.Values != b.Values || a.Cases != b.Cases || a.Text != b.Text || a.Loop != b.Loop || !(a.Slice == b.Slice)) return false;
		}
		for (size_t i = 0; i < Values.size(); i++)
			if (Values[i].What != o.Values[i].What || !std::equal(std::begin(Values[i].In), std::end(Values[i].In), std::begin(o.Values[i].In))) return false;
		return true;
	}

	// ------------------------------------------------------------------ run

	Run::Run(std::shared_ptr<Program> program, uint32_t seed) : m_Program(std::move(program)), m_Random(Mix(seed) | 1u) {
		if (m_Program && m_Program->Root >= 0) m_Root = Make(m_Program->Root, 0.0, {});
		else m_Done = true;
	}

	uint32_t Run::Random() { return m_Random = Mix(m_Random + 0x9E3779B9u); }

	Run::Frame Run::Make(int op, double at, const std::vector<Change>& changes) {
		Frame f;
		f.Op = op;
		f.Next = f.Start = f.End = at;
		f.Seed = Random();
		f.Changes = changes;
		return f;
	}

	const Part* Run::Find(uint32_t id) const {
		for (const Part& p : m_Parts) if (p.ID == id) return &p;
		return nullptr;
	}

	void Run::Step(double now, const Listening& in, double ahead) {
		if (m_Done) return;
		m_Fades.clear();
		Advance(m_Root, now + ahead, now, in);
		std::erase_if(m_Parts, [&](const Part& p) { return p.End <= now; });
		m_Done = !m_Root.Open && m_Parts.empty();
	}

	int Run::Choose(const Op& op, int index, const Listening& in, uint32_t seed) {
		Program::Turn& turn = m_Program->Turns[static_cast<size_t>(index)];
		std::vector<int> pool;
		for (int i = 0; i < static_cast<int>(op.Sounds.size()); i++) if (op.Sounds[i] >= 0) pool.push_back(i);
		if (pool.empty()) return -1;
		if (op.Option == 2) {   // in order
			const auto next = std::upper_bound(pool.begin(), pool.end(), turn.Last);
			return turn.Last = next == pool.end() ? pool.front() : *next;
		}
		if (op.Option == 1) {   // by chance
			std::vector<float> weights;
			float total = 0.0f;
			for (int i : pool) { weights.push_back(std::max(Number(op.Values[i], 0.0, seed, in), 0.0f)); total += weights.back(); }
			if (total <= 0.0f) return -1;
			float r = Chance(Random(), 7) * total;
			for (size_t i = 0; i < pool.size(); i++) if ((r -= weights[i]) < 0.0f) return turn.Last = pool[i];
			return turn.Last = pool.back();
		}
		// No repeats: a bag that is emptied
		std::erase_if(turn.Bag, [&](int i) { return std::find(pool.begin(), pool.end(), i) == pool.end(); });
		if (turn.Bag.empty()) {
			turn.Bag = pool;
			for (size_t i = turn.Bag.size() - 1; i > 0; i--) std::swap(turn.Bag[i], turn.Bag[Random() % (i + 1)]);
			if (turn.Bag.back() == turn.Last) std::swap(turn.Bag.front(), turn.Bag.back());
		}
		turn.Last = turn.Bag.back();
		turn.Bag.pop_back();
		return turn.Last;
	}

	void Run::Begin(Frame& f, const Listening& in) {
		const Op& op = m_Program->Ops[static_cast<size_t>(f.Op)];
		f.Begun = true;
		f.Start = f.End = f.Next;
		const auto number = [&](size_t i) { return Number(op.Values[i], 0.0, f.Seed, in); };
		const auto play = [&](int sound, double at, int layer = -1) {
			if (sound < 0) return;
			Frame kid = Make(sound, at, f.Changes);
			if (layer >= 0) kid.Changes.push_back({ f.Op, layer, f.Seed, f.Start });
			f.Kids.push_back(std::move(kid));
		};
		switch (op.What) {
			case Op::Kind::Clip: {
				const double seconds = op.Text.empty() || !in.Length ? 0.0 : op.Slice.Length(in.Length(op.Text));
				if (seconds <= 0.0) break;
				Part p;
				p.ID = f.Part = m_NextPart++;
				p.Op = f.Op;
				p.Node = op.Node;
				p.File = op.Text;
				p.Slice = op.Slice;
				p.Loop = op.Loop;
				p.Start = f.Start;
				p.Changes = f.Changes;
				p.Changes.push_back({ f.Op, 0, f.Seed, f.Start });
				p.End = op.Loop ? kForever : f.Start + seconds / std::max(Evaluate(p, f.Start, in).Pitch, 0.01f);
				f.End = p.End;
				m_Parts.push_back(std::move(p));
				break;
			}
			case Op::Kind::Random: if (const int i = Choose(op, f.Op, in, f.Seed); i >= 0) play(op.Sounds[i], f.Start); break;
			case Op::Kind::Switch: {
				const std::string value = in.Switch ? in.Switch(op.Text) : std::string();
				int which = 0;
				for (int i = 1; i < static_cast<int>(op.Cases.size()); i++) if (!value.empty() && op.Cases[i] == value) { which = i; break; }
				play(op.Sounds[which], f.Start);
				break;
			}
			case Op::Kind::Chance: if (Chance(f.Seed, 3) < number(0)) play(op.Sounds[0], f.Start); break;
			case Op::Kind::OnlyIf: if (const float v = number(0); v >= number(1) && v <= number(2)) play(op.Sounds[0], f.Start); break;
			case Op::Kind::After: if (!op.Sounds.empty()) { play(op.Sounds[0], f.Start); f.At = 1; } break;
			case Op::Kind::Repeat: play(op.Sounds[0], f.Start); f.At = 1; break;
			case Op::Kind::Delay: play(op.Sounds[0], f.Start + std::max(number(0), 0.0f)); break;
			case Op::Kind::Mix: for (int s : op.Sounds) play(s, f.Start); break;
			case Op::Kind::Blend: for (int i = 0; i < static_cast<int>(op.Sounds.size()); i++) play(op.Sounds[i], f.Start, i); break;
			case Op::Kind::Adjust: case Op::Kind::Vary: case Op::Kind::Fade: play(op.Sounds[0], f.Start, 0); break;
		}
	}

	void Run::Advance(Frame& f, double horizon, double now, const Listening& in) {
		if (!f.Begun) {
			f.End = f.Next;
			if (f.Next > horizon) return;
			Begin(f, in);
		}
		const Op& op = m_Program->Ops[static_cast<size_t>(f.Op)];
		if (op.What == Op::Kind::Clip) {
			if (const Part* part = Find(f.Part)) f.End = part->End;
			f.Open = false;
			return;
		}
		for (Frame& kid : f.Kids) if (kid.Open || kid.End > now) Advance(kid, horizon, now, in);

		// Those that go on when one ends
		const bool after = op.What == Op::Kind::After, repeat = op.What == Op::Kind::Repeat;
		bool more = false;
		if ((after || repeat) && !f.Kids.empty()) {
			const int times = after ? static_cast<int>(op.Sounds.size()) : static_cast<int>(std::lround(Number(op.Values[0], now - f.Start, f.Seed, in)));
			for (int i = 0; i < 16; i++) {
				more = f.At < times || (repeat && times <= 0);
				const Frame& last = f.Kids.back();
				if (!more || last.Open) break;
				// (its own seed each time: a Random gap is another one)
				const float wait = after ? -std::max(Number(op.Values[0], last.Start - f.Start, f.Seed, in), 0.0f)
					: std::max(Number(op.Values[1], last.Start - f.Start, Mix(f.Seed + static_cast<uint32_t>(f.At)), in), 0.0f);
				double at = std::max(last.End + wait, last.Start);
				if (repeat) at = std::max(at, last.Start + kShortest);
				if (at > horizon) break;
				f.Kids.push_back(Make(after ? op.Sounds[f.At] : op.Sounds[0], at, f.Changes));
				f.At++;
				Advance(f.Kids.back(), horizon, now, in);
			}
			if (f.Kids.size() > 1) {
				Frame last = std::move(f.Kids.back());
				f.Kids.pop_back();
				std::erase_if(f.Kids, [&](const Frame& k) { return !k.Open && k.End <= now; });
				f.Kids.push_back(std::move(last));
			}
		}
		f.Open = more;
		f.End = f.Start;
		for (const Frame& kid : f.Kids) { f.Open |= kid.Open; f.End = std::max(f.End, kid.End); }
		if (op.What == Op::Kind::Fade) m_Fades.push_back({ f.Seed, f.Open ? kForever : f.End });
	}

	// ------------------------------------------------------------------ values

	float Run::Number(int index, double time, uint32_t seed, const Listening& in, int depth) const {
		if (index < 0 || depth > 32) return 0.0f;
		const Value& v = m_Program->Values[static_cast<size_t>(index)];
		const auto of = [&](int i) { return Number(v.In[i], time, seed, in, depth + 1); };
		switch (v.What) {
			case Value::Kind::Constant: return v.Number;
			case Value::Kind::Parameter: return in.Parameter && !v.Name.empty() ? in.Parameter(v.Name) : 0.0f;
			case Value::Kind::Distance: return in.Distance;
			case Value::Kind::Time: return static_cast<float>(time);
			case Value::Kind::Random: { const float a = of(0), b = of(1); return a + (b - a) * Chance(seed, static_cast<uint32_t>(index) + 11u); }
			case Value::Kind::Wave: {
				const double turns = time * of(0);
				const float a = of(1), b = of(2), t = static_cast<float>(turns - std::floor(turns));
				float w = 0.0f;
				if (v.Option == 0) w = 0.5f - 0.5f * std::cos(t * 6.2831853f);
				else if (v.Option == 1) w = t < 0.5f ? t * 2.0f : 2.0f - t * 2.0f;
				else if (v.Option == 2) w = t < 0.5f ? 0.0f : 1.0f;
				else {
					const auto cell = static_cast<uint32_t>(static_cast<int64_t>(std::floor(turns)));
					const float from = Chance(seed + cell, static_cast<uint32_t>(index) + 29u), to = Chance(seed + cell + 1u, static_cast<uint32_t>(index) + 29u);
					w = from + (to - from) * (t * t * (3.0f - 2.0f * t));
				}
				return a + (b - a) * w;
			}
			case Value::Kind::Math: return MathOperations::EvaluateMath(v.Option, of(0), of(1), of(2));
			case Value::Kind::MapRange: return MathOperations::MapRange(of(0), of(1), of(2), of(3), of(4), 4.0f, v.Option, true);
			case Value::Kind::Curve: {
				const float a = of(1), b = of(2), t = a == b ? 0.0f : std::clamp((of(0) - a) / (b - a), 0.0f, 1.0f);
				return of(3) + (of(4) - of(3)) * EvaluateCurve(v.Points, t);
			}
		}
		return 0.0f;
	}

	// How much of a layer is heard. Two neighbours keep the same power between them
	float Run::Layer(const Op& op, int index, double time, uint32_t seed, const Listening& in) const {
		const float value = Number(op.Values[0], time, seed, in);
		const float mine = Number(op.Values[static_cast<size_t>(index) + 1], time, seed, in);
		if (value == mine) return 1.0f;
		// The closest one on the side the value is
		bool found = false;
		float next = 0.0f;
		for (size_t i = 0; i < op.Sounds.size(); i++) {
			if (static_cast<int>(i) == index || op.Sounds[i] < 0) continue;
			const float at = Number(op.Values[i + 1], time, seed, in);
			if ((at > mine) != (value > mine) || at == mine) continue;
			if (!found || std::abs(at - mine) < std::abs(next - mine)) { next = at; found = true; }
		}
		if (!found) return 1.0f;   // the first one below its value, the last one above
		const float t = std::clamp((value - mine) / (next - mine), 0.0f, 1.0f);
		return std::cos(t * 1.5707963f);
	}

	Heard Run::Evaluate(const Part& part, double now, const Listening& in) const {
		Heard h;
		for (const Change& c : part.Changes) {
			const Op& op = m_Program->Ops[static_cast<size_t>(c.Op)];
			const double time = std::max(now - c.Start, 0.0);
			const auto number = [&](size_t i) { return Number(op.Values[i], time, c.Seed, in); };
			switch (op.What) {
				case Op::Kind::Clip: h.Volume *= std::max(number(0), 0.0f); h.Pitch *= number(1); break;
				case Op::Kind::Adjust: h.Volume *= std::max(number(0), 0.0f); h.Pitch *= number(1); h.LowPass = std::min(h.LowPass, number(2)); break;
				case Op::Kind::Vary:
					h.Volume *= std::max(1.0f + number(0) * (Chance(c.Seed, 1) * 2.0f - 1.0f), 0.0f);
					h.Pitch *= std::exp2(number(1) * (Chance(c.Seed, 2) * 2.0f - 1.0f) / 12.0f);
					break;
				case Op::Kind::Fade: {
					const float fadeIn = number(0), fadeOut = number(1);
					if (fadeIn > 0.0f) h.Volume *= std::clamp(static_cast<float>(time) / fadeIn, 0.0f, 1.0f);
					for (const FadeEnd& f : m_Fades)
						if (f.Seed == c.Seed && f.End < kForever && fadeOut > 0.0f) h.Volume *= std::clamp(static_cast<float>(f.End - now) / fadeOut, 0.0f, 1.0f);
					break;
				}
				case Op::Kind::Blend: h.Volume *= Layer(op, c.Index, time, c.Seed, in); break;
				default: break;
			}
		}
		h.Pitch = std::clamp(h.Pitch, 0.01f, 16.0f);
		h.LowPass = std::clamp(h.LowPass, 20.0f, 20000.0f);
		return h;
	}

	std::vector<ID> Run::Active(double now, const Listening& in) const {
		std::vector<ID> out;
		const std::function<bool(const Frame&)> visit = [&](const Frame& f) {
			if (f.Op < 0 || !f.Begun) return false;
			const Op& op = m_Program->Ops[static_cast<size_t>(f.Op)];
			bool on = false;
			if (op.What == Op::Kind::Clip) { const Part* p = Find(f.Part); on = p && p->Start <= now && now < p->End && Evaluate(*p, now, in).Volume > 0.001f; }
			else if (op.What == Op::Kind::Delay || op.What == Op::Kind::Repeat) on = f.Open;   // waiting is what they do
			for (const Frame& kid : f.Kids) on |= visit(kid);
			if (on) out.push_back(op.Node);
			return on;
		};
		visit(m_Root);
		return out;
	}

	bool Run::Replace(const std::shared_ptr<Program>& program) {
		if (!program || !m_Program || !m_Program->SameShape(*program)) return false;
		if (program != m_Program) program->Turns = m_Program->Turns;
		m_Program = program;
		return true;
	}

}
