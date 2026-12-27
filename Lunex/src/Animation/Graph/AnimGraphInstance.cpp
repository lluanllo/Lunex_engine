#include "stpch.h"
#include "Animation/Rig/BoneNames.h"
#include "AnimGraphInstance.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/quaternion.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <functional>
#include <random>
#include <sstream>
#include <set>

namespace Lunex::Anim {

	using namespace Graph;

	namespace Runtime {

		using Pose = std::vector<NodeTRS>;
		using FloatFn = std::function<float(Context&)>;
		using VecFn = std::function<glm::vec3(Context&)>;

		constexpr float kEps = 1e-5f;

		// ---------------------------------------------------------------- procedural helpers

		uint32_t HashU(uint32_t x) {
			x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16;
			return x;
		}
		// -1..1 for an integer lattice point
		float HashF(int32_t i, uint32_t seed) { return float(HashU(uint32_t(i) * 0x9E3779B1U ^ HashU(seed))) / 2147483648.0f - 1.0f; }
		// Smooth 1D gradient noise, about -1..1
		float Noise1(float x, uint32_t seed) {
			const float fl = std::floor(x);
			const int32_t i = int32_t(fl);
			const float f = x - fl;
			const float g0 = HashF(i, seed), g1 = HashF(i + 1, seed);
			const float u = f * f * f * (f * (f * 6.0f - 15.0f) + 10.0f);
			return (g0 * f + (g1 * (f - 1.0f) - g0 * f) * u) * 2.0f;
		}
		float Fbm(float x, uint32_t seed, int octaves) {
			float sum = 0.0f, amp = 1.0f, norm = 0.0f;
			for (int o = 0; o < octaves; o++) {
				sum += Noise1(x, seed + uint32_t(o) * 101u) * amp;
				norm += amp;
				amp *= 0.5f;
				x *= 2.03f;
			}
			return norm > 0.0f ? sum / norm : 0.0f;
		}
		float Wave(const std::string& kind, float t) {
			const float f = t - std::floor(t);
			if (kind == "Triangle") return 1.0f - 4.0f * std::abs(f - 0.5f);
			if (kind == "Square") return f < 0.5f ? 1.0f : -1.0f;
			if (kind == "Saw") return 2.0f * f - 1.0f;
			if (kind == "Pulse") { const float p = std::sin(3.14159265f * f); return p * p * p * p * 2.0f - 1.0f; }
			return std::sin(6.2831853f * t);
		}

		// What value nodes see of "the state": the one a transition leaves, or the one being updated
		struct StateScope {
			float Seconds = 0.0f, Normalized = 0.0f, Remaining = 0.0f, RemainingRatio = 0.0f, Weight = 1.0f;
		};

		// The main player of a state (highest weight): exit times and time remaining come from it
		struct PlayerReport {
			float Weight = -1.0f;
			float Phase = 0.0f;       // normalized, loops add up
			float Seconds = 0.0f;     // one loop at the current rate
			bool Loop = true;
			void Reset() { Weight = -1.0f; Phase = 0.0f; Seconds = 0.0f; Loop = true; }
		};

		struct UpdateArgs {
			float Dt = 0.0f;
			float Weight = 1.0f;
			bool Active = true;       // notifies fire (not a branch fading out)
		};

		class PlayerBase;
		struct SyncMember { PlayerBase* Player; float Weight; bool Active; };
		struct SyncGroup { float Phase = 0.0f; bool Valid = false; std::vector<SyncMember> Members; };

		struct Montage {
			std::string Clip;
			int SlotIndex = -1;       // clip slot of the MotionSource
			MontageSettings S;
			float Time = 0.0f;
			float Weight = 0.0f;      // linear; smoothstep when used
			bool Stopping = false;
			float StopFrom = 1.0f, StopElapsed = 0.0f, StopDuration = 0.2f;
			uint64_t Serial = 0;      // a new montage on the slot
			bool ToRemove = false;
			bool Ending = false;      // blending out because it reached its end (not stopped from code)
			struct Section { std::string Name; float Start = 0.0f; int Next = -1; };   // Next -1: ends there
			std::vector<Section> Sections;   // by start time
			int Current = -1;
			int Find(const std::string& name) const {
				for (size_t i = 0; i < Sections.size(); i++) if (Sections[i].Name == name) return int(i);
				return -1;
			}
			float SectionEnd(int s, float duration) const { return s + 1 < int(Sections.size()) ? Sections[s + 1].Start : duration; }
			int SectionAt(float t) const {
				int s = 0;
				for (size_t i = 0; i < Sections.size(); i++) if (t >= Sections[i].Start - 1e-5f) s = int(i);
				return s;
			}
		};

		// Blends that do not evaluate the pose they leave: it is extrapolated from the last frames
		struct Inertializer {
			Pose Last, Prev;
			float LastDt = 0.0f;
			bool Active = false;
			Pose From;
			std::vector<glm::vec3> VelT, VelR;
			float Elapsed = 0.0f, Duration = 0.0f;

			void Request(float duration) {
				if (Last.empty() || duration <= 0.0f) { Active = false; return; }
				From = Last;
				VelT.assign(From.size(), glm::vec3(0.0f));
				VelR.assign(From.size(), glm::vec3(0.0f));
				if (Prev.size() == Last.size() && LastDt > 1e-5f) {
					for (size_t i = 0; i < Last.size(); i++) {
						VelT[i] = (Last[i].Translation - Prev[i].Translation) / LastDt;
						glm::quat d = glm::inverse(Prev[i].Rotation) * Last[i].Rotation;
						if (d.w < 0.0f) d = -d;
						const float angle = 2.0f * std::acos(std::clamp(d.w, -1.0f, 1.0f));
						const float s = std::sqrt(std::max(1.0f - d.w * d.w, 0.0f));
						if (s > 1e-6f) VelR[i] = glm::vec3(d.x, d.y, d.z) / s * angle / LastDt;
					}
				}
				Active = true;
				Elapsed = 0.0f;
				Duration = duration;
			}
			void Advance(float dt) {
				if (!Active) return;
				Elapsed += dt;
				if (Elapsed >= Duration) Active = false;
			}
			void Apply(Pose& out, BlendCurve curve, const FCurve* custom) {
				if (!Active || From.size() != out.size()) return;
				const float alpha = ApplyBlendCurve(curve, custom, Elapsed / std::max(Duration, kEps));
				// Velocities fade out quickly: the source keeps moving a little, then holds
				const float k = 6.0f / std::max(Duration, kEps);
				const float h = (1.0f - std::exp(-k * Elapsed)) / k;
				for (size_t i = 0; i < out.size(); i++) {
					NodeTRS x = From[i];
					x.Translation += VelT[i] * h;
					const glm::vec3 r = VelR[i] * h;
					const float a = glm::length(r);
					if (a > 1e-6f) x.Rotation = glm::normalize(x.Rotation * glm::angleAxis(a, r / a));
					out[i].Translation = glm::mix(x.Translation, out[i].Translation, alpha);
					out[i].Rotation = glm::slerp(x.Rotation, out[i].Rotation, alpha);
					out[i].Scale = glm::mix(x.Scale, out[i].Scale, alpha);
				}
			}
			void Record(const Pose& out, float dt) {
				if (dt <= 0.0f) return;    // paused: keep the motion of the last real frame
				Prev.swap(Last);
				Last = out;
				LastDt = dt;
			}
		};

		struct Context {
			AnimGraphInstance* Inst = nullptr;
			std::vector<std::string>* Events = nullptr;
			std::vector<GraphMessage>* Messages = nullptr;
			std::unordered_map<ID, float>* Weights = nullptr;
			glm::mat4 ModelToWorld{ 1.0f };
			const MotionSource* Source = nullptr;
			const Skeleton* Skel = nullptr;
			std::vector<glm::vec3>* Values = nullptr;
			StateScope* Scope = nullptr;
			PlayerReport* Report = nullptr;
			std::unordered_map<std::string, SyncGroup> Groups;
			std::vector<Montage> Montages;
			uint64_t MontageSerial = 0;
			uint64_t Frame = 0, EvalFrame = 0;
			float Dt = 0.0f;
			Pose Bind;
			std::vector<std::unique_ptr<PoseNode>> Nodes;
			PoseNode* Root = nullptr;
			std::vector<StateMachineNode*> Machines;
			std::vector<std::string> ExprVars;
			std::vector<double> ExprValues;
			// Root motion: accumulated this frame in the root bone's parent space
			int RootNode = -1;
			bool RootMotion = false;
			glm::vec3 RootDelta{ 0.0f };
			glm::quat RootRot{ 1.0f, 0.0f, 0.0f, 0.0f };
			std::unordered_map<std::string, glm::vec2> CurveAccum;   // x: weighted sum, y: weight
			// Procedural nodes: the graph's clock, this character's seed, the ground (physics), its motion
			float Time = 0.0f;
			uint32_t Seed = 1;
			const AnimGraphInstance::RaycastFn* Raycast = nullptr;
			struct MotionInfo {
				uint64_t Frame = ~0ull;
				bool Started = false;
				glm::vec3 LastPos{ 0.0f };
				float LastYaw = 0.0f;
				glm::vec3 Velocity{ 0.0f }, Accel{ 0.0f };
				float Speed = 0.0f, Forward = 0.0f, Side = 0.0f, Turn = 0.0f, Vertical = 0.0f;
			} Motion;
			// How the character moves this frame (from the model's world matrix), worked out once
			const MotionInfo& MotionNow() {
				MotionInfo& m = Motion;
				if (m.Frame == Frame) return m;
				m.Frame = Frame;
				const glm::vec3 pos(ModelToWorld[3]);
				glm::vec3 fwd(ModelToWorld[2]);
				fwd.y = 0.0f;
				const float yaw = glm::length(fwd) > 1e-6f ? std::atan2(fwd.x, fwd.z) : m.LastYaw;
				if (!m.Started || Dt <= 0.0f) { m.Started = true; m.LastPos = pos; m.LastYaw = yaw; return m; }
				const glm::vec3 vel = (pos - m.LastPos) / Dt;
				float dyaw = yaw - m.LastYaw;
				while (dyaw > 3.14159265f) dyaw -= 6.2831853f;
				while (dyaw < -3.14159265f) dyaw += 6.2831853f;
				// A little smoothing: frame times jitter
				const float k = 1.0f - std::exp(-Dt * 15.0f);
				const glm::vec3 before = m.Velocity;
				m.Velocity += (vel - m.Velocity) * k;
				m.Accel += ((m.Velocity - before) / Dt - m.Accel) * k;
				m.Turn += (glm::degrees(dyaw / Dt) - m.Turn) * k;
				const glm::vec3 f = glm::length(fwd) > 1e-6f ? glm::normalize(fwd) : glm::vec3(0, 0, 1);
				const glm::vec3 side(f.z, 0.0f, -f.x);   // the model's +X on the ground
				m.Speed = glm::length(glm::vec3(m.Velocity.x, 0.0f, m.Velocity.z));
				m.Forward = glm::dot(m.Velocity, f);
				m.Side = glm::dot(m.Velocity, side);
				m.Vertical = m.Velocity.y;
				m.LastPos = pos;
				m.LastYaw = yaw;
				return m;
			}

			void FillExpressionValues() {
				const size_t n = Values->size();
				for (size_t i = 0; i < n; i++) ExprValues[i] = (*Values)[i].x;
				ExprValues[n] = Scope ? Scope->Seconds : 0.0;
				ExprValues[n + 1] = Scope ? Scope->Normalized : 0.0;
				ExprValues[n + 2] = Scope ? Scope->Remaining : 0.0;
			}
		};

		// ================================================================ pose nodes

		class PoseNode {
		public:
			ID Id = 0;
			virtual ~PoseNode() = default;
			virtual void Initialize(Context&) {}
			void Update(Context& c, const UpdateArgs& a) {
				if (Id) { float& w = (*c.Weights)[Id]; w = std::max(w, a.Weight); }
				DoUpdate(c, a);
			}
			virtual void DoUpdate(Context& c, const UpdateArgs& a) = 0;
			virtual void Evaluate(Context& c, Pose& out) = 0;
		};

		inline float Frac(float x) { return x - std::floor(x); }

		class PlayerBase : public PoseNode {
		public:
			bool Loop = true;
			FloatFn Rate, Start;
			std::string Sync;
			std::vector<Notify> Notifies;
			float Phase = 0.0f;
			bool Fresh = true;
			bool NeedStart = false;   // initialized before the clips were known: Start applies on the first update

			// Seconds of one loop at rate 1 (blend spaces: their weighted length)
			virtual float Length(Context& c) = 0;
			virtual void RootDelta(Context& c, float from, float to, glm::vec3& dt, glm::quat& dq) {}
			virtual void Curves(Context& c, float weight) {}

			void Initialize(Context& c) override {
				Fresh = true;
				NeedStart = !c.Source;
				const float len = c.Source ? Length(c) : 0.0f;
				Phase = len > 0.0f && Start ? std::max(Start(c), 0.0f) / len : 0.0f;
			}
			float RateNow(Context& c) { return Rate ? Rate(c) : 1.0f; }

			void DoUpdate(Context& c, const UpdateArgs& a) override {
				const float len = Length(c);
				const float rate = RateNow(c);
				if (NeedStart) { NeedStart = false; Phase = len > 0.0f && Start ? std::max(Start(c), 0.0f) / len : 0.0f; }
				if (!Sync.empty()) {
					c.Groups[Sync].Members.push_back({ this, a.Weight, a.Active });
					Report(c, a.Weight, len, rate);
					return;
				}
				const float before = Phase;
				if (len > 0.0f) Phase += a.Dt * rate / len;
				if (!Loop) Phase = std::clamp(Phase, 0.0f, 1.0f);
				Advanced(c, a.Weight, a.Active, before);
				Report(c, a.Weight, len, rate);
			}
			// After the phase moved (on its own or with its sync group)
			void Advanced(Context& c, float weight, bool active, float before) {
				if (active && !Fresh) Fire(c, before, Phase);
				Fresh = false;
				if (weight > 0.0f) {
					if (c.RootMotion && c.RootNode >= 0 && Phase != before) {
						glm::vec3 dt(0.0f);
						glm::quat dq(1.0f, 0.0f, 0.0f, 0.0f);
						RootDelta(c, before, Phase, dt, dq);
						c.RootDelta += dt * weight;
						c.RootRot = glm::normalize(glm::slerp(glm::quat(1, 0, 0, 0), dq, weight) * c.RootRot);
					}
					Curves(c, weight);
				}
			}
			void Fire(Context& c, float before, float after) {
				for (const Notify& n : Notifies) {
					const float k = std::floor(after - n.Time);
					if (after > before && k >= 0.0f && before < k + n.Time) c.Events->push_back(n.Name);
				}
			}
			void Report(Context& c, float weight, float len, float rate) {
				if (!c.Report || weight <= c.Report->Weight) return;
				c.Report->Weight = weight;
				c.Report->Phase = Phase;
				c.Report->Seconds = len / std::max(std::abs(rate), 1e-6f);
				c.Report->Loop = Loop;
			}
			// Delta of a node between two phases of one clip (with the loops in between)
			static void ClipDelta(Context& c, int slot, float len, bool loop, float from, float to, glm::vec3& dt, glm::quat& dq) {
				if (slot < 0 || len <= 0.0f) return;
				NodeTRS a, b;
				auto at = [&](float phase, NodeTRS& o) { return c.Source->SampleNode(slot, phase * len, false, c.RootNode, o); };
				if (!loop || std::floor(to) == std::floor(from)) {
					const float f = loop ? Frac(from) : std::clamp(from, 0.0f, 1.0f);
					const float t = loop ? Frac(to) : std::clamp(to, 0.0f, 1.0f);
					if (!at(f, a) || !at(t, b)) return;
					dt += b.Translation - a.Translation;
					dq = glm::normalize((b.Rotation * glm::inverse(a.Rotation)) * dq);
					return;
				}
				// Wrapped: to the end, whole loops, from the start
				NodeTRS s, e;
				if (!at(0.0f, s) || !at(1.0f, e) || !at(Frac(from), a) || !at(Frac(to), b)) return;
				const float loops = std::floor(to) - std::floor(from) - 1.0f;
				dt += (e.Translation - a.Translation) + (b.Translation - s.Translation) + (e.Translation - s.Translation) * loops;
				dq = glm::normalize((b.Rotation * glm::inverse(s.Rotation)) * (e.Rotation * glm::inverse(a.Rotation)) * dq);
			}
		};

		class ClipNode : public PlayerBase {
		public:
			int Slot = -1;
			float Length(Context& c) override { return Slot >= 0 ? c.Source->Duration(Slot) : 0.0f; }
			void Evaluate(Context& c, Pose& out) override {
				if (Slot < 0) { out = c.Bind; return; }
				const float d = c.Source->Duration(Slot);
				c.Source->Sample(Slot, (Loop ? Phase : std::min(Phase, 1.0f)) * d, Loop, out);
			}
			void RootDelta(Context& c, float from, float to, glm::vec3& dt, glm::quat& dq) override { ClipDelta(c, Slot, Length(c), Loop, from, to, dt, dq); }
			void Curves(Context& c, float weight) override {
				if (Slot < 0) return;
				const float d = c.Source->Duration(Slot);
				c.Source->SampleCurves(Slot, (Loop ? Phase : std::min(Phase, 1.0f)) * d, Loop, [&](const std::string& name, float v) {
					glm::vec2& acc = c.CurveAccum[name];
					acc.x += v * weight;
					acc.y += weight;
				});
			}
		};

		// A clip at a time computed by the graph (no clock of its own)
		class EvaluateClipNode : public ClipNode {
		public:
			FloatFn Time;
			bool Normalized = false;
			void DoUpdate(Context& c, const UpdateArgs& a) override {
				const float len = Length(c);
				const float t = Time ? Time(c) : 0.0f;
				const float before = Phase;
				Phase = Normalized ? t : (len > 0.0f ? t / len : 0.0f);
				if (!Loop) Phase = std::clamp(Phase, 0.0f, 1.0f);
				Advanced(c, a.Weight, a.Active, before);
				Report(c, a.Weight, len, 1.0f);
			}
		};

		class BlendSpaceNode : public PlayerBase {
		public:
			std::vector<MotionSample> Samples;
			std::vector<int> Slots;
			bool TwoD = false;
			FloatFn X, Y;
			std::vector<float> W;
			Pose Tmp;

			void Weights(Context& c) {
				const glm::vec2 p(X ? X(c) : 0.0f, Y ? Y(c) : 0.0f);
				BlendSpaceWeights(Samples, TwoD, p, W);
			}
			float Length(Context& c) override {
				Weights(c);
				float d = 0.0f;
				for (size_t i = 0; i < W.size(); i++)
					if (W[i] > 0.0f && Slots[i] >= 0) d += W[i] * c.Source->Duration(Slots[i]) / std::max(std::abs(Samples[i].Speed), 1e-3f);
				return d;
			}
			void Evaluate(Context& c, Pose& out) override {
				Weights(c);
				float total = 0.0f;
				for (size_t i = 0; i < W.size(); i++) {
					if (W[i] <= 1e-6f || Slots[i] < 0) continue;
					const float d = c.Source->Duration(Slots[i]);
					c.Source->Sample(Slots[i], (Loop ? Phase : std::min(Phase, 1.0f)) * d, Loop, total == 0.0f ? out : Tmp);
					total += W[i];
					if (total != W[i]) AnimationSampler::BlendPoses(out, Tmp, W[i] / total, out);
				}
				if (total == 0.0f) out = c.Bind;
			}
			void RootDelta(Context& c, float from, float to, glm::vec3& dt, glm::quat& dq) override {
				Weights(c);
				for (size_t i = 0; i < W.size(); i++) {
					if (W[i] <= 1e-6f || Slots[i] < 0) continue;
					glm::vec3 t(0.0f);
					glm::quat q(1, 0, 0, 0);
					ClipDelta(c, Slots[i], c.Source->Duration(Slots[i]), Loop, from, to, t, q);
					dt += t * W[i];
					dq = glm::normalize(glm::slerp(glm::quat(1, 0, 0, 0), q, W[i]) * dq);
				}
			}
			void Curves(Context& c, float weight) override {
				Weights(c);
				for (size_t i = 0; i < W.size(); i++) {
					if (W[i] <= 1e-6f || Slots[i] < 0) continue;
					const float d = c.Source->Duration(Slots[i]);
					c.Source->SampleCurves(Slots[i], (Loop ? Phase : std::min(Phase, 1.0f)) * d, Loop, [&](const std::string& name, float v) {
						glm::vec2& acc = c.CurveAccum[name];
						acc.x += v * weight * W[i];
						acc.y += weight * W[i];
					});
				}
			}
		};

		// The rest pose; as a player it lasts one second without looping (exit times work on it)
		class BindPoseNode : public PlayerBase {
		public:
			BindPoseNode() { Loop = false; }
			float Length(Context&) override { return 1.0f; }
			void Evaluate(Context& c, Pose& out) override { out = c.Bind; }
		};

		// ---------------------------------------------------------------- blends

		class BlendNode : public PoseNode {
		public:
			PoseNode* A = nullptr;
			PoseNode* B = nullptr;
			FloatFn Alpha;
			Pose Tmp;
			void Initialize(Context& c) override { A->Initialize(c); B->Initialize(c); }
			void DoUpdate(Context& c, const UpdateArgs& a) override {
				// Both keep their time at weight 0 (layers stay in step), only the main one fires notifies
				const float t = std::clamp(Alpha(c), 0.0f, 1.0f);
				A->Update(c, { a.Dt, a.Weight * (1.0f - t), a.Active && t <= 0.5f });
				B->Update(c, { a.Dt, a.Weight * t, a.Active && t > 0.5f });
			}
			void Evaluate(Context& c, Pose& out) override {
				const float t = std::clamp(Alpha(c), 0.0f, 1.0f);
				if (t <= kEps) { A->Evaluate(c, out); return; }
				if (t >= 1.0f - kEps) { B->Evaluate(c, out); return; }
				A->Evaluate(c, out);
				B->Evaluate(c, Tmp);
				if (Tmp.size() == out.size()) AnimationSampler::BlendPoses(out, Tmp, t, out);
			}
		};

		// Blend by Bool / Blend by Int: one child is the target; weights move over Blend Time
		class SwitchNode : public PoseNode {
		public:
			std::vector<PoseNode*> Children;
			FloatFn Index;
			bool IsBool = false;
			float BlendTime = 0.2f;
			bool Inertial = false, ResetChild = false;
			int Target = -1;
			std::vector<float> W;
			Pose Tmp;
			Inertializer Inert;

			int Wanted(Context& c) {
				if (IsBool) return Index(c) != 0.0f ? 0 : 1;
				return std::clamp(int(std::lround(Index(c))), 0, int(Children.size()) - 1);
			}
			void Initialize(Context& c) override {
				Target = Wanted(c);
				W.assign(Children.size(), 0.0f);
				W[Target] = 1.0f;
				Inert.Active = false;
				for (PoseNode* ch : Children) ch->Initialize(c);
			}
			void DoUpdate(Context& c, const UpdateArgs& a) override {
				if (W.size() != Children.size()) Initialize(c);
				const int want = Wanted(c);
				if (want != Target) {
					if (ResetChild) Children[want]->Initialize(c);
					if (Inertial) { Inert.Request(BlendTime); std::fill(W.begin(), W.end(), 0.0f); W[want] = 1.0f; }
					Target = want;
				}
				Inert.Advance(a.Dt);
				if (!Inertial) {
					const float step = BlendTime > 0.0f ? a.Dt / BlendTime : 1.0f;
					for (size_t i = 0; i < W.size(); i++) W[i] = int(i) == Target ? std::min(1.0f, W[i] + step) : std::max(0.0f, W[i] - step);
					float sum = 0.0f;
					for (float w : W) sum += w;
					if (sum > 0.0f) for (float& w : W) w /= sum;
				}
				for (size_t i = 0; i < Children.size(); i++)
					if (W[i] > kEps) Children[i]->Update(c, { a.Dt, a.Weight * W[i], a.Active && int(i) == Target });
			}
			void Evaluate(Context& c, Pose& out) override {
				if (W.size() != Children.size()) Initialize(c);
				float total = 0.0f;
				for (size_t i = 0; i < Children.size(); i++) {
					if (W[i] <= kEps) continue;
					Children[i]->Evaluate(c, total == 0.0f ? out : Tmp);
					total += W[i];
					if (total != W[i] && Tmp.size() == out.size()) AnimationSampler::BlendPoses(out, Tmp, W[i] / total, out);
				}
				if (total == 0.0f) out = c.Bind;
				Inert.Apply(out, BlendCurve::SmoothStep, nullptr);
				Inert.Record(out, c.Dt);
			}
		};

		// Bone masks of a skeleton: weight per node from named branches and a blend depth
		struct BoneMask {
			std::vector<std::string> Bones;
			int Depth = 0;
			const Skeleton* For = nullptr;
			std::vector<float> W;
			std::vector<bool> Root;   // first masked node of a branch
			std::vector<std::string> Missing;

			bool Build(const Skeleton& s) {
				if (For == &s) return false;
				For = &s;
				W.assign(s.Nodes.size(), 0.0f);
				Root.assign(s.Nodes.size(), false);
				Missing.clear();
				std::vector<int> depth(s.Nodes.size(), -1);
				for (const auto& b : Bones) if (!s.NodeIndexByName.count(b)) Missing.push_back(b);
				for (size_t n = 0; n < s.Nodes.size(); n++) {
					const int p = s.Nodes[n].Parent;
					if (std::find(Bones.begin(), Bones.end(), s.Nodes[n].Name) != Bones.end()) { depth[n] = 0; Root[n] = p < 0 || depth[p] < 0; }
					else if (p >= 0 && depth[p] >= 0) depth[n] = depth[p] + 1;
					if (depth[n] >= 0) W[n] = Depth <= 0 ? 1.0f : std::min(1.0f, float(depth[n] + 1) / float(Depth));
				}
				return true;
			}
		};

		// Rotation of each node in the model, without scale (mesh space rotation blending)
		void ModelRotations(const Skeleton& s, const Pose& p, std::vector<glm::quat>& out) {
			out.resize(s.Nodes.size());
			for (size_t n = 0; n < s.Nodes.size() && n < p.size(); n++) {
				const int parent = s.Nodes[n].Parent;
				out[n] = glm::normalize(parent >= 0 ? out[parent] * p[n].Rotation : p[n].Rotation);
			}
		}

		class LayeredBlendNode : public PoseNode {
		public:
			PoseNode* Base = nullptr;
			PoseNode* Blend = nullptr;
			FloatFn Weight;
			BoneMask Mask;
			bool MeshSpace = false;
			Pose Tmp;
			std::vector<glm::quat> RB, RL;
			void Initialize(Context& c) override { Base->Initialize(c); Blend->Initialize(c); }
			void DoUpdate(Context& c, const UpdateArgs& a) override {
				const float w = std::clamp(Weight(c), 0.0f, 1.0f);
				Base->Update(c, a);
				Blend->Update(c, { a.Dt, a.Weight * w, a.Active && w > kEps });
			}
			void Evaluate(Context& c, Pose& out) override {
				Base->Evaluate(c, out);
				const float w = std::clamp(Weight(c), 0.0f, 1.0f);
				if (w <= kEps || !c.Skel) return;
				Blend->Evaluate(c, Tmp);
				if (Tmp.size() != out.size()) return;
				if (Mask.Build(*c.Skel))
					for (const auto& m : Mask.Missing) c.Messages->push_back({ Id, "No bone named '" + m + "'" });
				if (MeshSpace) { ModelRotations(*c.Skel, out, RB); ModelRotations(*c.Skel, Tmp, RL); }
				for (size_t n = 0; n < out.size() && n < Mask.W.size(); n++) {
					const float f = w * Mask.W[n];
					if (f <= 0.0f) continue;
					glm::quat r = Tmp[n].Rotation;
					const int parent = c.Skel->Nodes[n].Parent;
					if (MeshSpace && Mask.Root[n] && parent >= 0) r = glm::normalize(glm::inverse(RB[parent]) * RL[n]);
					out[n].Translation = glm::mix(out[n].Translation, Tmp[n].Translation, f);
					out[n].Rotation = glm::slerp(out[n].Rotation, r, f);
					out[n].Scale = glm::mix(out[n].Scale, Tmp[n].Scale, f);
				}
			}
		};

		class ApplyAdditiveNode : public PoseNode {
		public:
			PoseNode* Base = nullptr;
			PoseNode* Additive = nullptr;
			PoseNode* Reference = nullptr;   // null: bind pose
			FloatFn Alpha;
			BoneMask Mask;
			Pose Add, Ref;
			bool RootChecked = false;
			void Initialize(Context& c) override { Base->Initialize(c); Additive->Initialize(c); if (Reference) Reference->Initialize(c); }
			void DoUpdate(Context& c, const UpdateArgs& a) override {
				const float w = std::clamp(Alpha(c), 0.0f, 1.0f);
				Base->Update(c, a);
				Additive->Update(c, { a.Dt, a.Weight * w, a.Active && w > kEps });
				if (Reference) Reference->Update(c, { a.Dt, 0.0f, false });
			}
			// A clip whose root faces another way than the reference turns the whole body, more with more weight.
			// It is hard to find by looking: told once, in the first pose
			void CheckRoot(Context& c, const Pose& ref, bool masked) {
				RootChecked = true;
				for (size_t n = 0; n < Add.size(); n++) {
					if (!masked || (n < Mask.W.size() && Mask.W[n] > 0.0f)) {
						const float degrees = glm::degrees(2.0f * std::acos(std::min(1.0f, std::fabs(glm::dot(glm::normalize(ref[n].Rotation), glm::normalize(Add[n].Rotation))))));
						if (degrees > 45.0f) {
							c.Messages->push_back({ Id, "'" + c.Skel->Nodes[n].Name + "' (the root) is turned " + std::to_string(static_cast<int>(degrees + 0.5f)) +
								" degrees from the reference: it turns the whole body. Link a Reference pose, or name the Bones it acts on" });
							return;
						}
					}
					if (c.Skel->Nodes[n].BoneIndex >= 0) return;   // the first bone: below it, turns are the pose
				}
			}
			void Evaluate(Context& c, Pose& out) override {
				Base->Evaluate(c, out);
				const float w = std::clamp(Alpha(c), 0.0f, 1.0f);
				if (w <= kEps) return;
				Additive->Evaluate(c, Add);
				if (Reference) Reference->Evaluate(c, Ref);
				const Pose& ref = Reference ? Ref : c.Bind;
				if (Add.size() != out.size() || ref.size() != out.size()) return;
				const bool masked = !Mask.Bones.empty() && c.Skel;
				if (masked && Mask.Build(*c.Skel))
					for (const auto& m : Mask.Missing) c.Messages->push_back({ Id, "No bone named '" + m + "'" });
				if (!RootChecked && c.Skel && c.Skel->Nodes.size() == out.size()) CheckRoot(c, ref, masked);
				for (size_t n = 0; n < out.size(); n++) {
					const float f = masked ? w * (n < Mask.W.size() ? Mask.W[n] : 0.0f) : w;
					if (f <= 0.0f) continue;
					const NodeTRS& p = Add[n];
					const NodeTRS& b = ref[n];
					NodeTRS& o = out[n];
					o.Translation += (p.Translation - b.Translation) * f;
					o.Rotation = glm::normalize(o.Rotation * glm::slerp(glm::quat(1, 0, 0, 0), glm::inverse(b.Rotation) * p.Rotation, f));
					o.Scale *= glm::mix(glm::vec3(1.0f), p.Scale / glm::max(b.Scale, glm::vec3(1e-6f)), f);
				}
			}
		};

		// ---------------------------------------------------------------- cached poses, slots

		class SavePoseNode : public PoseNode {
		public:
			std::string Name;
			PoseNode* Input = nullptr;
			uint64_t Updated = ~0ull, Evaluated = ~0ull, Initialized = ~0ull;
			Pose Cache;
			void Initialize(Context& c) override { if (Initialized != c.Frame) { Initialized = c.Frame; Input->Initialize(c); } }
			void DoUpdate(Context& c, const UpdateArgs& a) override {
				if (Updated == c.Frame) return;
				Updated = c.Frame;
				Input->Update(c, a);
			}
			void Evaluate(Context& c, Pose& out) override {
				if (Evaluated != c.EvalFrame) { Evaluated = c.EvalFrame; Input->Evaluate(c, Cache); }
				out = Cache;
			}
		};

		class UsePoseNode : public PoseNode {
		public:
			SavePoseNode* Saved = nullptr;
			void Initialize(Context& c) override { Saved->Initialize(c); }
			void DoUpdate(Context& c, const UpdateArgs& a) override { Saved->Update(c, a); }
			void Evaluate(Context& c, Pose& out) override { Saved->Evaluate(c, out); }
		};

		inline float Smooth(float x) { x = std::clamp(x, 0.0f, 1.0f); return x * x * (3.0f - 2.0f * x); }

		class SlotNode : public PoseNode {
		public:
			std::string Name;
			PoseNode* Source = nullptr;
			uint64_t Serial = 0;
			Pose Tmp;
			Inertializer Inert;
			const Montage* Find(Context& c) const {
				for (const auto& m : c.Montages) if (m.S.Slot == Name && !m.ToRemove) return &m;
				return nullptr;
			}
			void Initialize(Context& c) override { Source->Initialize(c); }
			void DoUpdate(Context& c, const UpdateArgs& a) override {
				const Montage* m = Find(c);
				const float mw = m ? Smooth(m->Weight) : 0.0f;
				// A montage replacing another one on this slot: blend from what showed
				if (m && m->Serial != Serial) {
					if (Serial != 0 && !Inert.Last.empty()) Inert.Request(std::max(m->S.BlendIn, 0.05f));
					Serial = m->Serial;
				}
				Inert.Advance(a.Dt);
				Source->Update(c, { a.Dt, a.Weight * (1.0f - mw), a.Active && mw < 0.5f });
			}
			void Evaluate(Context& c, Pose& out) override {
				const Montage* m = Find(c);
				const float mw = m ? Smooth(m->Weight) : 0.0f;
				if (mw < 1.0f) Source->Evaluate(c, out);
				if (m && mw > 0.0f && m->SlotIndex >= 0 && c.Source->Duration(m->SlotIndex) > 0.0f) {
					c.Source->Sample(m->SlotIndex, m->Time, m->S.Loop, Tmp);
					if (mw >= 1.0f) out = Tmp;
					else if (Tmp.size() == out.size()) AnimationSampler::BlendPoses(out, Tmp, mw, out);
				}
				if (out.empty()) out = c.Bind;
				Inert.Apply(out, BlendCurve::SmoothStep, nullptr);
				Inert.Record(out, c.Dt);
			}
		};

		// ---------------------------------------------------------------- bone controllers

		glm::mat4 TRS(const NodeTRS& t) {
			return glm::translate(glm::mat4(1.0f), t.Translation) * glm::mat4_cast(t.Rotation) * glm::scale(glm::mat4(1.0f), t.Scale);
		}
		glm::quat RotationOf(const glm::mat4& m) {
			glm::mat3 r(m);
			for (int i = 0; i < 3; i++) { const float l = glm::length(r[i]); if (l > 1e-8f) r[i] /= l; }
			return glm::normalize(glm::quat_cast(r));
		}
		// Model space (the space of the skeleton view and of the mesh) of every node
		void ModelMatrices(const Skeleton& s, const Pose& p, std::vector<glm::mat4>& m) {
			m.resize(s.Nodes.size());
			for (size_t n = 0; n < s.Nodes.size() && n < p.size(); n++) {
				const int parent = s.Nodes[n].Parent;
				m[n] = (parent >= 0 ? m[parent] : s.GlobalInverse) * TRS(p[n]);
			}
		}
		glm::mat4 ParentModel(const Skeleton& s, const std::vector<glm::mat4>& m, int n) {
			const int parent = s.Nodes[n].Parent;
			return parent >= 0 ? m[parent] : s.GlobalInverse;
		}
		// Turns node n by `delta` (a rotation in model space about its own head)
		void RotateInModel(const Skeleton& s, Pose& p, const std::vector<glm::mat4>& m, int n, const glm::quat& delta) {
			const glm::quat parent = RotationOf(ParentModel(s, m, n));
			p[n].Rotation = glm::normalize(glm::inverse(parent) * delta * RotationOf(m[n]));
		}
		void UpdateSubtree(const Skeleton& s, const Pose& p, std::vector<glm::mat4>& m, int root) {
			// Nodes are parents-first: one pass from the root on
			std::vector<bool> in(s.Nodes.size(), false);
			in[root] = true;
			for (size_t n = root; n < s.Nodes.size(); n++) {
				const int parent = s.Nodes[n].Parent;
				if (int(n) != root && !(parent >= 0 && in[parent])) continue;
				in[n] = true;
				m[n] = ParentModel(s, m, int(n)) * TRS(p[n]);
			}
		}
		glm::quat FromTo(glm::vec3 a, glm::vec3 b) {
			// A zero-length bone (FBX helper nodes) has no direction to turn
			const float la = glm::length(a), lb = glm::length(b);
			if (!(la > 1e-8f) || !(lb > 1e-8f)) return glm::quat(1, 0, 0, 0);
			a /= la;
			b /= lb;
			const float d = glm::dot(a, b);
			if (d > 1.0f - 1e-6f) return glm::quat(1, 0, 0, 0);
			if (d < -1.0f + 1e-6f) {
				glm::vec3 axis = glm::cross(glm::vec3(1, 0, 0), a);
				if (glm::length(axis) < 1e-4f) axis = glm::cross(glm::vec3(0, 1, 0), a);
				return glm::angleAxis(3.14159265f, glm::normalize(axis));
			}
			return glm::rotation(a, b);
		}

		class BoneControllerNode : public PoseNode {
		public:
			PoseNode* Input = nullptr;
			std::string Bone;
			FloatFn Alpha;
			bool World = false;
			int Node = -1;
			const Skeleton* For = nullptr;
			std::vector<glm::mat4> M;
			Pose Original;
			void Initialize(Context& c) override { Input->Initialize(c); }
			void DoUpdate(Context& c, const UpdateArgs& a) override { Input->Update(c, a); }
			bool Resolve(Context& c) {
				if (For != c.Skel) {
					For = c.Skel;
					auto it = c.Skel->NodeIndexByName.find(Bone);
					Node = it != c.Skel->NodeIndexByName.end() ? it->second : -1;
					if (Node < 0) c.Messages->push_back({ Id, Bone.empty() ? "Pick a bone" : "No bone named '" + Bone + "'" });
				}
				return Node >= 0;
			}
			glm::vec3 ToModel(Context& c, const glm::vec3& p) const {
				return World ? glm::vec3(glm::inverse(c.ModelToWorld) * glm::vec4(p, 1.0f)) : p;
			}
			void Evaluate(Context& c, Pose& out) override {
				Input->Evaluate(c, out);
				const float alpha = std::clamp(Alpha ? Alpha(c) : 1.0f, 0.0f, 1.0f);
				if (alpha <= kEps || !c.Skel || out.size() != c.Skel->Nodes.size() || !Resolve(c)) return;
				Original = out;
				ModelMatrices(*c.Skel, out, M);
				Apply(c, out);
				if (alpha < 1.0f)
					for (size_t n = 0; n < out.size(); n++) {
						out[n].Translation = glm::mix(Original[n].Translation, out[n].Translation, alpha);
						out[n].Rotation = glm::slerp(Original[n].Rotation, out[n].Rotation, alpha);
						out[n].Scale = glm::mix(Original[n].Scale, out[n].Scale, alpha);
					}
			}
			virtual void Apply(Context& c, Pose& out) = 0;
		};

		// The two bones above `e` bend so `e` reaches t (model space); the bend plane goes toward
		// `pole` when given, else the way the limb bends now. M is kept up to date below the root
		void SolveTwoBone(const Skeleton& s, Pose& out, std::vector<glm::mat4>& M, int e, const glm::vec3& t, const glm::vec3* pole) {
			const int mid = s.Nodes[e].Parent, root = mid >= 0 ? s.Nodes[mid].Parent : -1;
			if (mid < 0 || root < 0) return;
			const glm::vec3 pr(M[root][3]), pm(M[mid][3]), pe(M[e][3]);
			const float a = glm::length(pm - pr), b = glm::length(pe - pm);
			if (a < 1e-6f || b < 1e-6f) return;
			glm::vec3 toT = t - pr;
			float d = glm::length(toT);
			if (d < 1e-6f) return;
			const glm::vec3 dir = toT / d;
			d = std::clamp(d, std::abs(a - b) + 1e-4f, a + b - 1e-4f);
			glm::vec3 bend = pole ? *pole - pr : pm - pr;
			bend -= dir * glm::dot(bend, dir);
			if (glm::length(bend) < 1e-6f) {
				bend = glm::cross(dir, glm::vec3(0, 1, 0));
				if (glm::length(bend) < 1e-6f) bend = glm::cross(dir, glm::vec3(1, 0, 0));
			}
			bend = glm::normalize(bend);
			const float cosA = std::clamp((a * a + d * d - b * b) / (2.0f * a * d), -1.0f, 1.0f);
			const glm::vec3 midWanted = pr + dir * (a * cosA) + bend * (a * std::sqrt(std::max(0.0f, 1.0f - cosA * cosA)));
			RotateInModel(s, out, M, root, FromTo(pm - pr, midWanted - pr));
			UpdateSubtree(s, out, M, root);
			const glm::vec3 pm2(M[mid][3]), pe2(M[e][3]);
			RotateInModel(s, out, M, mid, FromTo(pe2 - pm2, pr + dir * d - pm2));
			UpdateSubtree(s, out, M, mid);
		}

		class TwoBoneIKNode : public BoneControllerNode {
		public:
			VecFn Target, Pole;
			bool UsePole = false;
			void Apply(Context& c, Pose& out) override {
				const glm::vec3 t = ToModel(c, Target(c));
				const glm::vec3 pole = UsePole && Pole ? ToModel(c, Pole(c)) : glm::vec3(0.0f);
				SolveTwoBone(*c.Skel, out, M, Node, t, UsePole && Pole ? &pole : nullptr);
			}
		};

		class LookAtNode : public BoneControllerNode {
		public:
			VecFn Target;
			glm::vec3 Axis{ 0, 1, 0 };
			float ClampDeg = 0.0f;
			void Apply(Context& c, Pose& out) override {
				const glm::vec3 t = ToModel(c, Target(c));
				const glm::vec3 pos(M[Node][3]);
				if (glm::length(t - pos) < 1e-6f) return;
				const glm::vec3 axis = glm::normalize(glm::mat3(M[Node]) * Axis);
				glm::quat q = FromTo(axis, t - pos);
				if (ClampDeg > 0.0f) {
					const float angle = glm::angle(q);
					const float limit = glm::radians(ClampDeg);
					if (angle > limit) q = glm::slerp(glm::quat(1, 0, 0, 0), q, limit / angle);
				}
				RotateInModel(*c.Skel, out, M, Node, q);
			}
		};

		class TransformBoneNode : public BoneControllerNode {
		public:
			VecFn T, R, S;
			bool Replace = false, ModelSpace = false;
			void Apply(Context& c, Pose& out) override {
				const glm::vec3 t = T(c), s = S(c);
				const glm::quat q = glm::quat(glm::radians(R(c)));
				NodeTRS& b = out[Node];
				if (!ModelSpace) {
					if (Replace) { b.Translation = t; b.Rotation = q; b.Scale = s; }
					else { b.Translation += t; b.Rotation = glm::normalize(b.Rotation * q); b.Scale *= s; }
					return;
				}
				const glm::mat4 parent = ParentModel(*c.Skel, M, Node);
				if (Replace) {
					b.Translation = glm::vec3(glm::inverse(parent) * glm::vec4(t, 1.0f));
					b.Rotation = glm::normalize(glm::inverse(RotationOf(parent)) * q);
					b.Scale = s;
				}
				else {
					b.Translation += glm::inverse(glm::mat3(parent)) * t;
					RotateInModel(*c.Skel, out, M, Node, q);
					b.Scale *= s;
				}
			}
		};

		// Bone takes Source's model space rotation / position
		class CopyBoneNode : public BoneControllerNode {
		public:
			std::string Source;
			int SourceNode = -1;
			const Skeleton* SourceFor = nullptr;
			bool Rotation = true, Translation = false;
			void Apply(Context& c, Pose& out) override {
				if (SourceFor != c.Skel) {
					SourceFor = c.Skel;
					auto it = c.Skel->NodeIndexByName.find(Source);
					SourceNode = it != c.Skel->NodeIndexByName.end() ? it->second : -1;
					if (SourceNode < 0) c.Messages->push_back({ Id, Source.empty() ? "Pick the Source bone" : "No bone named '" + Source + "'" });
				}
				if (SourceNode < 0 || SourceNode == Node) return;
				const glm::mat4 parent = ParentModel(*c.Skel, M, Node);
				if (Translation) out[Node].Translation = glm::vec3(glm::inverse(parent) * M[SourceNode][3]);
				if (Rotation) out[Node].Rotation = glm::normalize(glm::inverse(RotationOf(parent)) * RotationOf(M[SourceNode]));
			}
		};

		// FABRIK (Aristidou & Lasenby): the chain of Length bones ending at Bone reaches Target
		class FabrikNode : public BoneControllerNode {
		public:
			VecFn Target;
			int Length = 3, Iterations = 12;
			std::vector<int> Chain;          // root .. tip
			std::vector<glm::vec3> P;
			std::vector<float> L;
			void Apply(Context& c, Pose& out) override {
				const Skeleton& s = *c.Skel;
				Chain.clear();
				// Length counts joints that are apart: helper nodes on top of a joint (FBX imports add
				// them, e.g. "_$AssimpFbx$_Rotation") ride along without counting
				int counted = 0;
				for (int n = Node; n >= 0 && counted <= Length; n = s.Nodes[n].Parent) {
					if (!Chain.empty() && glm::length(glm::vec3(M[n][3]) - glm::vec3(M[Chain.back()][3])) < 1e-6f * (1.0f + glm::length(glm::vec3(M[n][3])))) continue;
					Chain.push_back(n);
					counted++;
				}
				if (Chain.size() < 2) return;
				std::reverse(Chain.begin(), Chain.end());
				const size_t k = Chain.size();
				P.resize(k); L.resize(k);
				float total = 0.0f;
				for (size_t i = 0; i < k; i++) {
					P[i] = glm::vec3(M[Chain[i]][3]);
					if (i > 0) { L[i] = glm::length(P[i] - P[i - 1]); total += L[i]; }
				}
				if (total < 1e-6f) return;
				const glm::vec3 t = ToModel(c, Target(c));
				const glm::vec3 base = P[0];
				if (glm::length(t - base) >= total) {
					// Out of reach: the chain points straight at the target
					const glm::vec3 dir = glm::normalize(t - base);
					for (size_t i = 1; i < k; i++) P[i] = P[i - 1] + dir * L[i];
				}
				else {
					const float tolerance = total * 1e-4f;
					for (int it = 0; it < Iterations && glm::length(P[k - 1] - t) > tolerance; it++) {
						P[k - 1] = t;
						for (size_t i = k - 1; i-- > 0;) P[i] = P[i + 1] + SafeDir(P[i] - P[i + 1]) * L[i + 1];
						P[0] = base;
						for (size_t i = 1; i < k; i++) P[i] = P[i - 1] + SafeDir(P[i] - P[i - 1]) * L[i];
					}
				}
				// Turn each joint so its child lands on the solved point
				for (size_t i = 0; i + 1 < k; i++) {
					const glm::vec3 head(M[Chain[i]][3]), child(M[Chain[i + 1]][3]);
					RotateInModel(s, out, M, Chain[i], FromTo(child - head, P[i + 1] - head));
					UpdateSubtree(s, out, M, Chain[i]);
				}
			}
			static glm::vec3 SafeDir(const glm::vec3& v) {
				const float l = glm::length(v);
				return l > 1e-8f ? v / l : glm::vec3(0, 1, 0);
			}
		};

		// A damped spring on the tip of Bone, in world space (the motion of the character moves it)
		class SpringBoneNode : public BoneControllerNode {
		public:
			float Stiffness = 40.0f, Damping = 0.25f, Gravity = 0.0f;
			int Child = -1;
			const Skeleton* ChildFor = nullptr;
			bool Started = false;
			glm::vec3 Tip{ 0.0f }, Vel{ 0.0f };
			uint64_t Stepped = ~0ull;
			void Initialize(Context& c) override { BoneControllerNode::Initialize(c); Started = false; }
			void Apply(Context& c, Pose& out) override {
				const Skeleton& s = *c.Skel;
				if (ChildFor != c.Skel) {
					ChildFor = c.Skel;
					Child = -1;
					for (size_t n = 0; n < s.Nodes.size(); n++) if (s.Nodes[n].Parent == Node) { Child = int(n); break; }
				}
				const glm::vec3 head(M[Node][3]);
				// The tip as animated: the child joint, or a point along the bone
				const glm::vec3 animTip = Child >= 0 ? glm::vec3(M[Child][3]) : head + glm::mat3(M[Node]) * glm::vec3(0, 1, 0);
				const float len = glm::length(animTip - head);
				if (len < 1e-6f) return;
				const glm::mat4& W = c.ModelToWorld;
				const glm::vec3 headW(W * glm::vec4(head, 1.0f)), goalW(W * glm::vec4(animTip, 1.0f));
				const float lenW = glm::length(goalW - headW);
				if (!Started) { Tip = goalW; Vel = glm::vec3(0.0f); Started = true; }
				if (Stepped != c.Frame && c.Dt > 0.0f) {
					Stepped = c.Frame;
					// Sub-steps keep stiff springs stable at low frame rates
					const int steps = std::clamp(int(std::ceil(c.Dt / (1.0f / 120.0f))), 1, 8);
					const float h = c.Dt / float(steps);
					for (int i = 0; i < steps; i++) {
						const glm::vec3 acc = (goalW - Tip) * Stiffness + glm::vec3(0.0f, -Gravity, 0.0f);
						Vel += acc * h;
						Vel *= std::pow(std::max(1.0f - Damping, 0.0f), h * 10.0f);
						Tip += Vel * h;
						// Keep the bone's length
						const glm::vec3 d = Tip - headW;
						const float l = glm::length(d);
						if (l > 1e-8f) Tip = headW + d * (lenW / l);
					}
				}
				const glm::mat4 toModel = glm::inverse(W);
				const glm::vec3 tipModel(toModel * glm::vec4(Tip, 1.0f));
				RotateInModel(s, out, M, Node, FromTo(animTip - head, tipModel - head));
			}
		};

		// ---------------------------------------------------------------- procedural bones

		class WiggleBoneNode : public BoneControllerNode {
		public:
			VecFn Amount;
			FloatFn Frequency;
			uint32_t Seed = 0;
			void Apply(Context& c, Pose& out) override {
				const glm::vec3 amount = Amount(c);
				const float t = c.Time * Frequency(c);
				const uint32_t seed = HashU(c.Seed ^ (Seed * 7919u) ^ uint32_t(Node) * 131u);
				const glm::vec3 euler(Fbm(t, seed, 2) * amount.x, Fbm(t + 17.3f, seed + 1u, 2) * amount.y, Fbm(t + 41.7f, seed + 2u, 2) * amount.z);
				out[Node].Rotation = glm::normalize(out[Node].Rotation * glm::quat(glm::radians(euler)));
			}
		};

		class OscillateBoneNode : public BoneControllerNode {
		public:
			VecFn Rotation, Translation, Scale;
			FloatFn Frequency, Phase;
			void Apply(Context& c, Pose& out) override {
				const float w = std::sin(6.2831853f * (c.Time * Frequency(c) + Phase(c)));
				NodeTRS& b = out[Node];
				b.Rotation = glm::normalize(b.Rotation * glm::quat(glm::radians(Rotation(c) * w)));
				b.Translation += Translation(c) * w;
				b.Scale *= glm::vec3(1.0f) + Scale(c) * w;
			}
		};

		// A rope through the chain's joints (verlet), pinned at the first bone's head
		class JiggleChainNode : public BoneControllerNode {
		public:
			int Length = 4;
			float Stiffness = 6.0f, Damping = 0.15f, Gravity = 4.0f;
			const Skeleton* ChainFor = nullptr;
			std::vector<int> Chain;              // bones, from Bone down
			std::vector<glm::vec3> P, Prev;      // simulated joints (world), Chain.size() + 1
			bool Started = false;
			uint64_t Stepped = ~0ull;
			void Initialize(Context& c) override { BoneControllerNode::Initialize(c); Started = false; }
			void Apply(Context& c, Pose& out) override {
				const Skeleton& s = *c.Skel;
				if (ChainFor != c.Skel) {
					ChainFor = c.Skel;
					Chain.clear();
					int n = Node;
					while (n >= 0 && int(Chain.size()) < Length) {
						Chain.push_back(n);
						int child = -1;
						for (size_t k = 0; k < s.Nodes.size(); k++) if (s.Nodes[k].Parent == n) { child = int(k); break; }
						n = child;
					}
					Started = false;
				}
				if (Chain.empty()) return;
				const glm::mat4& W = c.ModelToWorld;
				// The joints as animated (world): each bone's head, then the last one's tip
				std::vector<glm::vec3> anim(Chain.size() + 1);
				for (size_t i = 0; i < Chain.size(); i++) anim[i] = glm::vec3(W * M[Chain[i]][3]);
				{
					const int last = Chain.back();
					int child = -1;
					for (size_t k = 0; k < s.Nodes.size(); k++) if (s.Nodes[k].Parent == last) { child = int(k); break; }
					const glm::vec3 tipModel = child >= 0 ? glm::vec3(M[child][3]) :
						glm::vec3(M[last][3]) + glm::mat3(M[last]) * glm::vec3(0.0f, 1.0f, 0.0f) * (Chain.size() > 1 ? glm::length(glm::vec3(M[last][3] - M[Chain[Chain.size() - 2]][3])) : 0.1f);
					anim.back() = glm::vec3(W * glm::vec4(tipModel, 1.0f));
				}
				std::vector<float> len(Chain.size());
				for (size_t i = 0; i < Chain.size(); i++) len[i] = glm::length(anim[i + 1] - anim[i]);
				if (!Started) { P = anim; Prev = anim; Started = true; }
				if (Stepped != c.Frame && c.Dt > 0.0f) {
					Stepped = c.Frame;
					const int steps = std::clamp(int(std::ceil(c.Dt / (1.0f / 120.0f))), 1, 8);
					const float h = c.Dt / float(steps);
					const float keep = std::pow(std::max(1.0f - Damping, 0.0f), h * 10.0f);
					const float pull = 1.0f - std::exp(-Stiffness * h);
					for (int it = 0; it < steps; it++) {
						P[0] = anim[0];
						for (size_t i = 1; i < P.size(); i++) {
							const glm::vec3 v = (P[i] - Prev[i]) * keep;
							Prev[i] = P[i];
							P[i] += v + glm::vec3(0.0f, -Gravity, 0.0f) * h * h;
							P[i] += (anim[i] - P[i]) * pull;   // back toward the animation
						}
						// Each link keeps its length, from the root down
						for (size_t i = 1; i < P.size(); i++) {
							const glm::vec3 d = P[i] - P[i - 1];
							const float l = glm::length(d);
							if (l > 1e-8f) P[i] = P[i - 1] + d * (len[i - 1] / l);
						}
					}
				}
				// Bones turn to point where the rope goes
				const glm::mat4 toModel = glm::inverse(W);
				for (size_t i = 0; i < Chain.size(); i++) {
					const int b = Chain[i];
					const glm::vec3 head(M[b][3]);
					glm::vec3 animTip;
					if (i + 1 < Chain.size()) animTip = glm::vec3(M[Chain[i + 1]][3]);
					else animTip = glm::vec3(toModel * glm::vec4(anim.back(), 1.0f));
					const glm::vec3 simTip(toModel * glm::vec4(P[i + 1], 1.0f));
					RotateInModel(s, out, M, b, FromTo(animTip - head, simTip - head));
					UpdateSubtree(s, out, M, b);
				}
			}
		};

		class LeanNode : public BoneControllerNode {
		public:
			float Amount = 4.0f, MaxDeg = 20.0f, Smoothing = 6.0f;
			glm::vec2 Current{ 0.0f };   // roll, pitch (degrees)
			uint64_t Stepped = ~0ull;
			void Apply(Context& c, Pose& out) override {
				const auto& m = c.MotionNow();
				if (Stepped != c.Frame) {
					Stepped = c.Frame;
					// Into the turn (centripetal: speed x turn rate) and back against forward acceleration
					glm::vec3 f(c.ModelToWorld[2]); f.y = 0.0f;
					f = glm::length(f) > 1e-6f ? glm::normalize(f) : glm::vec3(0, 0, 1);
					const float forwardAccel = glm::dot(m.Accel, f);
					const glm::vec2 wanted(
						std::clamp(-m.Speed * glm::radians(m.Turn) * Amount, -MaxDeg, MaxDeg),
						std::clamp(forwardAccel * Amount * 0.5f, -MaxDeg, MaxDeg));
					const float k = Smoothing > 0.0f ? 1.0f - std::exp(-c.Dt * Smoothing) : 1.0f;
					Current += (wanted - Current) * k;
				}
				// Around the model's forward (roll) and side (pitch) axes
				const glm::quat q = glm::angleAxis(glm::radians(Current.x), glm::vec3(0, 0, 1)) * glm::angleAxis(glm::radians(Current.y), glm::vec3(1, 0, 0));
				RotateInModel(*c.Skel, out, M, Node, q);
			}
		};

		// Where the ground is under a world point (physics, else the model's floor), as height
		bool GroundUnder(Context& c, const glm::vec3& at, float above, float below, glm::vec3& hit, glm::vec3& normal) {
			if (c.Raycast && *c.Raycast) return (*c.Raycast)(at + glm::vec3(0, above, 0), at - glm::vec3(0, below, 0), hit, normal);
			return false;
		}

		class FootPlacementNode : public BoneControllerNode {
		public:
			std::string Feet[2], Pelvis;
			int FootNode[2] = { -1, -1 }, PelvisNode = -1;
			float MaxStep = 0.5f, Smoothing = 12.0f;
			bool Align = true;
			float PelvisOffset = 0.0f;
			float FootOffset[2] = { 0.0f, 0.0f };
			glm::quat FootTilt[2] = { glm::quat(1, 0, 0, 0), glm::quat(1, 0, 0, 0) };
			uint64_t Stepped = ~0ull;
			const Skeleton* NamesFor = nullptr;
			void Apply(Context& c, Pose& out) override {
				const Skeleton& s = *c.Skel;
				if (NamesFor != c.Skel) {
					NamesFor = c.Skel;
					for (int f = 0; f < 2; f++) {
						auto it = s.NodeIndexByName.find(Feet[f]);
						FootNode[f] = it != s.NodeIndexByName.end() ? it->second : -1;
						if (FootNode[f] < 0) c.Messages->push_back({ Id, Feet[f].empty() ? "Pick both feet" : "No bone named '" + Feet[f] + "'" });
					}
					PelvisNode = Node;
				}
				if (FootNode[0] < 0 || FootNode[1] < 0) return;
				const glm::mat4& W = c.ModelToWorld;
				const glm::vec3 base(W[3]);
				const float scale = glm::length(glm::vec3(W[1]));   // world units per model unit (up)
				float wantedFoot[2];
				glm::vec3 normal[2] = { glm::vec3(0, 1, 0), glm::vec3(0, 1, 0) };
				for (int f = 0; f < 2; f++) {
					const glm::vec3 foot(W * M[FootNode[f]][3]);
					glm::vec3 hit, n;
					// How high the animation lifts the foot over its floor, kept on the new ground
					const float lift = foot.y - base.y;
					if (GroundUnder(c, glm::vec3(foot.x, base.y, foot.z), MaxStep + std::max(lift, 0.0f), MaxStep, hit, n)) {
						wantedFoot[f] = hit.y - base.y;   // ground offset from the model's floor
						normal[f] = n;
					}
					else wantedFoot[f] = 0.0f;
				}
				if (Stepped != c.Frame) {
					Stepped = c.Frame;
					const float k = Smoothing > 0.0f && c.Dt > 0.0f ? 1.0f - std::exp(-c.Dt * Smoothing) : 1.0f;
					// The pelvis comes down by the lower foot's drop (never up: legs would stretch)
					const float drop = std::min(std::min(wantedFoot[0], wantedFoot[1]), 0.0f);
					PelvisOffset += (drop - PelvisOffset) * k;
					for (int f = 0; f < 2; f++) {
						FootOffset[f] += (wantedFoot[f] - FootOffset[f]) * k;
						const glm::quat tilt = Align ? FromTo(glm::vec3(0, 1, 0), normal[f]) : glm::quat(1, 0, 0, 0);
						FootTilt[f] = glm::slerp(FootTilt[f], tilt, k);
					}
				}
				const glm::mat4 toModel = glm::inverse(W);
				// Pelvis down (world Y), then each leg reaches its foot's new height
				if (std::abs(PelvisOffset) > 1e-6f) {
					const glm::vec3 pelvisWorld = glm::vec3(W * M[PelvisNode][3]) + glm::vec3(0, PelvisOffset, 0);
					const glm::vec3 inParent = glm::vec3(glm::inverse(ParentModel(s, M, PelvisNode)) * toModel * glm::vec4(pelvisWorld, 1.0f));
					out[PelvisNode].Translation = inParent;
					UpdateSubtree(s, out, M, PelvisNode);
				}
				for (int f = 0; f < 2; f++) {
					const int e = FootNode[f];
					const glm::vec3 footWorld(W * M[e][3]);
					glm::vec3 animWorld = footWorld - glm::vec3(0, PelvisOffset, 0);   // where the animation had it
					const glm::vec3 target = animWorld + glm::vec3(0, FootOffset[f], 0);
					SolveTwoBone(s, out, M, e, glm::vec3(toModel * glm::vec4(target, 1.0f)), nullptr);
					if (Align) {
						// The tilt is in world space: into model space, about the foot's head
						const glm::quat toModelRot = glm::inverse(RotationOf(W));
						RotateInModel(s, out, M, e, toModelRot * FootTilt[f] * RotationOf(W));
						UpdateSubtree(s, out, M, e);
					}
				}
				(void)scale;
			}
		};

		// Feet planted in the world that step when the body leaves them behind (creatures, robots)
		class ProceduralLegsNode : public BoneControllerNode {
		public:
			std::vector<std::string> FeetNames;
			std::vector<int> Feet;
			float StepDistance = 0.35f, StepTime = 0.22f, StepHeight = 0.12f, Lead = 0.6f;
			struct Leg { glm::vec3 Planted{ 0.0f }, From{ 0.0f }, To{ 0.0f }; float T = -1.0f; bool Started = false; };
			std::vector<Leg> Legs;
			uint64_t Stepped = ~0ull;
			const Skeleton* NamesFor = nullptr;
			void Initialize(Context& c) override { BoneControllerNode::Initialize(c); Legs.clear(); }
			void Apply(Context& c, Pose& out) override {
				const Skeleton& s = *c.Skel;
				if (NamesFor != c.Skel) {
					NamesFor = c.Skel;
					Feet.clear();
					for (const auto& name : FeetNames) {
						auto it = s.NodeIndexByName.find(name);
						if (it != s.NodeIndexByName.end()) Feet.push_back(it->second);
						else c.Messages->push_back({ Id, "No bone named '" + name + "'" });
					}
					Legs.assign(Feet.size(), Leg{});
				}
				if (Feet.empty()) return;
				const glm::mat4& W = c.ModelToWorld;
				const float scale = glm::length(glm::vec3(W[1]));
				const auto& motion = c.MotionNow();
				// Home: where the animation puts each foot, on the ground, a bit ahead of the motion
				std::vector<glm::vec3> home(Feet.size());
				for (size_t i = 0; i < Feet.size(); i++) {
					glm::vec3 p(W * M[Feet[i]][3]);
					p += glm::vec3(motion.Velocity.x, 0.0f, motion.Velocity.z) * (StepTime * Lead);
					glm::vec3 hit, n;
					if (GroundUnder(c, p, 1.0f * scale + 0.5f, 2.0f * scale + 0.5f, hit, n)) p.y = hit.y + (glm::vec3(W * M[Feet[i]][3]).y - glm::vec3(W[3]).y);
					home[i] = p;
				}
				if (Stepped != c.Frame) {
					Stepped = c.Frame;
					// Two groups (even / odd legs): a group lifts only while the other stands
					bool groupMoving[2] = { false, false };
					for (size_t i = 0; i < Legs.size(); i++) if (Legs[i].T >= 0.0f) groupMoving[i % 2] = true;
					for (size_t i = 0; i < Legs.size(); i++) {
						Leg& l = Legs[i];
						if (!l.Started) { l.Planted = home[i]; l.Started = true; }
						if (l.T >= 0.0f) {
							l.T += c.Dt / std::max(StepTime, 1e-3f);
							l.To = home[i];   // the target follows the body during the step
							if (l.T >= 1.0f) { l.T = -1.0f; l.Planted = l.To; }
						}
						else if (glm::length(glm::vec3(home[i].x - l.Planted.x, 0.0f, home[i].z - l.Planted.z)) > StepDistance * scale && !groupMoving[1 - i % 2]) {
							l.T = 0.0f;
							l.From = l.Planted;
							l.To = home[i];
							groupMoving[i % 2] = true;
						}
					}
				}
				const glm::mat4 toModel = glm::inverse(W);
				for (size_t i = 0; i < Feet.size(); i++) {
					const Leg& l = Legs[i];
					glm::vec3 p = l.Planted;
					if (l.T >= 0.0f) {
						const float t = std::clamp(l.T, 0.0f, 1.0f);
						const float e = t * t * (3.0f - 2.0f * t);
						p = glm::mix(l.From, l.To, e) + glm::vec3(0.0f, std::sin(3.14159265f * t) * StepHeight * scale, 0.0f);
					}
					SolveTwoBone(s, out, M, Feet[i], glm::vec3(toModel * glm::vec4(p, 1.0f)), nullptr);
				}
			}
		};

		// ---------------------------------------------------------------- mirror, aim offset, random player

		// Mirror Pose: each bone takes the pose of its partner on the other side, reflected across a
		// plane of the model. Works on the turn of each bone away from the rest pose (model space),
		// so the bones' own axes do not have to be mirrored
		class MirrorNode : public PoseNode {
		public:
			PoseNode* Input = nullptr;
			FloatFn Alpha;
			int Axis = 0;
			std::vector<std::pair<std::string, std::string>> Pairs;   // besides the names
			const Skeleton* For = nullptr;
			std::vector<int> Partner;
			std::vector<glm::mat4> M, R, Out;
			Pose Original;
			float Center = 0.0f;          // where the plane is
			bool HasCenter = false;
			bool AtCharacter = true;      // through the pivot of the pose (it stays where it is), or the rest pose's middle
			int Pivot = -1;               // the bone the two sides hang from (hips)

			void Initialize(Context& c) override { Input->Initialize(c); }
			void DoUpdate(Context& c, const UpdateArgs& a) override { Input->Update(c, a); }
			void Resolve(const Skeleton& s) {
				For = &s;
				Partner.resize(s.Nodes.size());
				for (size_t n = 0; n < s.Nodes.size(); n++) {
					const std::string& name = s.Nodes[n].Name;
					std::string other = MirrorBoneName(name);
					for (const auto& [a, b] : Pairs) { if (name == a) other = b; else if (name == b) other = a; }
					const auto it = s.NodeIndexByName.find(other);
					Partner[n] = it != s.NodeIndexByName.end() ? it->second : int(n);
				}
				HasCenter = false;
				// Pivot: the shallowest parent of a paired bone that is not paired itself
				Pivot = -1;
				int best = 1 << 30;
				for (size_t n = 0; n < s.Nodes.size(); n++) {
					const int p = s.Nodes[n].Parent;
					if (Partner[n] == int(n) || p < 0 || Partner[p] != p) continue;
					int depth = 0;
					for (int a = p; a >= 0; a = s.Nodes[a].Parent) depth++;
					if (depth < best) { best = depth; Pivot = p; }
				}
			}
			// Across the plane through Center (models are not always centered on their origin)
			glm::vec3 Reflect(glm::vec3 v) const { v[Axis] = 2.0f * Center - v[Axis]; return v; }
			// S R S for the reflection S across the plane: the axis keeps its normal part
			glm::quat Reflect(glm::quat q) const {
				if (Axis == 0) { q.y = -q.y; q.z = -q.z; }
				else if (Axis == 1) { q.x = -q.x; q.z = -q.z; }
				else { q.x = -q.x; q.y = -q.y; }
				return q;
			}
			void Evaluate(Context& c, Pose& out) override {
				Input->Evaluate(c, out);
				const float alpha = std::clamp(Alpha ? Alpha(c) : 1.0f, 0.0f, 1.0f);
				if (alpha <= kEps || !c.Skel || out.size() != c.Skel->Nodes.size() || c.Bind.size() != out.size()) return;
				const Skeleton& s = *c.Skel;
				if (For != &s) Resolve(s);
				Original = out;
				ModelMatrices(s, out, M);
				ModelMatrices(s, c.Bind, R);
				if (AtCharacter && Pivot >= 0) Center = M[Pivot][3][Axis];
				else if (!HasCenter) {
					HasCenter = true;
					double sum = 0.0;
					int count = 0;
					for (size_t n = 0; n < R.size(); n++)
						if (Partner[n] != int(n)) { sum += 0.5 * (R[n][3][Axis] + R[Partner[n]][3][Axis]); count++; }
					Center = count ? float(sum / count) : 0.0f;
				}
				Out.resize(out.size());
				for (size_t n = 0; n < out.size(); n++) {
					const int m = Partner[n];
					const glm::quat turn = RotationOf(M[m]) * glm::inverse(RotationOf(R[m]));
					const glm::quat rot = glm::normalize(Reflect(turn) * RotationOf(R[n]));
					const glm::vec3 scale(glm::length(glm::vec3(M[m][0])), glm::length(glm::vec3(M[m][1])), glm::length(glm::vec3(M[m][2])));
					Out[n] = glm::translate(glm::mat4(1.0f), Reflect(glm::vec3(M[m][3]))) * glm::mat4_cast(rot) * glm::scale(glm::mat4(1.0f), scale);
					const int parent = s.Nodes[n].Parent;
					const glm::mat4 local = glm::inverse(parent >= 0 ? Out[parent] : s.GlobalInverse) * Out[n];
					out[n].Translation = glm::vec3(local[3]);
					out[n].Rotation = RotationOf(local);
					out[n].Scale = Original[m].Scale;
				}
				if (alpha < 1.0f)
					for (size_t n = 0; n < out.size(); n++) {
						out[n].Translation = glm::mix(Original[n].Translation, out[n].Translation, alpha);
						out[n].Rotation = glm::slerp(Original[n].Rotation, out[n].Rotation, alpha);
						out[n].Scale = glm::mix(Original[n].Scale, out[n].Scale, alpha);
					}
			}
		};

		// Aim Offset: poses placed on a 2D space (yaw, pitch) added on top of the input, relative to
		// a reference pose (the one at the center): aiming, looking around, leaning
		class AimOffsetNode : public PoseNode {
		public:
			PoseNode* Input = nullptr;
			FloatFn X, Y, Alpha;
			std::vector<MotionSample> Samples;
			std::vector<int> Slots;
			int RefSlot = -1;          // a clip of its own, or -1: the sample nearest to (0, 0)
			float Frame = 0.0f;        // seconds into the clips
			std::vector<float> W;
			Pose Blend, Tmp, Ref;

			void Initialize(Context& c) override { Input->Initialize(c); }
			void DoUpdate(Context& c, const UpdateArgs& a) override { Input->Update(c, a); }
			bool SampleAt(Context& c, int slot, Pose& out) {
				const float d = slot >= 0 ? c.Source->Duration(slot) : 0.0f;
				if (slot < 0 || d <= 0.0f) return false;
				c.Source->Sample(slot, std::clamp(Frame, 0.0f, d), false, out);
				return true;
			}
			void Evaluate(Context& c, Pose& out) override {
				Input->Evaluate(c, out);
				const float alpha = std::clamp(Alpha ? Alpha(c) : 1.0f, 0.0f, 1.0f);
				if (alpha <= kEps || Samples.empty()) return;
				BlendSpaceWeights(Samples, true, glm::vec2(X ? X(c) : 0.0f, Y ? Y(c) : 0.0f), W);
				float total = 0.0f;
				for (size_t i = 0; i < W.size(); i++) {
					if (W[i] <= 1e-6f || !SampleAt(c, Slots[i], total == 0.0f ? Blend : Tmp)) continue;
					total += W[i];
					if (total != W[i] && Tmp.size() == Blend.size()) AnimationSampler::BlendPoses(Blend, Tmp, W[i] / total, Blend);
				}
				if (total == 0.0f) return;
				int ref = RefSlot;
				if (ref < 0) {
					float best = 1e30f;
					for (size_t i = 0; i < Samples.size(); i++) {
						const float d = glm::dot(Samples[i].Position, Samples[i].Position);
						if (d < best) { best = d; ref = Slots[i]; }
					}
				}
				if (!SampleAt(c, ref, Ref) || Ref.size() != out.size() || Blend.size() != out.size()) return;
				for (size_t n = 0; n < out.size(); n++) {
					const NodeTRS& p = Blend[n];
					const NodeTRS& b = Ref[n];
					NodeTRS& o = out[n];
					o.Translation += (p.Translation - b.Translation) * alpha;
					o.Rotation = glm::normalize(o.Rotation * glm::slerp(glm::quat(1, 0, 0, 0), glm::inverse(b.Rotation) * p.Rotation, alpha));
					o.Scale *= glm::mix(glm::vec3(1.0f), p.Scale / glm::max(b.Scale, glm::vec3(1e-6f)), alpha);
				}
			}
		};

		// Random Sequence Player: plays its clips one after another in random order (by weight),
		// crossfading between them: idle breaks, fidgets, ambient crowds
		class RandomPlayerNode : public PlayerBase {
		public:
			struct Entry { int Slot = -1; float Weight = 1.0f; float Rate = 1.0f; };
			std::vector<Entry> Entries;
			float BlendTime = 0.25f;
			bool AvoidRepeat = true, Shuffle = false;
			uint32_t Seed = 0;
			std::string Event;         // fired when the next clip starts
			int Cur = -1, Prev = -1;
			float PrevPhase = 0.0f, BlendElapsed = 0.0f;
			std::mt19937 Rng;
			std::vector<int> Bag;      // shuffle: what is left of this round
			Pose Tmp;

			RandomPlayerNode() { Loop = true; }
			float Dur(Context& c, int i) const { return i >= 0 && Entries[i].Slot >= 0 ? c.Source->Duration(Entries[i].Slot) : 0.0f; }
			float LengthOf(Context& c, int i) const { return Dur(c, i) / std::max(std::abs(Entries[i].Rate), 1e-3f); }
			float Length(Context& c) override { return Cur >= 0 ? LengthOf(c, Cur) : 0.0f; }
			int Pick() {
				const int n = int(Entries.size());
				if (n == 0) return -1;
				if (n == 1) return 0;
				if (Shuffle) {
					if (Bag.empty()) {
						for (int i = 0; i < n; i++) Bag.push_back(i);
						std::shuffle(Bag.begin(), Bag.end(), Rng);
						// A new round does not start with the clip that ended the last one
						if (AvoidRepeat && Bag.back() == Cur) std::swap(Bag.front(), Bag.back());
					}
					const int k = Bag.back();
					Bag.pop_back();
					return k;
				}
				float total = 0.0f;
				for (int i = 0; i < n; i++) if (!(AvoidRepeat && i == Cur)) total += std::max(Entries[i].Weight, 0.0f);
				if (total <= 0.0f) return (Cur + 1) % n;
				float x = std::uniform_real_distribution<float>(0.0f, total)(Rng);
				for (int i = 0; i < n; i++) {
					if (AvoidRepeat && i == Cur) continue;
					x -= std::max(Entries[i].Weight, 0.0f);
					if (x <= 0.0f) return i;
				}
				for (int i = n - 1; i >= 0; i--) if (!(AvoidRepeat && i == Cur) && Entries[i].Weight > 0.0f) return i;
				return 0;
			}
			void Initialize(Context& c) override {
				Rng.seed(Seed ? Seed : std::random_device{}());
				Bag.clear();
				Prev = -1;
				Cur = -1;
				Cur = Pick();
				Phase = 0.0f;
				Fresh = true;
				NeedStart = false;
			}
			void DoUpdate(Context& c, const UpdateArgs& a) override {
				const float rate = RateNow(c);
				if (Cur < 0) { Report(c, a.Weight, 0.0f, rate); return; }
				const float len = Length(c);
				const float before = Phase;
				if (len > 0.0f) Phase = std::min(1.0f, Phase + a.Dt * rate / len);
				if (Prev >= 0) {
					const float pl = LengthOf(c, Prev);
					if (pl > 0.0f) PrevPhase = std::min(1.0f, PrevPhase + a.Dt * rate / pl);
					BlendElapsed += a.Dt;
					if (BlendElapsed >= BlendTime) Prev = -1;
				}
				Advanced(c, a.Weight, a.Active, before);
				Report(c, a.Weight, len, rate);
				// The next clip starts while this one plays its last Blend Time
				const float left = (1.0f - Phase) * len / std::max(std::abs(rate), 1e-6f);
				if (len > 0.0f && (Phase >= 1.0f || (Prev < 0 && left <= BlendTime + 1e-5f))) {
					Prev = BlendTime > 0.0f ? Cur : -1;
					PrevPhase = Phase;
					BlendElapsed = 0.0f;
					Cur = Pick();
					Phase = 0.0f;
					if (!Event.empty() && a.Active) c.Events->push_back(Event);
				}
			}
			void Evaluate(Context& c, Pose& out) override {
				if (Cur < 0 || Entries[Cur].Slot < 0) { out = c.Bind; return; }
				c.Source->Sample(Entries[Cur].Slot, Phase * Dur(c, Cur), false, out);
				if (Prev >= 0 && Entries[Prev].Slot >= 0 && BlendTime > 0.0f) {
					c.Source->Sample(Entries[Prev].Slot, PrevPhase * Dur(c, Prev), false, Tmp);
					if (Tmp.size() == out.size()) AnimationSampler::BlendPoses(Tmp, out, Smooth(BlendElapsed / BlendTime), out);
				}
			}
			void RootDelta(Context& c, float from, float to, glm::vec3& dt, glm::quat& dq) override {
				if (Cur >= 0 && to >= from) ClipDelta(c, Entries[Cur].Slot, Dur(c, Cur), false, from, to, dt, dq);
			}
			void Curves(Context& c, float weight) override {
				if (Cur < 0 || Entries[Cur].Slot < 0) return;
				c.Source->SampleCurves(Entries[Cur].Slot, Phase * Dur(c, Cur), false, [&](const std::string& name, float v) {
					glm::vec2& acc = c.CurveAccum[name];
					acc.x += v * weight;
					acc.y += weight;
				});
			}
		};

		// ---------------------------------------------------------------- state machines

		class StateMachineNode : public PoseNode {
		public:
			struct State {
				std::string Name;
				ID Node = 0;
				PoseNode* Root = nullptr;
				bool Conduit = false;
				std::string EnterEvent, ExitEvent;
				std::vector<int> Out;          // its transitions, by priority
				float Seconds = 0.0f;
				StateScope Scope;
				PlayerReport Report;
			};
			struct Trans {
				int From = -1, To = -1;
				ID Node = 0;
				FloatFn Condition;
				std::vector<int> Triggers;
				Expression Expr;
				bool HasExpr = false;
				bool HasExitTime = false;
				float ExitTime = 1.0f;
				float Duration = 0.2f;
				BlendCurve Curve = BlendCurve::SmoothStep;
				FCurve Custom;
				bool Inertial = false, Interruptible = true, ToSelf = false;
				int Priority = 0;
				// Blend profile: bones (with what is under them) that blend over a multiple of Duration
				std::vector<std::pair<std::string, float>> Profile;
				float Longest = 1.0f;                // the largest multiple: when the blend ends
				const Skeleton* ProfileFor = nullptr;
				std::vector<float> Scale;            // per node
				float Span() const { return Duration * Longest; }
				void BuildProfile(const Skeleton& s) {
					if (ProfileFor == &s) return;
					ProfileFor = &s;
					Scale.assign(s.Nodes.size(), 1.0f);
					std::vector<bool> set(s.Nodes.size(), false);
					for (size_t n = 0; n < s.Nodes.size(); n++) {
						for (const auto& [bone, k] : Profile) if (s.Nodes[n].Name == bone) { Scale[n] = k; set[n] = true; }
						const int p = s.Nodes[n].Parent;
						if (!set[n] && p >= 0 && set[p]) { Scale[n] = Scale[p]; set[n] = true; }
					}
				}
			};

			std::string Name;
			std::vector<State> States;
			std::vector<Trans> Transitions;
			std::vector<int> AnyOrder;
			int Entry = -1;

			int Current = -1, Previous = -1, Running = -1;   // Previous -2: the frozen pose
			float Elapsed = 0.0f;
			Pose Frozen, Last, Tmp;
			Inertializer Inert;

			void Initialize(Context& c) override {
				Current = Entry;
				Previous = -1;
				Running = -1;
				Elapsed = 0.0f;
				Frozen.clear();
				Inert.Active = false;
				if (Current >= 0) Enter(c, Current);
			}
			void Enter(Context& c, int s) {
				State& st = States[s];
				st.Seconds = 0.0f;
				st.Report.Reset();
				if (st.Root) st.Root->Initialize(c);
			}
			void FillScope(int s, float weight) {
				State& st = States[s];
				const PlayerReport& r = st.Report;
				const float phase = std::max(r.Phase, 0.0f);
				const float left = r.Loop ? 1.0f - Frac(phase) : std::max(0.0f, 1.0f - phase);
				st.Scope.Seconds = st.Seconds;
				st.Scope.Normalized = phase;
				st.Scope.RemainingRatio = left;
				st.Scope.Remaining = left * r.Seconds;
				st.Scope.Weight = weight;
			}
			void UpdateState(Context& c, const UpdateArgs& a, int s, float weight, bool active) {
				State& st = States[s];
				{ float& w = (*c.Weights)[st.Node]; w = std::max(w, weight); }
				if (!st.Root) return;
				FillScope(s, weight);
				StateScope* scope = c.Scope;
				PlayerReport* report = c.Report;
				c.Scope = &st.Scope;
				st.Report.Reset();
				c.Report = &st.Report;
				st.Root->Update(c, { a.Dt, weight, active });
				c.Scope = scope;
				c.Report = report;
			}
			float BlendWeight() const {
				if (Running < 0) return 1.0f;
				const Trans& t = Transitions[Running];
				if (t.Inertial) return 1.0f;
				return ApplyBlendCurve(t.Curve, &t.Custom, Elapsed / std::max(t.Duration, kEps));
			}
			bool Ready(Context& c, const Trans& t, int from) {
				const State& st = States[from];
				if (t.HasExitTime) {
					const float phase = st.Report.Weight >= 0.0f ? st.Report.Phase : 0.0f;
					const bool loop = st.Report.Weight >= 0.0f && st.Report.Loop;
					const bool reached = (!loop || t.ExitTime >= 1.0f) ? phase >= t.ExitTime : Frac(phase) >= t.ExitTime;
					if (!reached) return false;
				}
				StateScope* scope = c.Scope;
				c.Scope = &States[from].Scope;
				bool ok = !t.Condition || t.Condition(c) != 0.0f;
				if (ok && t.HasExpr) {
					c.FillExpressionValues();
					ok = t.Expr.IsValid() && t.Expr.Evaluate(c.ExprValues.data(), c.ExprValues.size()) != 0.0;
				}
				c.Scope = scope;
				return ok;
			}
			void DoUpdate(Context& c, const UpdateArgs& a) override {
				if (Current < 0) return;
				const float w = BlendWeight();
				UpdateState(c, a, Current, a.Weight * w, a.Active);
				States[Current].Seconds += a.Dt;
				if (Running >= 0) {
					if (Previous >= 0) { UpdateState(c, a, Previous, a.Weight * (1.0f - w), false); States[Previous].Seconds += a.Dt; }
					(*c.Weights)[Transitions[Running].Node] = 1.0f;
					Elapsed += a.Dt;
					Inert.Advance(a.Dt);
					if (Elapsed >= Transitions[Running].Span()) { Running = -1; Previous = -1; Frozen.clear(); }
				}
				FillScope(Current, a.Weight * BlendWeight());

				if (Running >= 0 && !Transitions[Running].Interruptible) return;
				// Any State first, then the current state's own transitions (each by priority)
				for (int pass = 0; pass < 2; pass++) {
					const std::vector<int>& list = pass == 0 ? AnyOrder : States[Current].Out;
					for (int ti : list) {
						const Trans& t = Transitions[ti];
						if (t.To < 0) continue;
						if (pass == 0 && t.To == Current && !t.ToSelf) continue;
						if (Running == ti) continue;
						if (!Ready(c, t, Current)) continue;
						if (States[t.To].Conduit) {
							// Through the conduit when one of its transitions is ready as well
							for (int ci : States[t.To].Out) {
								const Trans& ct = Transitions[ci];
								if (ct.To < 0 || States[ct.To].Conduit || !Ready(c, ct, Current)) continue;
								Start(c, ti, ci);
								return;
							}
							continue;
						}
						Start(c, ti, -1);
						return;
					}
				}
			}
			void Consume(Context& c, const Trans& t) { for (int p : t.Triggers) (*c.Values)[p] = glm::vec3(0.0f); }
			void Start(Context& c, int first, int second) {
				const Trans& t = Transitions[second >= 0 ? second : first];
				Consume(c, Transitions[first]);
				if (second >= 0) Consume(c, t);
				if (!States[Current].ExitEvent.empty()) c.Events->push_back(States[Current].ExitEvent);
				const int to = t.To;
				if (t.Duration > 0.0f) {
					if (t.Inertial) { Inert.Request(t.Duration); Previous = -1; Frozen.clear(); }
					// Cut short, or back into the state that is fading out: fade from what showed
					else if ((Running >= 0 || to == Current || to == Previous) && !Last.empty()) { Previous = -2; Frozen = Last; }
					else Previous = Current;
					Running = second >= 0 ? second : first;
					Elapsed = 0.0f;
				}
				else { Previous = -1; Running = -1; Frozen.clear(); }
				Current = to;
				Enter(c, Current);
				if (!States[Current].EnterEvent.empty()) c.Events->push_back(States[Current].EnterEvent);
			}
			void EvalState(Context& c, int s, Pose& out) {
				State& st = States[s];
				if (!st.Root) { out = c.Bind; return; }
				StateScope* scope = c.Scope;
				c.Scope = &st.Scope;
				st.Root->Evaluate(c, out);
				c.Scope = scope;
			}
			void Evaluate(Context& c, Pose& out) override {
				if (Current < 0) { out = c.Bind; return; }
				EvalState(c, Current, out);
				if (Running >= 0) {
					const Trans& t = Transitions[Running];
					if (t.Inertial) Inert.Apply(out, t.Curve, &t.Custom);
					else {
						if (Previous >= 0) EvalState(c, Previous, Tmp);
						else Tmp = Frozen;
						if (Tmp.size() == out.size()) {
							if (t.Profile.empty() || !c.Skel || c.Skel->Nodes.size() != out.size())
								AnimationSampler::BlendPoses(Tmp, out, BlendWeight(), out);
							else {
								// Each bone at its own pace
								Transitions[Running].BuildProfile(*c.Skel);
								const std::vector<float>& k = Transitions[Running].Scale;
								for (size_t n = 0; n < out.size(); n++) {
									const float w = ApplyBlendCurve(t.Curve, &t.Custom, Elapsed / std::max(t.Duration * k[n], kEps));
									out[n].Translation = glm::mix(Tmp[n].Translation, out[n].Translation, w);
									out[n].Rotation = glm::slerp(Tmp[n].Rotation, out[n].Rotation, w);
									out[n].Scale = glm::mix(Tmp[n].Scale, out[n].Scale, w);
								}
							}
						}
					}
				}
				Last = out;
				Inert.Record(out, c.Dt);
			}
		};

		// ================================================================ compiler

		namespace {
			bool MentionsName(const std::string& source, const std::string& name) {
				if (name.empty()) return false;
				for (size_t at = source.find(name); at != std::string::npos; at = source.find(name, at + 1)) {
					auto ident = [](char ch) { return std::isalnum(static_cast<unsigned char>(ch)) || ch == '_'; };
					const bool before = at == 0 || !ident(source[at - 1]);
					const bool after = at + name.size() >= source.size() || !ident(source[at + name.size()]);
					if (before && after) return true;
				}
				return false;
			}
			bool Blank(const std::string& s) { return std::all_of(s.begin(), s.end(), [](unsigned char ch) { return std::isspace(ch); }); }
			std::string Prop(const Node& n, const std::string& key, const std::string& def = {}) {
				auto it = n.Properties.find(key);
				return it != n.Properties.end() ? it->second : def;
			}
			float PropF(const Node& n, const std::string& key, float def) {
				auto it = n.Properties.find(key);
				return it != n.Properties.end() && !it->second.empty() ? static_cast<float>(std::atof(it->second.c_str())) : def;
			}
			bool PropB(const Node& n, const std::string& key) { return Prop(n, key) == "1"; }
		}

		class Compiler {
		public:
			Compiler(AnimGraphInstance& inst, Context& c, const AnimGraphDocument& doc, std::vector<std::string>& clips, std::vector<GraphMessage>& messages)
				: m_Inst(inst), m_C(c), m_Doc(doc), m_Clips(clips), m_Msgs(messages) {}

			struct Frame { const NodeGraph* G; const Node* Group; };
			using Stack = std::vector<Frame>;
			struct Src { const NodeGraph* G = nullptr; const Node* N = nullptr; const Pin* P = nullptr; Stack S; const Pin* Unlinked = nullptr; };

			PoseNode* CompileRoot() {
				const NodeGraph& root = *m_Doc.Root;
				// Saved poses first: Use Pose nodes anywhere refer to them by name
				CollectSaved(root);
				const Node* out = root.FindNodeByType(Nodes::Output);
				if (!out) { Error(0, "The graph has no Output Pose"); return Bind(); }
				return Pose(root, *out->FindInput("Pose"), {});
			}

		private:
			void Error(ID node, const std::string& text) { m_Msgs.push_back({ node, text }); }

			template<typename T> T* Make(ID id) {
				auto p = std::make_unique<T>();
				p->Id = id;
				T* raw = p.get();
				m_C.Nodes.push_back(std::move(p));
				return raw;
			}
			PoseNode* Bind() { return Make<BindPoseNode>(0); }

			int Slot(const std::string& name) {
				if (name.empty()) return -1;
				for (size_t i = 0; i < m_Clips.size(); i++) if (m_Clips[i] == name) return int(i);
				m_Clips.push_back(name);
				return int(m_Clips.size()) - 1;
			}

			Src SourceOf(const NodeGraph& g, const Pin& input, Stack stack) {
				auto [n, p] = g.GetSource(input.PinID);
				if (!n || !p) { Src s; s.Unlinked = &input; return s; }
				if (n->IsGroup() && n->Subgraph) {
					const NodeGraph& sub = *n->Subgraph;
					const Node* go = sub.FindNodeByType(GroupOutputType);
					const Pin* gin = go ? go->FindInput(p->Name) : nullptr;
					if (!gin) { Src s; s.Unlinked = &input; return s; }
					stack.push_back({ &g, n });
					return SourceOf(sub, *gin, stack);
				}
				if (n->TypeName == GroupInputType) {
					if (stack.empty()) { Src s; s.Unlinked = &input; return s; }
					const Frame f = stack.back();
					stack.pop_back();
					const Pin* outer = f.Group->FindInput(p->Name);
					if (!outer) { Src s; s.Unlinked = &input; return s; }
					return SourceOf(*f.G, *outer, stack);
				}
				Src s;
				s.G = &g; s.N = n; s.P = p; s.S = std::move(stack);
				return s;
			}

			// ---------------------------------------------------------------- values

			FloatFn Float(const NodeGraph& g, const Node& node, const char* pin, const Stack& stack, float def = 0.0f) {
				const Pin* in = node.FindInput(pin);
				if (!in) return [def](Context&) { return def; };
				const Src s = SourceOf(g, *in, stack);
				if (s.Unlinked) { const float v = s.Unlinked->DefaultValue.x; return [v](Context&) { return v; }; }
				if (s.P->Type == PinType::Vec3) { VecFn v = Value3(s); return [v](Context& c) { return v(c).x; }; }
				return Value(s);
			}
			VecFn Vec(const NodeGraph& g, const Node& node, const char* pin, const Stack& stack) {
				const Pin* in = node.FindInput(pin);
				if (!in) return [](Context&) { return glm::vec3(0.0f); };
				const Src s = SourceOf(g, *in, stack);
				if (s.Unlinked) { const glm::vec3 v(s.Unlinked->DefaultValue); return [v](Context&) { return v; }; }
				if (s.P->Type == PinType::Vec3) return Value3(s);
				FloatFn f = Value(s);
				return [f](Context& c) { return glm::vec3(f(c)); };
			}

			bool Enter(const Node* n) {
				if (m_InProgress.count(n)) { Error(n->NodeID, "This node feeds itself (a loop in the graph)"); return false; }
				m_InProgress.insert(n);
				return true;
			}
			void Leave(const Node* n) { m_InProgress.erase(n); }

			VecFn Value3(const Src& s) {
				const Node& n = *s.N;
				if (n.TypeName == Nodes::Vector) {
					if (!Enter(&n)) return [](Context&) { return glm::vec3(0.0f); };
					FloatFn x = Float(*s.G, n, "X", s.S), y = Float(*s.G, n, "Y", s.S), z = Float(*s.G, n, "Z", s.S);
					Leave(&n);
					return [x, y, z](Context& c) { return glm::vec3(x(c), y(c), z(c)); };
				}
				if (n.TypeName == Nodes::Parameter) {
					const int i = Param(n);
					if (i < 0) return [](Context&) { return glm::vec3(0.0f); };
					return [i](Context& c) { return (*c.Values)[i]; };
				}
				FloatFn f = Value(s);
				return [f](Context& c) { return glm::vec3(f(c)); };
			}

			int Param(const Node& n) {
				const std::string name = Prop(n, "Parameter");
				const int i = m_Doc.FindParameter(name);
				if (i < 0) { Error(n.NodeID, name.empty() ? "Pick a parameter" : "No parameter named '" + name + "'"); return -1; }
				if (m_Triggers && m_Doc.Parameters[i].Type == ParamType::Trigger
					&& std::find(m_Triggers->begin(), m_Triggers->end(), i) == m_Triggers->end()) m_Triggers->push_back(i);
				return i;
			}

			FloatFn Value(const Src& s) {
				const Node& n = *s.N;
				const NodeGraph& g = *s.G;
				const Stack& st = s.S;
				const std::string& type = n.TypeName;
				auto zero = [](Context&) { return 0.0f; };
				if (!IsValueNode(type)) { Error(n.NodeID, "Not a value"); return zero; }
				if (type == Nodes::Vector) { VecFn v = Value3(s); return [v](Context& c) { return v(c).x; }; }
				if (!Enter(&n)) return zero;
				FloatFn result = zero;

				if (type == Nodes::Parameter) {
					const int i = Param(n);
					if (i >= 0) {
						if (s.P->Name == "Is Set") result = [i](Context& c) { return (*c.Values)[i].x != 0.0f ? 1.0f : 0.0f; };
						else result = [i](Context& c) { return (*c.Values)[i].x; };
					}
				}
				else if (type == Nodes::Float) result = Float(g, n, "Value", st);
				else if (type == Nodes::Bool) { FloatFn v = Float(g, n, "Value", st); result = [v](Context& c) { return v(c) != 0.0f ? 1.0f : 0.0f; }; }
				else if (type == Nodes::Math) {
					FloatFn a = Float(g, n, "A", st), b = Float(g, n, "B", st);
					const std::string op = Prop(n, "Operation", "Add");
					if (op == "Add") result = [a, b](Context& c) { return a(c) + b(c); };
					else if (op == "Subtract") result = [a, b](Context& c) { return a(c) - b(c); };
					else if (op == "Multiply") result = [a, b](Context& c) { return a(c) * b(c); };
					else if (op == "Divide") result = [a, b](Context& c) { const float d = b(c); return d != 0.0f ? a(c) / d : 0.0f; };
					else if (op == "Min") result = [a, b](Context& c) { return std::min(a(c), b(c)); };
					else if (op == "Max") result = [a, b](Context& c) { return std::max(a(c), b(c)); };
					else if (op == "Power") result = [a, b](Context& c) { return std::pow(a(c), b(c)); };
					else if (op == "Modulo") result = [a, b](Context& c) { const float d = b(c); return d != 0.0f ? std::fmod(a(c), d) : 0.0f; };
					else if (op == "Abs") result = [a](Context& c) { return std::abs(a(c)); };
					else if (op == "Negate") result = [a](Context& c) { return -a(c); };
					else if (op == "Sign") result = [a](Context& c) { const float v = a(c); return float((v > 0.0f) - (v < 0.0f)); };
					else if (op == "Floor") result = [a](Context& c) { return std::floor(a(c)); };
					else if (op == "Round") result = [a](Context& c) { return std::round(a(c)); };
					else if (op == "Sqrt") result = [a](Context& c) { return std::sqrt(std::max(a(c), 0.0f)); };
					else if (op == "Sin") result = [a](Context& c) { return std::sin(a(c)); };
					else if (op == "Cos") result = [a](Context& c) { return std::cos(a(c)); };
				}
				else if (type == Nodes::Compare) {
					FloatFn a = Float(g, n, "A", st), b = Float(g, n, "B", st);
					const std::string op = Prop(n, "Operation", "Greater");
					if (op == "Greater") result = [a, b](Context& c) { return a(c) > b(c) ? 1.0f : 0.0f; };
					else if (op == "Greater Equal") result = [a, b](Context& c) { return a(c) >= b(c) ? 1.0f : 0.0f; };
					else if (op == "Less") result = [a, b](Context& c) { return a(c) < b(c) ? 1.0f : 0.0f; };
					else if (op == "Less Equal") result = [a, b](Context& c) { return a(c) <= b(c) ? 1.0f : 0.0f; };
					else if (op == "Equal") result = [a, b](Context& c) { return std::abs(a(c) - b(c)) <= 1e-4f ? 1.0f : 0.0f; };
					else result = [a, b](Context& c) { return std::abs(a(c) - b(c)) > 1e-4f ? 1.0f : 0.0f; };
				}
				else if (type == Nodes::Logic) {
					FloatFn a = Float(g, n, "A", st), b = Float(g, n, "B", st);
					const std::string op = Prop(n, "Operation", "And");
					if (op == "And") result = [a, b](Context& c) { return a(c) != 0.0f && b(c) != 0.0f ? 1.0f : 0.0f; };
					else if (op == "Or") result = [a, b](Context& c) { return a(c) != 0.0f || b(c) != 0.0f ? 1.0f : 0.0f; };
					else if (op == "Xor") result = [a, b](Context& c) { return (a(c) != 0.0f) != (b(c) != 0.0f) ? 1.0f : 0.0f; };
					else result = [a](Context& c) { return a(c) != 0.0f ? 0.0f : 1.0f; };
				}
				else if (type == Nodes::Clamp) {
					FloatFn v = Float(g, n, "Value", st), lo = Float(g, n, "Min", st), hi = Float(g, n, "Max", st);
					result = [v, lo, hi](Context& c) { const float l = lo(c), h = hi(c); return std::clamp(v(c), std::min(l, h), std::max(l, h)); };
				}
				else if (type == Nodes::MapRange) {
					FloatFn v = Float(g, n, "Value", st), a = Float(g, n, "From Min", st), b = Float(g, n, "From Max", st);
					FloatFn x = Float(g, n, "To Min", st), y = Float(g, n, "To Max", st);
					const bool clamp = PropB(n, "Clamp");
					result = [=](Context& c) {
						const float fa = a(c), fb = b(c);
						float t = fb != fa ? (v(c) - fa) / (fb - fa) : 0.0f;
						if (clamp) t = std::clamp(t, 0.0f, 1.0f);
						return x(c) + (y(c) - x(c)) * t;
					};
				}
				else if (type == Nodes::Select) {
					FloatFn cond = Float(g, n, "Condition", st), a = Float(g, n, "True", st), b = Float(g, n, "False", st);
					result = [cond, a, b](Context& c) { return cond(c) != 0.0f ? a(c) : b(c); };
				}
				else if (type == Nodes::Expression) {
					const std::string text = Prop(n, "Expression");
					auto expr = std::make_shared<Expression>();
					if (Blank(text)) Error(n.NodeID, "Write an expression");
					else if (!expr->Compile(text, m_C.ExprVars)) Error(n.NodeID, "'" + text + "': " + expr->Error());
					else {
						Triggers(text);
						result = [expr](Context& c) { c.FillExpressionValues(); return float(expr->Evaluate(c.ExprValues.data(), c.ExprValues.size())); };
					}
				}
				else if (type == Nodes::StateInfo) {
					const std::string v = Prop(n, "Value", "Time In State");
					if (v == "Normalized Time") result = [](Context& c) { return c.Scope ? c.Scope->Normalized : 0.0f; };
					else if (v == "Time Remaining") result = [](Context& c) { return c.Scope ? c.Scope->Remaining : 0.0f; };
					else if (v == "Time Remaining Ratio") result = [](Context& c) { return c.Scope ? c.Scope->RemainingRatio : 0.0f; };
					else if (v == "Blend Weight") result = [](Context& c) { return c.Scope ? c.Scope->Weight : 1.0f; };
					else result = [](Context& c) { return c.Scope ? c.Scope->Seconds : 0.0f; };
				}
				else if (type == Nodes::Curve) {
					const std::string name = Prop(n, "Curve");
					if (name.empty()) Error(n.NodeID, "Name the curve");
					result = [name](Context& c) { return c.Inst->GetCurve(name); };
				}
				else if (type == Nodes::Time) {
					FloatFn speed = Float(g, n, "Speed", st, 1.0f);
					result = [speed](Context& c) { return c.Time * speed(c); };
				}
				else if (type == Nodes::Oscillator) {
					FloatFn f = Float(g, n, "Frequency", st, 1.0f), a = Float(g, n, "Amplitude", st, 1.0f), ph = Float(g, n, "Phase", st), off = Float(g, n, "Offset", st);
					const std::string wave = Prop(n, "Wave", "Sine");
					result = [=](Context& c) { return off(c) + a(c) * Wave(wave, c.Time * f(c) + ph(c)); };
				}
				else if (type == Nodes::Noise) {
					FloatFn f = Float(g, n, "Frequency", st, 1.0f), a = Float(g, n, "Amplitude", st, 1.0f), seed = Float(g, n, "Seed", st);
					const int octaves = std::clamp(int(PropF(n, "Octaves", 2.0f)), 1, 6);
					const bool perCharacter = Prop(n, "Per Character", "1") == "1";
					const uint32_t node = uint32_t(n.NodeID);
					result = [=](Context& c) {
						const uint32_t sd = HashU(uint32_t(int(seed(c))) * 2654435761u ^ node ^ (perCharacter ? c.Seed : 0u));
						return a(c) * Fbm(c.Time * f(c), sd, octaves);
					};
				}
				else if (type == Nodes::Smooth) {
					FloatFn v = Float(g, n, "Value", st), speed = Float(g, n, "Speed", st, 5.0f);
					struct State { uint64_t Frame = ~0ull; bool Started = false; float Value = 0.0f; };
					auto state = std::make_shared<State>();
					result = [v, speed, state](Context& c) {
						if (state->Frame != c.Frame) {
							state->Frame = c.Frame;
							const float target = v(c);
							if (!state->Started) { state->Value = target; state->Started = true; }
							else state->Value += (target - state->Value) * (1.0f - std::exp(-std::max(speed(c), 0.0f) * c.Dt));
						}
						return state->Value;
					};
				}
				else if (type == Nodes::SpringValue) {
					FloatFn target = Float(g, n, "Target", st), freq = Float(g, n, "Frequency", st, 2.0f), damp = Float(g, n, "Damping", st, 0.4f);
					struct State { uint64_t Frame = ~0ull; bool Started = false; float Value = 0.0f, Velocity = 0.0f; };
					auto state = std::make_shared<State>();
					result = [target, freq, damp, state](Context& c) {
						if (state->Frame != c.Frame) {
							state->Frame = c.Frame;
							const float x = target(c);
							if (!state->Started) { state->Value = x; state->Started = true; }
							else {
								const float w = 6.2831853f * std::max(freq(c), 0.0f), z = std::max(damp(c), 0.0f);
								const int steps = std::clamp(int(std::ceil(c.Dt / (1.0f / 240.0f))), 1, 16);
								const float h = c.Dt / float(steps);
								for (int i = 0; i < steps; i++) {
									state->Velocity += (w * w * (x - state->Value) - 2.0f * z * w * state->Velocity) * h;
									state->Value += state->Velocity * h;
								}
							}
						}
						return state->Value;
					};
				}
				else if (type == Nodes::Random) {
					FloatFn lo = Float(g, n, "Min", st), hi = Float(g, n, "Max", st, 1.0f), interval = Float(g, n, "Interval", st), seed = Float(g, n, "Seed", st);
					const uint32_t node = uint32_t(n.NodeID);
					result = [=](Context& c) {
						const float every = interval(c);
						const uint32_t tick = every > 0.0f ? uint32_t(std::floor(c.Time / every)) : 0u;
						const uint32_t h = HashU(c.Seed ^ node * 2246822519u ^ uint32_t(int(seed(c))) * 3266489917u ^ tick * 668265263u);
						return lo(c) + (hi(c) - lo(c)) * (float(h) / 4294967295.0f);
					};
				}
				else if (type == Nodes::Motion) {
					const std::string out = s.P->Name;
					if (out == "Forward") result = [](Context& c) { return c.MotionNow().Forward; };
					else if (out == "Side") result = [](Context& c) { return c.MotionNow().Side; };
					else if (out == "Turn Rate") result = [](Context& c) { return c.MotionNow().Turn; };
					else if (out == "Vertical") result = [](Context& c) { return c.MotionNow().Vertical; };
					else result = [](Context& c) { return c.MotionNow().Speed; };
				}
				Leave(&n);
				return result;
			}

			void Triggers(const std::string& text) {
				if (!m_Triggers) return;
				for (size_t p = 0; p < m_Doc.Parameters.size(); p++)
					if (m_Doc.Parameters[p].Type == ParamType::Trigger && MentionsName(text, m_Doc.Parameters[p].Name)
						&& std::find(m_Triggers->begin(), m_Triggers->end(), int(p)) == m_Triggers->end()) m_Triggers->push_back(int(p));
			}

			// ---------------------------------------------------------------- poses

			PoseNode* Pose(const NodeGraph& g, const Pin& input, const Stack& stack) {
				const Src s = SourceOf(g, input, stack);
				if (s.Unlinked || s.P->Type != PinType::Pose) return Bind();
				if (!Enter(s.N)) return Bind();
				PoseNode* p = CompilePose(s);
				Leave(s.N);
				return p ? p : Bind();
			}
			PoseNode* PoseIn(const NodeGraph& g, const Node& n, const char* pin, const Stack& st) {
				const Pin* in = n.FindInput(pin);
				return in ? Pose(g, *in, st) : Bind();
			}
			PoseNode* PoseInOrNull(const NodeGraph& g, const Node& n, const char* pin, const Stack& st) {
				const Pin* in = n.FindInput(pin);
				if (!in) return nullptr;
				const Src s = SourceOf(g, *in, st);
				if (s.Unlinked) return nullptr;
				return Pose(g, *in, st);
			}

			void SetupPlayer(PlayerBase* p, const NodeGraph& g, const Node& n, const Stack& st) {
				p->Loop = Prop(n, "Loop", "1") == "1";
				p->Rate = Float(g, n, "Play Rate", st, 1.0f);
				p->Start = Float(g, n, "Start", st, 0.0f);
				p->Sync = Prop(n, "Sync Group");
				p->Notifies = ParseNotifies(Prop(n, "Notifies"));
			}

			PoseNode* CompilePose(const Src& s) {
				const Node& n = *s.N;
				const NodeGraph& g = *s.G;
				const Stack& st = s.S;
				const std::string& type = n.TypeName;
				const ID id = n.NodeID;

				if (type == Nodes::Clip) {
					auto* p = Make<ClipNode>(id);
					SetupPlayer(p, g, n, st);
					const std::string clip = Prop(n, "Clip");
					if (clip.empty()) Error(id, "Pick a clip");
					p->Slot = Slot(clip);
					return p;
				}
				if (type == Nodes::BlendSpace1D || type == Nodes::BlendSpace2D) {
					auto* p = Make<BlendSpaceNode>(id);
					SetupPlayer(p, g, n, st);
					p->TwoD = type == Nodes::BlendSpace2D;
					p->Samples = ParseSamples(Prop(n, "Samples"));
					if (p->Samples.empty()) Error(id, "Add samples (clips placed on the blend space)");
					for (const auto& sm : p->Samples) p->Slots.push_back(Slot(sm.Clip));
					p->X = Float(g, n, "X", st);
					if (p->TwoD) p->Y = Float(g, n, "Y", st);
					return p;
				}
				if (type == Nodes::BindPose) return Make<BindPoseNode>(id);
				if (type == Nodes::Blend) {
					auto* p = Make<BlendNode>(id);
					p->A = PoseIn(g, n, "A", st);
					p->B = PoseIn(g, n, "B", st);
					p->Alpha = Float(g, n, "Alpha", st, 0.5f);
					return p;
				}
				if (type == Nodes::BlendBool || type == Nodes::BlendInt) {
					auto* p = Make<SwitchNode>(id);
					p->IsBool = type == Nodes::BlendBool;
					if (p->IsBool) {
						p->Children = { PoseIn(g, n, "True", st), PoseIn(g, n, "False", st) };
						p->Index = Float(g, n, "Active", st);
					}
					else {
						const int count = std::clamp(int(PropF(n, "Count", 3.0f)), 2, 8);
						for (int k = 0; k < count; k++) p->Children.push_back(PoseIn(g, n, ("Pose " + std::to_string(k)).c_str(), st));
						p->Index = Float(g, n, "Index", st);
					}
					p->BlendTime = std::max(PropF(n, "Blend Time", 0.2f), 0.0f);
					p->Inertial = Prop(n, "Blend") == "Inertialization";
					p->ResetChild = PropB(n, "Reset Child");
					return p;
				}
				if (type == Nodes::LayeredBlend) {
					auto* p = Make<LayeredBlendNode>(id);
					p->Base = PoseIn(g, n, "Base", st);
					p->Blend = PoseIn(g, n, "Blend", st);
					p->Weight = Float(g, n, "Weight", st, 1.0f);
					p->Mask.Bones = ParseNames(Prop(n, "Bones"));
					p->Mask.Depth = int(PropF(n, "Blend Depth", 0.0f));
					p->MeshSpace = PropB(n, "Mesh Space Rotation");
					if (p->Mask.Bones.empty()) Error(id, "Name the bones the blend pose goes on (e.g. mixamorig:Spine1)");
					return p;
				}
				if (type == Nodes::ApplyAdditive) {
					auto* p = Make<ApplyAdditiveNode>(id);
					p->Base = PoseIn(g, n, "Base", st);
					p->Additive = PoseIn(g, n, "Additive", st);
					p->Reference = PoseInOrNull(g, n, "Reference", st);
					p->Alpha = Float(g, n, "Alpha", st, 1.0f);
					p->Mask.Bones = ParseNames(Prop(n, "Bones"));
					return p;
				}
				if (type == Nodes::Slot) {
					auto* p = Make<SlotNode>(id);
					p->Name = Prop(n, "Slot", "DefaultSlot");
					p->Source = PoseIn(g, n, "Source", st);
					return p;
				}
				if (type == Nodes::UsePose) {
					const std::string name = Prop(n, "Name");
					auto it = m_Saved.find(name);
					if (it == m_Saved.end()) { Error(id, "No Save Pose named '" + name + "'"); return Bind(); }
					auto* p = Make<UsePoseNode>(id);
					p->Saved = SavedPose(name);
					return p->Saved ? p : Bind();
				}
				if (type == Nodes::TwoBoneIK) {
					auto* p = Make<TwoBoneIKNode>(id);
					Controller(p, g, n, st);
					p->Target = Vec(g, n, "Target", st);
					p->Pole = Vec(g, n, "Pole", st);
					p->UsePole = PropB(n, "Use Pole");
					return p;
				}
				if (type == Nodes::LookAt) {
					auto* p = Make<LookAtNode>(id);
					Controller(p, g, n, st);
					p->Target = Vec(g, n, "Target", st);
					const std::string axis = Prop(n, "Axis", "+Y");
					const float sign = axis[0] == '-' ? -1.0f : 1.0f;
					p->Axis = axis.size() > 1 && axis[1] == 'X' ? glm::vec3(sign, 0, 0) : axis.size() > 1 && axis[1] == 'Z' ? glm::vec3(0, 0, sign) : glm::vec3(0, sign, 0);
					p->ClampDeg = PropF(n, "Clamp", 0.0f);
					return p;
				}
				if (type == Nodes::TransformBone) {
					auto* p = Make<TransformBoneNode>(id);
					Controller(p, g, n, st);
					p->T = Vec(g, n, "Translation", st);
					p->R = Vec(g, n, "Rotation", st);
					p->S = Vec(g, n, "Scale", st);
					p->Replace = Prop(n, "Mode") == "Replace";
					p->ModelSpace = Prop(n, "Space") == "Model";
					return p;
				}
				if (type == Nodes::EvaluateClip) {
					auto* p = Make<EvaluateClipNode>(id);
					p->Loop = Prop(n, "Loop", "1") == "1";
					p->Normalized = PropB(n, "Normalized");
					p->Time = Float(g, n, "Time", st, 0.0f);
					p->Notifies = ParseNotifies(Prop(n, "Notifies"));
					const std::string clip = Prop(n, "Clip");
					if (clip.empty()) Error(id, "Pick a clip");
					p->Slot = Slot(clip);
					return p;
				}
				if (type == Nodes::CopyBone) {
					auto* p = Make<CopyBoneNode>(id);
					Controller(p, g, n, st);
					p->World = false;
					p->Source = Prop(n, "Source");
					p->Rotation = PropB(n, "Copy Rotation");
					p->Translation = PropB(n, "Copy Translation");
					if (p->Source.empty()) Error(id, "Pick the Source bone");
					return p;
				}
				if (type == Nodes::Fabrik) {
					auto* p = Make<FabrikNode>(id);
					Controller(p, g, n, st);
					p->Target = Vec(g, n, "Target", st);
					p->Length = std::clamp(int(PropF(n, "Chain Length", 3.0f)), 1, 64);
					p->Iterations = std::clamp(int(PropF(n, "Iterations", 12.0f)), 1, 100);
					return p;
				}
				if (type == Nodes::WiggleBone) {
					auto* p = Make<WiggleBoneNode>(id);
					Controller(p, g, n, st);
					p->World = false;
					p->Amount = Vec(g, n, "Amount", st);
					p->Frequency = Float(g, n, "Frequency", st, 1.5f);
					p->Seed = uint32_t(std::max(PropF(n, "Seed", 0.0f), 0.0f));
					return p;
				}
				if (type == Nodes::OscillateBone) {
					auto* p = Make<OscillateBoneNode>(id);
					Controller(p, g, n, st);
					p->World = false;
					p->Rotation = Vec(g, n, "Rotation", st);
					p->Translation = Vec(g, n, "Translation", st);
					p->Scale = Vec(g, n, "Scale", st);
					p->Frequency = Float(g, n, "Frequency", st, 0.25f);
					p->Phase = Float(g, n, "Phase", st);
					return p;
				}
				if (type == Nodes::JiggleChain) {
					auto* p = Make<JiggleChainNode>(id);
					Controller(p, g, n, st);
					p->World = false;
					p->Length = std::clamp(int(PropF(n, "Chain Length", 4.0f)), 1, 64);
					p->Stiffness = std::max(PropF(n, "Stiffness", 6.0f), 0.0f);
					p->Damping = std::clamp(PropF(n, "Damping", 0.15f), 0.0f, 1.0f);
					p->Gravity = PropF(n, "Gravity", 4.0f);
					return p;
				}
				if (type == Nodes::Lean) {
					auto* p = Make<LeanNode>(id);
					Controller(p, g, n, st);
					p->World = false;
					p->Amount = PropF(n, "Amount", 4.0f);
					p->MaxDeg = std::max(PropF(n, "Max", 20.0f), 0.0f);
					p->Smoothing = std::max(PropF(n, "Smoothing", 6.0f), 0.0f);
					return p;
				}
				if (type == Nodes::FootPlacement) {
					auto* p = Make<FootPlacementNode>(id);
					p->Input = PoseIn(g, n, "Pose", st);
					p->Alpha = Float(g, n, "Alpha", st, 1.0f);
					p->Bone = Prop(n, "Pelvis");
					p->Feet[0] = Prop(n, "Left Foot");
					p->Feet[1] = Prop(n, "Right Foot");
					if (p->Bone.empty()) Error(id, "Pick the pelvis (hips) bone");
					if (p->Feet[0].empty() || p->Feet[1].empty()) Error(id, "Pick both feet");
					p->MaxStep = std::max(PropF(n, "Max Step", 0.5f), 0.0f);
					p->Smoothing = std::max(PropF(n, "Smoothing", 12.0f), 0.0f);
					p->Align = Prop(n, "Align to Slope", "1") == "1";
					return p;
				}
				if (type == Nodes::ProceduralLegs) {
					auto* p = Make<ProceduralLegsNode>(id);
					p->Input = PoseIn(g, n, "Pose", st);
					p->Alpha = Float(g, n, "Alpha", st, 1.0f);
					p->FeetNames = ParseNames(Prop(n, "Feet"));
					if (p->FeetNames.empty()) Error(id, "Add the feet (the end bone of each leg)");
					p->Bone = p->FeetNames.empty() ? std::string() : p->FeetNames.front();
					p->StepDistance = std::max(PropF(n, "Step Distance", 0.35f), 0.01f);
					p->StepTime = std::max(PropF(n, "Step Time", 0.22f), 0.02f);
					p->StepHeight = std::max(PropF(n, "Step Height", 0.12f), 0.0f);
					p->Lead = std::max(PropF(n, "Lead", 0.6f), 0.0f);
					return p;
				}
				if (type == Nodes::SpringBone) {
					auto* p = Make<SpringBoneNode>(id);
					Controller(p, g, n, st);
					p->World = false;
					p->Stiffness = std::max(PropF(n, "Stiffness", 40.0f), 0.0f);
					p->Damping = std::clamp(PropF(n, "Damping", 0.25f), 0.0f, 1.0f);
					p->Gravity = PropF(n, "Gravity", 0.0f);
					return p;
				}
				if (type == Nodes::Mirror) {
					auto* p = Make<MirrorNode>(id);
					p->Input = PoseIn(g, n, "Pose", st);
					p->Alpha = Float(g, n, "Alpha", st, 1.0f);
					const std::string axis = Prop(n, "Axis", "X");
					p->Axis = axis == "Y" ? 1 : axis == "Z" ? 2 : 0;
					p->AtCharacter = Prop(n, "Plane", "Character") != "Model";
					for (const std::string& pair : ParseNames(Prop(n, "Pairs"))) {
						const size_t eq = pair.find('=');
						if (eq == std::string::npos) { Error(id, "Pairs: '" + pair + "' needs left=right"); continue; }
						std::string a = pair.substr(0, eq), b = pair.substr(eq + 1);
						while (!a.empty() && std::isspace(static_cast<unsigned char>(a.back()))) a.pop_back();
						while (!b.empty() && std::isspace(static_cast<unsigned char>(b.front()))) b.erase(b.begin());
						p->Pairs.push_back({ a, b });
					}
					return p;
				}
				if (type == Nodes::AimOffset) {
					auto* p = Make<AimOffsetNode>(id);
					p->Input = PoseIn(g, n, "Pose", st);
					p->X = Float(g, n, "Yaw", st);
					p->Y = Float(g, n, "Pitch", st);
					p->Alpha = Float(g, n, "Alpha", st, 1.0f);
					p->Samples = ParseSamples(Prop(n, "Samples"));
					if (p->Samples.empty()) Error(id, "Add the aim poses (clips placed by yaw and pitch)");
					for (const auto& sm : p->Samples) p->Slots.push_back(Slot(sm.Clip));
					p->RefSlot = Slot(Prop(n, "Reference"));
					p->Frame = std::max(PropF(n, "Frame", 0.0f), 0.0f);
					return p;
				}
				if (type == Nodes::RandomPlayer) {
					auto* p = Make<RandomPlayerNode>(id);
					p->Rate = Float(g, n, "Play Rate", st, 1.0f);
					p->Notifies = ParseNotifies(Prop(n, "Notifies"));
					for (const auto& sm : ParseSamples(Prop(n, "Clips"))) {
						RandomPlayerNode::Entry e;
						e.Slot = Slot(sm.Clip);
						e.Weight = sm.Position.x;
						e.Rate = sm.Speed;
						p->Entries.push_back(e);
					}
					if (p->Entries.empty()) Error(id, "Add clips to pick from");
					p->BlendTime = std::max(PropF(n, "Blend Time", 0.25f), 0.0f);
					p->AvoidRepeat = Prop(n, "Avoid Repeat", "1") == "1";
					p->Shuffle = PropB(n, "Shuffle");
					p->Seed = static_cast<uint32_t>(std::max(PropF(n, "Seed", 0.0f), 0.0f));
					p->Event = Prop(n, "Event");
					return p;
				}
				if (type == Nodes::StateMachine) return StateMachine(n);
				Error(id, "Not a pose");
				return nullptr;
			}

			void Controller(BoneControllerNode* p, const NodeGraph& g, const Node& n, const Stack& st) {
				p->Input = PoseIn(g, n, "Pose", st);
				p->Alpha = Float(g, n, "Alpha", st, 1.0f);
				p->Bone = Prop(n, "Bone");
				p->World = Prop(n, "Space") == "World";
				if (p->Bone.empty()) Error(n.NodeID, "Pick a bone");
			}

			// ---------------------------------------------------------------- saved poses

			void CollectSaved(const NodeGraph& g) {
				for (const auto& n : g.GetNodes()) {
					if (n.TypeName == Nodes::SavePose) {
						const std::string name = Prop(n, "Name");
						if (m_Saved.count(name)) Error(n.NodeID, "Two Save Pose nodes named '" + name + "'");
						else m_Saved[name] = { &g, &n };
					}
					if (n.Subgraph) CollectSaved(*n.Subgraph);
				}
			}
			SavePoseNode* SavedPose(const std::string& name) {
				if (auto it = m_SavedNodes.find(name); it != m_SavedNodes.end()) return it->second;
				const auto [g, n] = m_Saved[name];
				if (m_SavingNow.count(name)) { Error(n->NodeID, "Save Pose '" + name + "' uses itself"); return nullptr; }
				m_SavingNow.insert(name);
				auto* p = Make<SavePoseNode>(n->NodeID);
				p->Name = name;
				m_SavedNodes[name] = p;
				p->Input = PoseIn(*g, *n, "Pose", {});
				m_SavingNow.erase(name);
				return p;
			}

			// ---------------------------------------------------------------- state machines

			PoseNode* StateMachine(const Node& smNode) {
				auto* sm = Make<StateMachineNode>(smNode.NodeID);
				sm->Name = smNode.Title;
				m_C.Machines.push_back(sm);
				if (!smNode.Subgraph) return sm;
				const NodeGraph& g = *smNode.Subgraph;

				std::unordered_map<ID, int> index;
				for (const auto& n : g.GetNodes()) {
					if (n.TypeName != Nodes::State && n.TypeName != Nodes::Conduit) continue;
					StateMachineNode::State s;
					s.Name = n.Title;
					s.Node = n.NodeID;
					s.Conduit = n.TypeName == Nodes::Conduit;
					s.EnterEvent = Prop(n, "Enter Event");
					s.ExitEvent = Prop(n, "Exit Event");
					index[n.NodeID] = int(sm->States.size());
					sm->States.push_back(std::move(s));
				}
				if (sm->States.empty()) Error(smNode.NodeID, "The state machine has no states");

				// What a transition pin leads to: a state, or Any State (-1)
				auto stateOf = [&](const Node* n) -> int {
					if (!n) return -3;
					if (n->TypeName == Nodes::AnyState) return -1;
					auto it = index.find(n->NodeID);
					return it != index.end() ? it->second : -3;
				};

				if (const Node* entry = g.FindNodeByType(Nodes::Entry))
					for (const auto& [tn, tp] : g.GetTargets(entry->FindOutput("Start")->PinID)) {
						const int s = stateOf(tn);
						if (s >= 0 && !sm->States[s].Conduit) { sm->Entry = s; break; }
					}
				if (sm->Entry < 0 && !sm->States.empty()) {
					Error(smNode.NodeID, "Link the Entry to the first state");
					for (size_t i = 0; i < sm->States.size(); i++) if (!sm->States[i].Conduit) { sm->Entry = int(i); break; }
				}

				for (const auto& n : g.GetNodes()) {
					if (n.TypeName != Nodes::Transition) continue;
					StateMachineNode::Trans t;
					t.Node = n.NodeID;
					auto [fromNode, fromPin] = g.GetSource(n.FindInput("From")->PinID);
					t.From = stateOf(fromNode);
					for (const auto& [tn, tp] : g.GetTargets(n.FindOutput("To")->PinID)) { t.To = stateOf(tn); if (t.To >= 0) break; }
					if (t.From == -3 || t.To < 0) { Error(n.NodeID, "Link the transition from a state (or Any State) to a state"); continue; }
					m_Triggers = &t.Triggers;
					const Pin* cond = n.FindInput("Condition");
					const Src cs = SourceOf(g, *cond, {});
					if (!cs.Unlinked) t.Condition = Float(g, n, "Condition", {});
					else if (cond->DefaultValue.x == 0.0f) t.Condition = [](Context&) { return 0.0f; };
					const std::string expr = Prop(n, "Expression");
					if (!Blank(expr)) {
						t.HasExpr = true;
						if (!t.Expr.Compile(expr, m_C.ExprVars)) Error(n.NodeID, "'" + expr + "': " + t.Expr.Error());
						Triggers(expr);
					}
					m_Triggers = nullptr;
					t.HasExitTime = PropB(n, "Has Exit Time");
					t.ExitTime = PropF(n, "Exit Time", 1.0f);
					t.Duration = std::max(PropF(n, "Duration", 0.2f), 0.0f);
					t.Curve = BlendCurveFromName(Prop(n, "Curve", "Smooth Step"));
					if (t.Curve == BlendCurve::Custom) ParseCurvePoints(Prop(n, "Custom Curve"), t.Custom);
					t.Inertial = Prop(n, "Blend") == "Inertialization";
					t.Interruptible = Prop(n, "Interruptible", "1") == "1";
					t.ToSelf = PropB(n, "Can Enter Self");
					t.Priority = int(PropF(n, "Priority", 0.0f));
					for (const std::string& entry : ParseNames(Prop(n, "Blend Profile"))) {
						const size_t eq = entry.rfind('=');
						if (eq == std::string::npos) { Error(n.NodeID, "Blend Profile: '" + entry + "' needs bone=multiple"); continue; }
						std::string bone = entry.substr(0, eq);
						while (!bone.empty() && std::isspace(static_cast<unsigned char>(bone.back()))) bone.pop_back();
						const float k = std::max(static_cast<float>(std::atof(entry.c_str() + eq + 1)), 0.01f);
						t.Profile.push_back({ bone, k });
						t.Longest = std::max(t.Longest, k);
					}
					sm->Transitions.push_back(std::move(t));
				}
				// Order: priority (higher first), then as they were added
				std::vector<int> order(sm->Transitions.size());
				for (size_t i = 0; i < order.size(); i++) order[i] = int(i);
				std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return sm->Transitions[a].Priority > sm->Transitions[b].Priority; });
				for (int i : order) {
					const int from = sm->Transitions[i].From;
					if (from == -1) sm->AnyOrder.push_back(i);
					else sm->States[from].Out.push_back(i);
				}

				// Each state's pose graph
				for (auto& s : sm->States) {
					if (s.Conduit) continue;
					const Node* sn = g.FindNode(s.Node);
					if (!sn || !sn->Subgraph) continue;
					const Node* out = sn->Subgraph->FindNodeByType(Nodes::Output);
					if (!out) { Error(s.Node, "The state has no Output Pose"); continue; }
					s.Root = Pose(*sn->Subgraph, *out->FindInput("Pose"), {});
				}
				return sm;
			}

			AnimGraphInstance& m_Inst;
			Context& m_C;
			const AnimGraphDocument& m_Doc;
			std::vector<std::string>& m_Clips;
			std::vector<GraphMessage>& m_Msgs;
			std::set<const Node*> m_InProgress;
			std::vector<int>* m_Triggers = nullptr;
			std::unordered_map<std::string, std::pair<const NodeGraph*, const Node*>> m_Saved;
			std::unordered_map<std::string, SavePoseNode*> m_SavedNodes;
			std::set<std::string> m_SavingNow;
		};
	}

	using namespace Runtime;

	// ==================================================================== instance

	AnimGraphInstance::AnimGraphInstance() : m_Ctx(std::make_unique<Context>()) {}
	AnimGraphInstance::~AnimGraphInstance() = default;

	void AnimGraphInstance::Bind(std::shared_ptr<const AnimGraphDocument> document) {
		// What survives a recompile: parameter values by name, the state of each machine
		std::unordered_map<std::string, glm::vec3> values;
		if (m_Document)
			for (size_t i = 0; i < m_Document->Parameters.size() && i < m_Values.size(); i++) values[m_Document->Parameters[i].Name] = m_Values[i];
		std::unordered_map<ID, std::string> states;
		for (const StateMachineNode* sm : m_Ctx->Machines)
			if (sm->Current >= 0) states[sm->Id] = sm->States[sm->Current].Name;
		std::vector<Montage> montages = std::move(m_Ctx->Montages);

		m_Document = std::move(document);
		m_Ctx = std::make_unique<Context>();
		Context& c = *m_Ctx;
		c.Inst = this;
		c.Values = &m_Values;
		c.Events = &m_Events;
		c.Messages = &m_Messages;
		c.Weights = &m_NodeWeights;
		m_ClipNames.clear();
		m_Messages.clear();
		m_NodeWeights.clear();
		if (!m_Document || !m_Document->Root) { m_Values.clear(); return; }
		const AnimGraphDocument& doc = *m_Document;

		m_Values.assign(doc.Parameters.size(), glm::vec3(0.0f));
		for (size_t i = 0; i < doc.Parameters.size(); i++) {
			const GraphParameter& p = doc.Parameters[i];
			auto it = values.find(p.Name);
			if (it != values.end()) m_Values[i] = it->second;
			else if (p.Type == ParamType::Vector) m_Values[i] = p.DefaultVector;
			else if (p.Type != ParamType::Trigger) m_Values[i] = glm::vec3(p.Default, 0.0f, 0.0f);
		}
		for (const auto& p : doc.Parameters) c.ExprVars.push_back(p.Name);
		c.ExprVars.push_back("state_time");
		c.ExprVars.push_back("normalized_time");
		c.ExprVars.push_back("remaining");
		c.ExprValues.assign(c.ExprVars.size(), 0.0);

		Compiler compiler(*this, c, doc, m_ClipNames, m_Messages);
		c.Root = compiler.CompileRoot();
		c.Montages = std::move(montages);
		for (auto& m : c.Montages) m.SlotIndex = ClipSlot(m.Clip);
		Reset();
		// Back into the states the machines were in
		for (StateMachineNode* sm : c.Machines) {
			auto it = states.find(sm->Id);
			if (it == states.end()) continue;
			for (size_t s = 0; s < sm->States.size(); s++)
				if (sm->States[s].Name == it->second && !sm->States[s].Conduit) { sm->Current = int(s); sm->Enter(c, int(s)); break; }
		}
	}

	void AnimGraphInstance::Reset() {
		Context& c = *m_Ctx;
		m_Events.clear();
		m_Curves.clear();
		c.Groups.clear();
		if (c.Root) c.Root->Initialize(c);
	}

	int AnimGraphInstance::ClipSlot(const std::string& name) {
		for (size_t i = 0; i < m_ClipNames.size(); i++) if (m_ClipNames[i] == name) return int(i);
		m_ClipNames.push_back(name);
		return int(m_ClipNames.size()) - 1;
	}

	// ---- parameters

	bool AnimGraphInstance::HasParameter(const std::string& name) const { return m_Document && m_Document->FindParameter(name) >= 0; }

	bool AnimGraphInstance::SetFloat(const std::string& name, float value) {
		if (!m_Document) return false;
		const int i = m_Document->FindParameter(name);
		if (i < 0 || i >= int(m_Values.size())) return false;
		const ParamType t = m_Document->Parameters[i].Type;
		if (t == ParamType::Int) value = std::round(value);
		if (t == ParamType::Bool || t == ParamType::Trigger) value = value != 0.0f ? 1.0f : 0.0f;
		if (t == ParamType::Vector) m_Values[i] = glm::vec3(value);
		else m_Values[i].x = value;
		if (t == ParamType::Trigger && value != 0.0f) {
			m_Fired.resize(m_Values.size());
			m_Fired[i]++;
		}
		return true;
	}
	bool AnimGraphInstance::SetVector(const std::string& name, const glm::vec3& value) {
		if (!m_Document) return false;
		const int i = m_Document->FindParameter(name);
		if (i < 0 || i >= int(m_Values.size())) return false;
		m_Values[i] = value;
		return true;
	}
	float AnimGraphInstance::Get(const std::string& name) const {
		const int i = m_Document ? m_Document->FindParameter(name) : -1;
		return i >= 0 && i < int(m_Values.size()) ? m_Values[i].x : 0.0f;
	}
	glm::vec3 AnimGraphInstance::GetVector(const std::string& name) const {
		const int i = m_Document ? m_Document->FindParameter(name) : -1;
		return i >= 0 && i < int(m_Values.size()) ? m_Values[i] : glm::vec3(0.0f);
	}

	// ---- montages

	bool AnimGraphInstance::PlayMontage(const std::string& clip, const MontageSettings& settings) {
		if (clip.empty()) return false;
		Context& c = *m_Ctx;
		Montage m;
		m.Clip = clip;
		m.S = settings;
		m.SlotIndex = ClipSlot(clip);
		m.Time = std::max(settings.Start, 0.0f);
		m.Weight = settings.BlendIn > 0.0f ? 0.0f : 1.0f;
		m.Serial = ++c.MontageSerial;
		// Sections: "Name@seconds", then ">Next" / ">" (ends) / nothing (the next in time)
		if (!settings.Sections.empty()) {
			std::vector<std::string> links;
			std::string part;
			std::stringstream in(settings.Sections);
			while (std::getline(in, part, ';')) {
				const size_t at = part.find('@');
				if (at == std::string::npos) continue;
				auto trim = [](std::string s) {
					while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
					while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
					return s;
				};
				Montage::Section s;
				s.Name = trim(part.substr(0, at));
				const size_t gt = part.find('>', at);
				s.Start = std::max(static_cast<float>(std::atof(part.substr(at + 1, gt == std::string::npos ? std::string::npos : gt - at - 1).c_str())), 0.0f);
				m.Sections.push_back(s);
				links.push_back(gt == std::string::npos ? std::string("\x01") : trim(part.substr(gt + 1)));
			}
			std::vector<size_t> order(m.Sections.size());
			for (size_t i = 0; i < order.size(); i++) order[i] = i;
			std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return m.Sections[a].Start < m.Sections[b].Start; });
			std::vector<Montage::Section> sorted;
			std::vector<std::string> sortedLinks;
			for (size_t i : order) { sorted.push_back(m.Sections[i]); sortedLinks.push_back(links[i]); }
			m.Sections = std::move(sorted);
			for (size_t i = 0; i < m.Sections.size(); i++) {
				const std::string& l = sortedLinks[i];
				m.Sections[i].Next = l == "\x01" ? (i + 1 < m.Sections.size() ? int(i) + 1 : -1) : m.Find(l);
			}
			const int first = settings.StartSection.empty() ? -1 : m.Find(settings.StartSection);
			if (first >= 0) m.Time = m.Sections[first].Start;
			m.Current = first >= 0 ? first : m.SectionAt(m.Time);
		}
		// One montage per slot: the new one takes over (the slot blends from what showed)
		for (auto& old : c.Montages) if (old.S.Slot == settings.Slot) old.ToRemove = true;
		c.Montages.erase(std::remove_if(c.Montages.begin(), c.Montages.end(), [](const Montage& o) { return o.ToRemove; }), c.Montages.end());
		c.Montages.push_back(m);
		return true;
	}
	void AnimGraphInstance::StopMontage(const std::string& slot, float blendOut) {
		for (auto& m : m_Ctx->Montages) {
			if (!slot.empty() && m.S.Slot != slot) continue;
			if (m.Stopping) continue;
			m.Stopping = true;
			m.StopFrom = m.Weight;
			m.StopElapsed = 0.0f;
			m.StopDuration = blendOut >= 0.0f ? blendOut : m.S.BlendOut;
			m_Events.push_back("MontageBlendingOut");
		}
	}
	bool AnimGraphInstance::IsMontagePlaying(const std::string& slot) const {
		for (const auto& m : m_Ctx->Montages) if ((slot.empty() || m.S.Slot == slot) && !m.ToRemove) return true;
		return false;
	}
	float AnimGraphInstance::MontagePosition(const std::string& slot) const {
		for (const auto& m : m_Ctx->Montages) if ((slot.empty() || m.S.Slot == slot) && !m.ToRemove) return m.Time;
		return -1.0f;
	}
	bool AnimGraphInstance::JumpToSection(const std::string& section, const std::string& slot) {
		bool any = false;
		for (auto& m : m_Ctx->Montages) {
			if ((!slot.empty() && m.S.Slot != slot) || m.ToRemove) continue;
			const int s = m.Find(section);
			if (s < 0) continue;
			m.Current = s;
			m.Time = m.Sections[s].Start;
			// Out of the blend out it started because its last section was ending (it blends back in)
			if (m.Stopping && m.Ending) { m.Stopping = false; m.Ending = false; }
			m_Events.push_back("Section:" + section);
			any = true;
		}
		return any;
	}
	bool AnimGraphInstance::SetNextSection(const std::string& section, const std::string& next, const std::string& slot) {
		bool any = false;
		for (auto& m : m_Ctx->Montages) {
			if ((!slot.empty() && m.S.Slot != slot) || m.ToRemove) continue;
			const int s = m.Find(section);
			if (s < 0) continue;
			const int n = next.empty() ? -1 : m.Find(next);
			if (!next.empty() && n < 0) continue;
			m.Sections[s].Next = n;
			any = true;
		}
		return any;
	}
	std::string AnimGraphInstance::CurrentSection(const std::string& slot) const {
		for (const auto& m : m_Ctx->Montages)
			if ((slot.empty() || m.S.Slot == slot) && !m.ToRemove && m.Current >= 0) return m.Sections[m.Current].Name;
		return {};
	}

	void AnimGraphInstance::UpdateMontages(float dt) {
		Context& c = *m_Ctx;
		for (auto& m : c.Montages) {
			const float d = m.SlotIndex >= 0 ? c.Source->Duration(m.SlotIndex) : 0.0f;
			if (d <= 0.0f) continue;    // the clip is not there yet (resolved next frame)
			float before = m.Time;
			m.Time += dt * m.S.Rate;
			float end = d;
			bool loop = m.S.Loop;
			if (m.Current >= 0) {
				// Sections: on to the linked one at the end of each (a few at most per frame)
				loop = false;
				for (int hops = 0; hops < 8 && m.S.Rate > 0.0f; hops++) {
					const float e = m.SectionEnd(m.Current, d);
					const int next = m.Sections[m.Current].Next;
					if (m.Time < e || next < 0) break;
					const float over = m.Time - e;
					m.Current = next;
					m.Time = m.Sections[next].Start + over;
					before = m.Sections[next].Start;
					m_Events.push_back("Section:" + m.Sections[next].Name);
				}
				if (m.Sections[m.Current].Next < 0) end = m.SectionEnd(m.Current, d);
				else end = d + 1e9f;   // linked on: it never reaches an end by itself
			}
			if (loop) m.Time = std::fmod(std::max(m.Time, 0.0f), d);
			else m.Time = std::clamp(m.Time, 0.0f, std::min(end, d));
			if (!m.Stopping) {
				m.Weight = m.S.BlendIn > 0.0f ? std::min(1.0f, m.Weight + dt / m.S.BlendIn) : 1.0f;
				// One-shots blend out at their end (of the last section)
				if (!loop && end <= d && m.Time >= end - std::max(m.S.BlendOut, 0.0f) - 1e-5f) {
					m.Stopping = true;
					m.StopFrom = m.Weight;
					m.StopElapsed = 0.0f;
					m.StopDuration = std::max(0.0f, std::min(m.S.BlendOut, end - before));
					m.Ending = true;
					m_Events.push_back("MontageBlendingOut");
				}
			}
			if (m.Stopping) {
				m.StopElapsed += dt;
				m.Weight = m.StopDuration > 0.0f ? m.StopFrom * std::max(0.0f, 1.0f - m.StopElapsed / m.StopDuration) : 0.0f;
				if (m.Weight <= 0.0f) { m.ToRemove = true; m_Events.push_back("MontageEnded"); }
			}
			// Root motion of the montage, by its weight
			if (c.RootMotion && c.RootNode >= 0 && m.Weight > 0.0f) {
				NodeTRS a, b;
				if (c.Source->SampleNode(m.SlotIndex, before, false, c.RootNode, a) && c.Source->SampleNode(m.SlotIndex, m.Time, false, c.RootNode, b) && m.Time >= before) {
					const float w = Smooth(m.Weight);
					c.RootDelta = c.RootDelta * (1.0f - w) + (b.Translation - a.Translation) * w;
				}
			}
		}
		c.Montages.erase(std::remove_if(c.Montages.begin(), c.Montages.end(), [](const Montage& m) { return m.ToRemove; }), c.Montages.end());
	}

	void AnimGraphInstance::ResolveSyncGroups(float dt) {
		Context& c = *m_Ctx;
		for (auto it = c.Groups.begin(); it != c.Groups.end();) {
			SyncGroup& g = it->second;
			if (g.Members.empty()) { it = c.Groups.erase(it); continue; }
			// The leader (highest weight) sets the pace; followers match its normalized time
			const SyncMember* leader = &g.Members[0];
			for (const auto& m : g.Members) if (m.Weight > leader->Weight) leader = &m;
			PlayerBase* lp = leader->Player;
			if (!g.Valid) { g.Phase = lp->Phase; g.Valid = true; }
			const float len = lp->Length(c);
			if (len > 0.0f) g.Phase += dt * lp->RateNow(c) / len;
			for (const auto& m : g.Members) {
				const float before = m.Player->Phase;
				m.Player->Phase = m.Player->Loop ? g.Phase : std::clamp(g.Phase, 0.0f, 1.0f);
				m.Player->Advanced(c, m.Weight, m.Active, m.Player->Fresh ? m.Player->Phase : before);
			}
			g.Members.clear();
			++it;
		}
	}

	void AnimGraphInstance::SetRootMotion(RootMotionMode mode, const std::string& bone, bool rotation) {
		if (bone != m_RootBone) m_Ctx->RootNode = -1;
		m_RootMode = mode;
		m_RootBone = bone;
		m_RootRotation = rotation;
		m_Ctx->RootMotion = mode != RootMotionMode::Off;
	}

	// ---- running

	void AnimGraphInstance::Update(float dt, const MotionSource& source) {
		m_Events.clear();
		Context& c = *m_Ctx;
		if (!c.Root) return;
		c.Source = &source;
		c.Dt = dt;
		c.Time += dt;
		c.ModelToWorld = m_ModelToWorld;
		c.Raycast = &m_Raycast;
		c.Seed = uint32_t(reinterpret_cast<uintptr_t>(this) >> 4) * 2654435761u + 1u;
		c.Frame++;
		m_NodeWeights.clear();
		c.CurveAccum.clear();
		c.RootDelta = glm::vec3(0.0f);
		c.RootRot = glm::quat(1, 0, 0, 0);
		UpdateMontages(dt);
		c.Root->Update(c, { dt, 1.0f, true });
		ResolveSyncGroups(dt);
		m_Curves.clear();
		for (const auto& [name, acc] : c.CurveAccum) if (acc.y > 0.0f) m_Curves[name] = acc.x / acc.y;
	}

	void AnimGraphInstance::Evaluate(const Skeleton& skeleton, const MotionSource& source, std::vector<NodeTRS>& out) {
		Context& c = *m_Ctx;
		c.Skel = &skeleton;
		c.Source = &source;
		c.ModelToWorld = m_ModelToWorld;
		c.Raycast = &m_Raycast;
		source.BindPose(c.Bind);
		c.EvalFrame++;
		if (!c.Root) { out = c.Bind; return; }
		c.Root->Evaluate(c, out);
		if (out.size() != skeleton.Nodes.size()) out = c.Bind;

		m_RootDeltaModel = glm::vec3(0.0f);
		m_RootYaw = 0.0f;
		if (m_RootMode == RootMotionMode::Off) return;
		// The root bone: the named one, or the first bone (the hips of most rigs)
		if (c.RootNode < 0) {
			if (!m_RootBone.empty()) { auto it = skeleton.NodeIndexByName.find(m_RootBone); c.RootNode = it != skeleton.NodeIndexByName.end() ? it->second : -1; }
			else for (size_t n = 0; n < skeleton.Nodes.size(); n++) if (skeleton.Nodes[n].BoneIndex >= 0) { c.RootNode = int(n); break; }
			if (c.RootNode < 0) return;
		}
		const int r = c.RootNode;
		std::vector<glm::mat4> M;
		ModelMatrices(skeleton, c.Bind, M);
		const glm::mat4 parent = ParentModel(skeleton, M, r);
		const glm::mat3 toModel(parent);
		// Up of the model (Y) in the root's parent space: that part of the motion stays on the bone
		const glm::vec3 up = glm::normalize(glm::inverse(toModel) * glm::vec3(0, 1, 0));
		auto horizontal = [&](const glm::vec3& v) { return v - up * glm::dot(v, up); };
		m_RootDeltaModel = toModel * horizontal(c.RootDelta);
		out[r].Translation = horizontal(c.Bind[r].Translation) + up * glm::dot(out[r].Translation, up);
		if (m_RootRotation) {
			// Yaw: the twist of the clip's rotation about the up axis moves the character instead
			auto twist = [&](const glm::quat& q) {
				const glm::vec3 v(q.x, q.y, q.z);
				const glm::vec3 p = up * glm::dot(v, up);
				glm::quat t(q.w, p.x, p.y, p.z);
				const float l = glm::length(glm::vec4(t.w, t.x, t.y, t.z));
				return l > 1e-6f ? glm::quat(t.w / l, t.x / l, t.y / l, t.z / l) : glm::quat(1, 0, 0, 0);
			};
			const glm::quat dq = twist(c.RootRot);
			m_RootYaw = 2.0f * std::atan2(glm::dot(glm::vec3(dq.x, dq.y, dq.z), up), dq.w);
			const glm::quat rel = glm::inverse(c.Bind[r].Rotation) * out[r].Rotation;
			out[r].Rotation = glm::normalize(out[r].Rotation * glm::inverse(twist(rel)));
		}
	}

	// ---- state

	std::vector<AnimGraphInstance::MachineInfo> AnimGraphInstance::Machines() const {
		std::vector<MachineInfo> out;
		for (const StateMachineNode* sm : m_Ctx->Machines) {
			MachineInfo i;
			i.Name = sm->Name;
			i.Node = sm->Id;
			if (sm->Current >= 0) {
				const auto& s = sm->States[sm->Current];
				i.State = s.Name;
				i.StateNode = s.Node;
				i.StateTime = s.Seconds;
				i.Normalized = s.Report.Weight >= 0.0f ? s.Report.Phase : 0.0f;
			}
			i.InTransition = sm->Running >= 0;
			if (sm->Running >= 0) i.TransitionNode = sm->Transitions[sm->Running].Node;
			out.push_back(i);
		}
		return out;
	}

	const std::string& AnimGraphInstance::CurrentStateName(int machine) const {
		static const std::string none;
		const auto& ms = m_Ctx->Machines;
		if (machine < 0 || machine >= int(ms.size()) || ms[machine]->Current < 0) return none;
		return ms[machine]->States[ms[machine]->Current].Name;
	}
	const std::string& AnimGraphInstance::CurrentStateName(const std::string& machine) const {
		static const std::string none;
		for (size_t i = 0; i < m_Ctx->Machines.size(); i++) if (m_Ctx->Machines[i]->Name == machine) return CurrentStateName(int(i));
		return none;
	}
	bool AnimGraphInstance::InTransition(int machine) const {
		const auto& ms = m_Ctx->Machines;
		return machine >= 0 && machine < int(ms.size()) && ms[machine]->Running >= 0;
	}
	float AnimGraphInstance::StateTime(int machine) const {
		const auto& ms = m_Ctx->Machines;
		if (machine < 0 || machine >= int(ms.size()) || ms[machine]->Current < 0) return 0.0f;
		return ms[machine]->States[ms[machine]->Current].Seconds;
	}
	float AnimGraphInstance::GetCurve(const std::string& name) const {
		auto it = m_Curves.find(name);
		return it != m_Curves.end() ? it->second : 0.0f;
	}
	float AnimGraphInstance::NodeWeight(ID node) const {
		auto it = m_NodeWeights.find(node);
		return it != m_NodeWeights.end() ? it->second : 0.0f;
	}
}
