#include "stpch.h"
#include "Hair.h"
#include "HairWeave.h"
#include "Parts/Pieces.h"
#include "Scan.h"

#include <algorithm>
#include <cmath>

namespace Lunex::Nature {

	namespace {
		constexpr size_t kMostTriangles = 4'000'000;
		enum Question : uint32_t { Triangle = 5000, InU, InV, Long, Tilt, Heading, Moment, Look, Phase, Out, Kind_, Kept };

		// Where a hair comes out of the skin
		struct Root {
			glm::vec3 Position{ 0.0f }, Normal{ 0, 1, 0 };
			float Length = 1.0f, Hold = 1.0f;  // of its groups
			uint32_t Corner[3]{};
			glm::vec3 Share{ 1, 0, 0 };
			uint64_t Key = 0;
		};

		// The combing of a style, if it has one
		struct Combed {
			std::shared_ptr<const HairGroom> Of;
			Nearest Guides;
			explicit Combed(const HairStyle& style) {
				if (!style.Groom || style.Groom->Guides.empty()) return;
				Of = style.Groom;
				std::vector<glm::vec3> places, normals;
				for (const HairGuide& guide : Of->Guides) { places.push_back(guide.Root); normals.push_back(guide.Normal); }
				Guides = Nearest(std::move(places), std::move(normals));
			}
			explicit operator bool() const { return Of != nullptr; }
			HairGuide At(const Root& root) const { return Blend(*Of, Guides, root.Position, root.Normal); }
			// Is there a guide near enough for hair to grow here? `more`: of a place that size
			bool Near(const glm::vec3& p, float more = 0.0f) const { return !Of || Of->Reach <= 0.0f || Guides.Closest(p, Of->Reach + more) >= 0; }
		};

		std::vector<Root> Roots(const HairStyle& style, const HairSkin& skin) {
			const auto density = [&](uint32_t v) { return v < skin.Density.size() ? glm::clamp(skin.Density[v], 0.0f, 1.0f) : 1.0f; };
			const auto length = [&](uint32_t v) { return v < skin.Length.size() ? glm::clamp(skin.Length[v], 0.0f, 1.0f) : 1.0f; };
			const auto hold = [&](uint32_t v) { return v < skin.Hold.size() ? glm::clamp(skin.Hold[v], 0.0f, 1.0f) : 1.0f; };
			const Combed combed(style);
			const bool bound = combed && combed.Of->Reach > 0.0f;
			std::vector<std::pair<double, size_t>> area;   // up to here, first index
			double sum = 0.0;
			for (size_t i = 0; i + 2 < skin.Indices.size(); i += 3) {
				const uint32_t *of = &skin.Indices[i];
				const float size = glm::length(glm::cross(skin.Positions[of[1]] - skin.Positions[of[0]], skin.Positions[of[2]] - skin.Positions[of[0]]));
				const float most = std::max({ density(of[0]), density(of[1]), density(of[2]) });
				if (!(size > 1e-14f) || most <= 0.0f) continue;
				if (bound) {
					const glm::vec3 middle = (skin.Positions[of[0]] + skin.Positions[of[1]] + skin.Positions[of[2]]) / 3.0f;
					if (!combed.Near(middle, std::max({ glm::distance(middle, skin.Positions[of[0]]), glm::distance(middle, skin.Positions[of[1]]), glm::distance(middle, skin.Positions[of[2]]) }))) continue;
				}
				sum += static_cast<double>(size) * most;
				area.push_back({ sum, i });
			}
			std::vector<Root> roots;
			if (area.empty()) return roots;
			roots.reserve(static_cast<size_t>(std::max(style.Count, 0)));
			for (int k = 0; k < style.Count; k++) {
				Root root;
				root.Key = Mix(Mix(static_cast<uint64_t>(static_cast<uint32_t>(style.Seed)), 0x4A17), static_cast<uint64_t>(k));
				const double at = (k + static_cast<double>(Chance(root.Key, Triangle))) / style.Count * sum;
				const auto found = std::lower_bound(area.begin(), area.end(), std::make_pair(at, size_t(0)));
				const uint32_t* of = &skin.Indices[(found == area.end() ? area.back() : *found).second];
				// Inside the triangle, more where there is more of the group
				const float most = std::max({ density(of[0]), density(of[1]), density(of[2]) });
				bool grows = !bound;
				for (uint32_t tries = 0; tries < (bound ? 24u : 8u); tries++) {
					float u = Chance(root.Key, InU + tries * 37u), v = Chance(root.Key, InV + tries * 37u);
					if (u + v > 1.0f) { u = 1.0f - u; v = 1.0f - v; }
					root.Share = { 1.0f - u - v, u, v };
					if (bound && !combed.Near(skin.Positions[of[0]] * root.Share.x + skin.Positions[of[1]] * u + skin.Positions[of[2]] * v)) continue;
					grows = true;
					if (Chance(root.Key, Kept + tries * 37u) * most <= density(of[0]) * root.Share.x + density(of[1]) * u + density(of[2]) * v) break;
				}
				if (!grows) continue;
				root.Position = root.Normal = glm::vec3(0.0f);
				root.Length = root.Hold = 0.0f;
				for (int c = 0; c < 3; c++) {
					root.Corner[c] = of[c];
					root.Position += skin.Positions[of[c]] * root.Share[c];
					root.Normal += skin.Normals[of[c]] * root.Share[c];
					root.Length += length(of[c]) * root.Share[c];
					root.Hold += hold(of[c]) * root.Share[c];
				}
				root.Normal = Unit(root.Normal, Unit(glm::cross(skin.Positions[of[1]] - skin.Positions[of[0]], skin.Positions[of[2]] - skin.Positions[of[0]])));
				if (root.Length > 0.01f) roots.push_back(root);
			}
			return roots;
		}

		// Which way it starts, combed
		glm::vec3 Direction(const HairStyle& style, const Root& root) {
			const glm::vec3 side = Turned(Across(root.Normal), root.Normal, Chance(root.Key, Heading) * kTau);
			const float tilt = glm::radians(style.Spread) * Chance(root.Key, Tilt);
			glm::vec3 way = root.Normal * std::cos(tilt) + side * std::sin(tilt);
			if (glm::dot(style.Comb, style.Comb) > 1e-8f) {
				// Along the skin, not into it
				const glm::vec3 along = style.Comb - root.Normal * std::min(glm::dot(style.Comb, root.Normal), 0.0f);
				way = Unit(way + along * 2.0f, way);
			}
			return way;
		}

		struct Line {
			std::vector<glm::vec3> Points;
			// Of what is tied or in a lock: the way out of it at each point, and how far along its strand (below 0: on the skin)
			std::vector<glm::vec3> Outs;
			std::vector<float> Along;
			int Strand = -1;                   // of the rig. -1: the nearest ones; -2: the skin
			glm::vec3 Out(int i, const glm::vec3& normal) const { return Outs.empty() ? normal : Outs[i]; }
		};

		Line Grown(const HairStyle& style, const Root& root, float length, int segments, const HairGuide* guide = nullptr) {
			Line line;
			line.Points.reserve(segments + 1);
			glm::vec3 p = root.Position, d = Direction(style, root);
			const float step = length / segments;
			const uint32_t chance = static_cast<uint32_t>(root.Key);
			// (combed: along the guide, each one a little on its own)
			glm::vec3 apart(0.0f);
			if (guide) apart = Turned(Across(guide->Ways[0]), guide->Ways[0], Chance(root.Key, Heading) * kTau) * std::sin(glm::radians(style.Spread) * Chance(root.Key, Tilt)) * 0.5f;
			for (int i = 0; i <= segments; i++) {
				line.Points.push_back(p);
				const float t = static_cast<float>(i + 1) / segments;
				if (!guide) d += glm::vec3(0, -1, 0) * (style.Gravity * 1.6f * t / segments * 2.0f);
				if (style.Frizz > 0.0f) {
					const float at = t * 4.0f;
					(guide ? apart : d) += glm::vec3(Noise({ at, 0.5f, 0.0f }, chance), Noise({ at, 7.5f, 0.0f }, chance), Noise({ at, 13.5f, 0.0f }, chance)) * (style.Frizz * 2.5f / std::sqrt(static_cast<float>(segments)));
				}
				if (guide) {
					const float at = std::clamp((i + 0.5f) / segments * kGuideSteps - 0.5f, 0.0f, kGuideSteps - 1.0f);
					const int k = std::min(static_cast<int>(at), kGuideSteps - 2);
					d = glm::mix(guide->Ways[k], guide->Ways[k + 1], at - k) + apart;
				}
				d = Unit(d);
				// (it lies on the skin: it does not go through it at once)
				if (const float in = glm::dot(d, root.Normal); in < 0.0f && (!guide || i == 0) && glm::dot(p - root.Position, root.Normal) < length * 0.05f) d = Unit(d - root.Normal * in * 0.95f, d);
				p += d * step;
			}
			if (style.Curl > 0.0f) {
				const float turn = Chance(root.Key, Phase) * kTau;
				std::vector<glm::vec3> curled = line.Points;
				glm::vec3 side = Across(Unit(line.Points[1] - line.Points[0]));
				for (int i = 1; i <= segments; i++) {
					const glm::vec3 along = Unit(line.Points[i] - line.Points[i - 1]);
					side = Unit(side - along * glm::dot(side, along), Across(along));
					const float t = static_cast<float>(i) / segments, a = turn + t * style.CurlTurns * kTau;
					curled[i] += (side * std::cos(a) + glm::cross(along, side) * std::sin(a)) * (style.Curl * length * Smooth(0.0f, 0.35f, t));
				}
				line.Points = std::move(curled);
			}
			return line;
		}

		// The way out of the hair at each of its points, for its light: that of the skin, turning as it bends. What falls from the
		// top of a head looks outwards and not up; what stands straight keeps that of the skin, as fur does
		void Outwards(Line& line, const glm::vec3& normal) {
			const size_t points = line.Points.size();
			const glm::vec3 begin = Unit(line.Points[1] - line.Points[0], normal);
			glm::vec3 out = normal;
			line.Outs.reserve(points);
			for (size_t i = 0; i < points; i++) {
				const glm::vec3 along = Unit(line.Points[std::min(i + 1, points - 1)] - line.Points[i ? i - 1 : 0], begin);
				out = Unit(out - along * (glm::dot(out, along) * glm::clamp((1.0f - glm::dot(along, begin)) * 3.0f, 0.0f, 1.0f)), out);
				line.Outs.push_back(out);
			}
		}

		// One hair of a clump: as the first one, apart at the root and closer at the tip
		void Follow(const HairStyle& style, Line& line, const Root& root, const glm::vec3& apart, float longer) {
			const int segments = static_cast<int>(line.Points.size()) - 1;
			for (int i = 0; i <= segments; i++) {
				const float t = static_cast<float>(i) / segments;
				line.Points[i] = root.Position + (line.Points[i] - root.Position) * longer + apart * (1.0f - style.Clump * t * (2.0f - t));
			}
		}

		// The bones of a point of the skin: the largest of its three corners
		void BonesAt(const HairSkin& skin, const Root& root, std::array<glm::ivec4, 2>& ids, std::array<glm::vec4, 2>& weights) {
			std::array<std::pair<int, float>, 24> all;
			int many = 0;
			for (int c = 0; c < 3; c++) for (int k = 0; k < 8; k++) {
				const float weight = skin.Weights[root.Corner[c]][k / 4][k % 4] * root.Share[c];
				if (weight <= 0.0f) continue;
				const int bone = skin.Bones[root.Corner[c]][k / 4][k % 4];
				const auto same = std::find_if(all.begin(), all.begin() + many, [&](const auto& one) { return one.first == bone; });
				if (same != all.begin() + many) same->second += weight;
				else all[many++] = { bone, weight };
			}
			std::sort(all.begin(), all.begin() + many, [](const auto& a, const auto& b) { return a.second > b.second; });
			if (many == 0) all[many++] = { 0, 1.0f };   // (a part that no bone moves)
			many = std::min(many, 8);
			float sum = 0.0f;
			for (int k = 0; k < many; k++) sum += all[k].second;
			ids = { glm::ivec4(0), glm::ivec4(0) };
			weights = { glm::vec4(0.0f), glm::vec4(0.0f) };
			for (int k = 0; k < many; k++) { ids[k / 4][k % 4] = all[k].first; weights[k / 4][k % 4] = all[k].second / sum; }
		}

		struct Maker {
			const HairStyle& Style;
			const HairSkin& Skin;
			HairGrowth& Out;
			bool Boned;
			Nearest Strands;                   // of the rig, but those of what is tied
			std::vector<glm::vec3> Bases;      // of the last ribbon: what it takes the light as, by vertex

			// `length`: of a hair whose vertices say in UV1 how far along it they are. 0: how far they are from the root
			void Tie(size_t surface, const Root& root, float length = 0.0f, const Line* line = nullptr) {
				if (Out.Rig) { Hang(surface, root, length, line); return; }
				if (!Boned) return;
				std::array<glm::ivec4, 2> ids;
				std::array<glm::vec4, 2> weights;
				BonesAt(Skin, root, ids, weights);
				const size_t many = Out.Made.Surfaces[surface].Vertices.size();
				Out.Bones[surface].resize(many, ids);
				Out.Weights[surface].resize(many, weights);
			}

			// What was added goes with the bones of the skin at its root, and with the nearest strands from there on
			void Hang(size_t surface, const Root& root, float length, const Line* line) {
				const std::vector<Vertex>& vertices = Out.Made.Surfaces[surface].Vertices;
				auto& bones = Out.Bones[surface];
				auto& weights = Out.Weights[surface];
				if (bones.size() == vertices.size()) return;
				const HairRig& rig = *Out.Rig;
				std::array<glm::ivec4, 2> skinBones{};
				std::array<glm::vec4, 2> skinWeights{ glm::vec4(1, 0, 0, 0), glm::vec4(0.0f) };
				if (Boned) BonesAt(Skin, root, skinBones, skinWeights);
				const float two = std::max(skinWeights[0].x + skinWeights[0].y, 1e-6f);
				uint32_t ids[3];
				float shares[3];
				const int alone = line ? line->Strand : -1;
				int many = alone == -1 ? Strands.Find(root.Position, root.Normal, 3, ids, shares) : 0;
				if (alone >= 0) { many = 1; ids[0] = static_cast<uint32_t>(alone); shares[0] = 1.0f; }
				if (!many) {   // (nothing of it moves)
					bones.resize(vertices.size(), skinBones);
					weights.resize(vertices.size(), skinWeights);
					return;
				}
				float part[3];
				for (int k = 0; k < many; k++) {
					const glm::vec3* points = &rig.Points[ids[k] * static_cast<size_t>(rig.Joints + 1)];
					part[k] = std::max(glm::distance(points[0], points[1]), 1e-9f);
				}
				for (size_t v = bones.size(); v < vertices.size(); v++) {
					float along = length > 0.0f ? vertices[v].TexCoords1.y * length : glm::distance(vertices[v].Position, root.Position);
					if (line && !line->Along.empty()) {
						const float at = glm::clamp(vertices[v].TexCoords1.y, 0.0f, 1.0f) * (line->Along.size() - 1);
						const size_t low = std::min(static_cast<size_t>(at), line->Along.size() - 2);
						along = std::max(glm::mix(line->Along[low], line->Along[low + 1], at - low), 0.0f);
					}
					int id[8] = { skinBones[0].x, skinBones[0].y };
					float weight[8] = {}, held = 0.0f;
					for (int k = 0; k < many; k++) {
						// Between two points of the strand. The first one is of the skin
						const float at = std::min(along / part[k], static_cast<float>(rig.Joints));
						const int low = std::min(static_cast<int>(at), rig.Joints - 1);
						const int first = Skin.Palette + static_cast<int>(ids[k]) * rig.Joints;
						if (low == 0) held += shares[k] * (1.0f - at);
						id[2 + k * 2] = first + std::max(low - 1, 0); id[3 + k * 2] = first + low;
						weight[2 + k * 2] = low == 0 ? 0.0f : shares[k] * (1.0f - (at - low));
						weight[3 + k * 2] = shares[k] * (at - low);
					}
					weight[0] = held * skinWeights[0].x / two; weight[1] = held * skinWeights[0].y / two;
					bones.push_back({ glm::ivec4(id[0], id[1], id[2], id[3]), glm::ivec4(id[4], id[5], id[6], id[7]) });
					weights.push_back({ glm::vec4(weight[0], weight[1], weight[2], weight[3]), glm::vec4(weight[4], weight[5], weight[6], weight[7]) });
				}
			}

			// What was added from `vertex` and `index` on gets the light of the skin on both of its sides: a sheet for each
			// (whoever draws it turns the normal of what is seen from behind, and that one would look into the skin)
			void BothSides(size_t vertex, std::vector<uint32_t>& indices, size_t index, const Root& root, float apart) {
				Surface& s = Out.Made.Surfaces[0];
				for (size_t i = index; i + 2 < indices.size(); i += 3) {
					const Vertex& a = s.Vertices[indices[i]];
					const glm::vec3 out = glm::cross(s.Vertices[indices[i + 1]].Position - a.Position, s.Vertices[indices[i + 2]].Position - a.Position);
					if (glm::dot(out, a.Normal) < 0.0f) std::swap(indices[i + 1], indices[i + 2]);
				}
				if (Style.Soft <= 0.0f) return;
				const size_t vertices = s.Vertices.size() - vertex, end = indices.size();
				for (size_t i = 0; i < vertices; i++) {
					Vertex back = s.Vertices[vertex + i];
					const glm::vec3 base = Bases[i];
					const glm::vec3 n = back.Normal, face = Unit(n - base * glm::dot(n, base), n);
					back.Normal = Unit(glm::mix(-face, base, Style.Soft), base);
					back.Position -= n * apart;
					back.Tangent = Unit(back.Tangent - back.Normal * glm::dot(back.Tangent, back.Normal), Across(back.Normal));
					back.Bitangent = glm::cross(back.Normal, back.Tangent);
					s.Vertices.push_back(back);
				}
				for (size_t i = index; i < end; i += 3) {
					const uint32_t a = indices[i], b = indices[i + 1], c = indices[i + 2], more = static_cast<uint32_t>(vertices);
					indices.insert(indices.end(), { a + more, c + more, b + more });
				}
			}

			// A strip along the line, its face away from the skin. `cut`: the picture on it
			void Ribbon(const Line& line, const Root& root, float width, const Cut* cut, std::vector<uint32_t>& indices, float length) {
				Surface& s = Out.Made.Surfaces[0];
				const int rows = static_cast<int>(line.Points.size()) - 1;
				const float number = Chance(root.Key, Look), moment = Chance(root.Key, Moment);
				const uint32_t first = static_cast<uint32_t>(s.Vertices.size());
				glm::vec3 across(0.0f);
				Bases.clear();
				for (int i = 0; i <= rows; i++) {
					const glm::vec3 base = line.Out(i, root.Normal);
					const float t = static_cast<float>(i) / rows;
					const glm::vec3 along = Unit(line.Points[std::min(i + 1, rows)] - line.Points[std::max(i - 1, 0)], root.Normal);
					if (i == 0) {
						// (what stands up faces any way)
						const glm::vec3 lying = glm::cross(along, root.Normal);
						across = Unit(lying + Turned(Across(along), along, Chance(root.Key, Heading) * kTau) * 0.35f, Across(along));
					}
					across = Unit(across - along * glm::dot(across, along), Across(along));
					glm::vec3 face = glm::cross(across, along);
					if (glm::dot(face, base) < 0.0f) face = -face;
					const glm::vec3 normal = Unit(glm::mix(face, base, Style.Soft), face);
					const float half = cut ? width : width * 0.5f * (1.0f - Style.Taper * t * t);
					for (int e = 0; e < 2; e++) {
						Bases.push_back(base);
						const float x = cut ? (e ? cut->Right : cut->Left) : (e ? 0.5f : -0.5f);
						const glm::vec2 uv = cut ? glm::vec2(cut->Map.x + cut->Map.y * x, cut->Map.z + cut->Map.w * t) : glm::vec2(x + 0.5f, t);
						AddVertex(s, line.Points[i] + across * (cut ? x * half : x * 2.0f * half), normal, uv, { number, t },
							{ Style.Sway * length * t * t, moment, Style.Sway * length * 0.05f * t * t, glm::mix(0.45f, 1.0f, std::sqrt(t)) });
						Vertex& v = s.Vertices.back();
						v.Tangent = Unit(across - normal * glm::dot(across, normal), Across(normal));
						v.Bitangent = glm::cross(normal, v.Tangent);
					}
				}
				for (int i = 0; i < rows; i++) {
					const uint32_t a = first + i * 2;
					indices.insert(indices.end(), { a, a + 1, a + 2, a + 1, a + 3, a + 2 });
				}
			}

			// A leaf with its outline, laid along the line
			void Outlined(const Line& line, const Root& root, float width, const Cut& cut, int level, std::vector<uint32_t>& indices, float length) {
				Surface& s = Out.Made.Surfaces[0];
				const Cut::Level& of = cut.Levels[std::min<size_t>(level, cut.Levels.size() - 1)];
				const int rows = static_cast<int>(line.Points.size()) - 1;
				const float number = Chance(root.Key, Look), moment = Chance(root.Key, Moment);
				const uint32_t first = static_cast<uint32_t>(s.Vertices.size());
				const glm::vec3 begin = Unit(line.Points[1] - line.Points[0], root.Normal);
				const glm::vec3 lying = Unit(glm::cross(begin, root.Normal) + Turned(Across(begin), begin, Chance(root.Key, Heading) * kTau) * 0.35f, Across(begin));
				Bases.clear();
				for (const glm::vec4& p : of.Points) {
					const float t = glm::clamp(p.y, 0.0f, 1.0f), at = t * rows;
					const int i = std::min(static_cast<int>(at), rows - 1);
					const glm::vec3 base = line.Out(i, root.Normal);
					Bases.push_back(base);
					const glm::vec3 along = Unit(line.Points[i + 1] - line.Points[i], begin), across = Unit(lying - along * glm::dot(lying, along), Across(along));
					glm::vec3 face = glm::cross(across, along);
					if (glm::dot(face, base) < 0.0f) face = -face;
					const glm::vec3 normal = Unit(glm::mix(face, base, Style.Soft), face);
					AddVertex(s, glm::mix(line.Points[i], line.Points[i + 1], at - i) + across * (p.x * width), normal, { p.z, p.w }, { number, t },
						{ Style.Sway * length * t * t, moment, Style.Sway * length * 0.05f * t * t, glm::mix(0.45f, 1.0f, std::sqrt(t)) });
					Vertex& v = s.Vertices.back();
					v.Tangent = Unit(across - normal * glm::dot(across, normal), Across(normal));
					v.Bitangent = glm::cross(normal, v.Tangent);
				}
				for (const uint32_t i : of.Indices) indices.push_back(first + i);
			}
		};

		std::vector<Root> Apart(const std::vector<Root>& roots, size_t many);

		// What is tied and the locks of a style, ready for each hair to take its place in them
		struct Gathered {
			struct Lock { Root Middle; Rail Along; };
			const HairStyle& Style;
			const HairSkin& Skin_;
			std::vector<Rail> Tails;
			std::vector<Lock> Locks;
			Nearest Middles, Around;           // of the locks; and all over the skin, for hair to lie on
			Woven Lock_;

			Gathered(const HairStyle& style, const HairSkin& skin, const Combed& combed) : Style(style), Skin_(skin) {
				if (combed && !combed.Of->Ties.empty()) {
					for (const HairTie& tie : combed.Of->Ties) Tails.push_back(TailOf(tie));
					HairStyle all;
					all.Count = 6000;
					HairSkin whole;
					whole.Positions = skin.Positions; whole.Normals = skin.Normals; whole.Indices = skin.Indices;
					std::vector<glm::vec3> places, normals;
					for (const Root& root : Roots(all, whole)) { places.push_back(root.Position); normals.push_back(root.Normal); }
					Around = Nearest(std::move(places), std::move(normals));
				}
				if (style.Locks <= 0) return;
				Lock_ = { style.LockIs, style.LockWidth, 0.5f, style.LockTip, style.LockTurns, style.LockFuzz, 0.8f };
				HairStyle many = style;
				many.Count = std::min(style.Locks, 1000) * 12;
				std::vector<Root> roots = Roots(many, skin);
				if (combed) std::erase_if(roots, [&](const Root& root) { return combed.At(root).Tie != 0; });
				std::vector<glm::vec3> places, normals;
				many.Frizz *= 0.3f; many.Spread *= 0.3f;
				for (const Root& root : Apart(roots, static_cast<size_t>(std::min(style.Locks, 1000)))) {
					HairGuide guide;
					if (combed) guide = combed.At(root);
					const float length = style.Length * root.Length * (combed ? guide.Length : 1.0f) * std::max(0.05f, 1.0f + Either(root.Key, Long) * style.LengthVary);
					Locks.push_back({ root, Rail(Grown(many, root, length, 24, combed ? &guide : nullptr).Points) });
					places.push_back(root.Position); normals.push_back(root.Normal);
				}
				Middles = Nearest(std::move(places), std::move(normals));
			}

			// A hair of a lock: from its own root into it
			bool Locked(Line& line, const Root& root, uint64_t key, int segments, const HairRig* rig, const Nearest& strands) const {
				uint32_t id;
				float share;
				if (Locks.empty() || !Middles.Find(root.Position, root.Normal, 1, &id, &share)) return false;
				const Lock& lock = Locks[id];
				const int rows = std::min(std::max(segments, StepsOf(Lock_)), 96);
				const float length = lock.Along.Length() * (1.0f - 0.12f * Chance(key, Long));
				const glm::vec3 apart = root.Position - lock.Middle.Position;
				line.Points.clear();
				for (int i = 0; i <= rows; i++) {
					const float t = static_cast<float>(i) / rows, in = Smooth(0.0f, 0.14f, t);
					const Rail::Point at = lock.Along.At(t * length);
					const glm::vec2 place = WovenAt(Lock_, key, t);
					const glm::vec3 off = at.Side * place.x + at.Up * place.y;
					line.Points.push_back(at.At + glm::mix(apart, off, in));
					line.Outs.push_back(Unit(glm::mix(root.Normal, Unit(off, root.Normal), in), root.Normal));
					line.Along.push_back(t * length);
				}
				line.Strand = -2;
				if (rig && strands.Find(lock.Middle.Position, lock.Middle.Normal, 1, &id, &share)) line.Strand = static_cast<int>(id);
				return true;
			}

			// A hair of what is tied: over the skin to where it is, and with the others from there on
			void Tied(Line& line, const Combed& combed, const Root& root, const glm::vec3& apart, uint64_t key, int which, int times, int strand) const {
				const HairTie& tie = combed.Of->Ties[which];
				const Rail& tail = Tails[which];
				const int skin = std::max(10 / times, 4), rows = std::min(std::max(StepsOf({ tie.Is, tie.Width, tie.Belly, tie.Tip, tie.Turns }), 12), 96) / std::min(times, 2);
				const Woven of{ tie.Is == Weave::Bun ? Weave::Loose : tie.Is, tie.Width * (tie.Is == Weave::Bun ? 0.42f : 1.0f), tie.Belly, tie.Tip, tie.Turns, tie.Fuzz };
				const glm::vec2 first = WovenAt(of, key, 0.0f);
				const Rail::Point begin = tail.Points.front();
				const glm::vec3 tied = begin.At + begin.Side * first.x + begin.Up * first.y;
				const float lift = Skin_.Meter * (0.002f + 0.007f * Chance(key, Out));
				line.Points.clear();
				glm::vec3 p = root.Position + apart, normal = root.Normal;
				float far_ = 0.0f;
				for (int i = 0; i < skin; i++) {
					line.Points.push_back(p);
					line.Outs.push_back(normal);
					glm::vec3 step = (tied - p) / static_cast<float>(skin - i);
					if (i < skin * 3 / 4) {
						const float size = glm::length(step);
						step = Unit(step - normal * std::min(glm::dot(step, normal), 0.0f), step) * size;
						p += step;
						if (const int on = Around.Closest(p, std::max(Around.Cell() * 3.0f, size * 2.0f)); on >= 0) {
							normal = Around.Normals()[on];
							const float out = glm::dot(p - Around.Places()[on], normal);
							if (out < lift) p += normal * (lift - out);
						}
					}
					else p += step;
				}
				far_ = tail.Length() * (1.0f - Style.LengthVary * 0.5f * Chance(key, Long));
				for (int i = 0; i <= rows; i++) {
					const float t = static_cast<float>(i) / rows;
					const Rail::Point at = tail.At(t * far_);
					const glm::vec2 place = WovenAt(of, key, t);
					const glm::vec3 off = at.Side * place.x + at.Up * place.y;
					line.Points.push_back(at.At + off);
					line.Outs.push_back(Unit(off, normal));
				}
				line.Strand = strand >= 0 ? strand : -2;
				for (int i = -skin; i <= rows; i++) line.Along.push_back(i < 0 ? 0.0f : static_cast<float>(i) / rows * far_);
			}
		};

		// Strands and cards. From far there are fewer of them, each one wider
		void Hairs(Maker& maker, const std::vector<Root>& roots, const std::function<bool()>& stop) {
			const HairStyle& style = maker.Style;
			Shape& out = maker.Out.Made;
			const Part& part = maker.Out.Of.Parts.front();
			out.Surfaces.push_back({ part.Id, Skin::Outside });
			if (maker.Boned || maker.Out.Rig) { maker.Out.Bones.emplace_back(); maker.Out.Weights.emplace_back(); }
			const Combed combed(style);
			const std::shared_ptr<const Scan> scan = style.Is == HairShape::Cards ? FindScan(style.Source) : nullptr;
			const bool cards = scan && !scan->Cuts.empty();
			if (style.Is == HairShape::Cards && !cards) { out.Warning = style.Source.empty() ? "Choose the atlas of its cards" : "That atlas has no cuts for its cards"; return; }
			const Gathered gathered(style, maker.Skin, combed);
			const HairRig* rig = maker.Out.Rig.get();
			const int around = std::max(style.Children, 0);
			struct Far { int Every, Times; float Wider; };
			constexpr Far kFar[] = { { 1, 1, 1.0f }, { 3, 2, 2.2f }, { 9, 3, 5.0f }, { 30, 4, 13.0f } };
			const float wide = cards ? style.Length * scan->Wide * style.Width : style.Width;
			const size_t hairs = roots.size() * static_cast<size_t>(around + 1);
			for (int level = 0; level < 4; level++) {
				if (level && hairs < 60) break;   // (few: they are all seen)
				const int segments = std::max(style.Is == HairShape::Cards ? 2 : 1, std::max(style.Segments, 1) / kFar[level].Times);
				Surface& s = out.Surfaces[0];
				std::vector<uint32_t>& indices = level ? s.Far.Indices : s.Indices;
				const uint32_t before = static_cast<uint32_t>(indices.size());
				size_t number = 0;
				for (size_t r = 0; r < roots.size(); r++) {
					if ((r & 255) == 0 && stop && stop()) { out.Stopped = true; return; }
					if (indices.size() / 3 > kMostTriangles) { out.Warning = "Too many triangles: some of it did not grow. Less hair, or fewer segments"; break; }
					const Root& first = roots[r];
					HairGuide guide;
					if (combed) guide = combed.At(first);
					for (int c = 0; c <= around; c++, number++) {
						if (number % kFar[level].Every) continue;
						Root root = first;
						if (c) root.Key = Mix(first.Key, 77u + c);
						const float length = style.Length * first.Length * (combed ? guide.Length : 1.0f) * std::max(0.05f, 1.0f + Either(first.Key, Long) * style.LengthVary);
						Line line;
						const int tie = combed && guide.Tie && guide.Tie <= gathered.Tails.size() ? guide.Tie - 1 : -1;
						if (tie >= 0) {
							const glm::vec3 side = c ? Turned(Across(first.Normal), first.Normal, Chance(root.Key, Heading) * kTau) * (style.ChildRadius * std::sqrt(Chance(root.Key, Out))) : glm::vec3(0.0f);
							gathered.Tied(line, combed, first, side, root.Key, tie, kFar[level].Times, rig ? rig->TailOf(tie) : -1);
						}
						else if (!gathered.Locked(line, first, root.Key, segments, rig, maker.Strands)) line = Grown(style, first, length, segments, combed ? &guide : nullptr);
						if (c && line.Outs.empty()) {
							const glm::vec3 side = Turned(Across(first.Normal), first.Normal, Chance(root.Key, Heading) * kTau);
							Follow(style, line, first, side * (style.ChildRadius * std::sqrt(Chance(root.Key, Out))), 1.0f + Either(root.Key, Long) * style.LengthVary * 0.5f);
						}
						if (line.Outs.empty()) Outwards(line, first.Normal);
						const float across = (cards ? length * scan->Wide * style.Width : style.Width) * kFar[level].Wider;
						const Cut* cut = cards ? &scan->Cuts[static_cast<size_t>(Chance(root.Key, Kind_) * 0.9999f * scan->Cuts.size())] : nullptr;
						// (the cuts have their own width, in lengths)
						const float size = length * style.Width * kFar[level].Wider;
						const size_t vertex = s.Vertices.size(), index = indices.size();
						if (cut && !scan->Mask && level < 3) maker.Outlined(line, root, size, *cut, level, indices, length);
						else maker.Ribbon(line, root, cut ? size : across, cut, indices, length);
						maker.BothSides(vertex, indices, index, root, (cut ? length * 0.01f : across * 0.1f));
						maker.Tie(0, first, length, &line);
					}
				}
				s.Thin = !cards;
				if (level == 0) s.Near = s.Vertices.size();
				else if (const uint32_t count = static_cast<uint32_t>(indices.size()) - before) s.Far.Levels.push_back({ before, count, wide * (level == 1 ? 1.0f : level == 2 ? 3.0f : 8.0f) });
			}
		}

		// Copies of something made: models and things of nature
		void Copies(Maker& maker, const std::vector<Root>& roots, const std::function<bool()>& stop) {
			const HairStyle& style = maker.Style;
			Shape& out = maker.Out.Made;
			const Combed combed(style);
			constexpr uint32_t kKinds = 4;
			std::vector<Shape> kinds;
			for (uint32_t k = 0; k < kKinds; k++) {
				Recipe one = maker.Out.Of;
				one.Seed += k * 7919u;
				kinds.push_back(Build(one, stop));
				if (kinds.back().Stopped) { out.Stopped = true; return; }
				if (kinds.back().Surfaces.empty()) return;
				if (one.Parts.size() == 1 && one.Parts[0].Is == Kind::Model) break;
			}
			// The surfaces of all of them, by part and skin
			for (const Shape& kind : kinds) for (const Surface& s : kind.Surfaces)
				if (std::none_of(out.Surfaces.begin(), out.Surfaces.end(), [&](const Surface& o) { return o.Part == s.Part && o.Of == s.Of; })) {
					out.Surfaces.push_back({ s.Part, s.Of });
					if (maker.Boned || maker.Out.Rig) { maker.Out.Bones.emplace_back(); maker.Out.Weights.emplace_back(); }
				}
			struct Copy { const Shape* Of; const Root* At; glm::mat3 Turn; float Size; };
			std::vector<Copy> copies;
			size_t triangles = 0;
			for (const Root& root : roots) {
				const Shape& kind = kinds[static_cast<size_t>(Chance(root.Key, Kind_) * 0.9999f * kinds.size())];
				triangles += kind.Triangles;
				if (triangles > kMostTriangles) { out.Warning = "Too many triangles: some of it did not grow. Fewer copies, or a lighter model"; break; }
				glm::vec3 up = Direction(style, root);
				float longer = 1.0f;
				if (combed) {
					const HairGuide guide = combed.At(root);
					up = glm::vec3(0.0f);
					for (const glm::vec3& way : guide.Ways) up += way;
					up = Unit(up, root.Normal);
					longer = guide.Length;
				}
				const glm::vec3 side = Turned(Across(up), up, Chance(root.Key, Heading) * kTau);
				const float height = std::max(kind.Max.y - std::min(kind.Min.y, 0.0f), 1e-4f);
				copies.push_back({ &kind, &root, glm::mat3(side, up, glm::cross(side, up)), style.Length * longer * root.Length * std::max(0.05f, 1.0f + Either(root.Key, Long) * style.LengthVary) / height });
			}
			for (size_t o = 0; o < out.Surfaces.size(); o++) {
				Surface& s = out.Surfaces[o];
				const auto part = [&](const Shape& kind) { return std::find_if(kind.Surfaces.begin(), kind.Surfaces.end(), [&](const Surface& one) { return one.Part == s.Part && one.Of == s.Of; }); };
				size_t levels = 4;
				for (const Shape& kind : kinds) if (const auto it = part(kind); it != kind.Surfaces.end()) levels = std::min(levels, it->Far.Levels.size());
				std::vector<uint32_t> nearAt(copies.size()), farAt(copies.size());
				const auto place = [&](size_t c, const Surface& from, size_t begin, size_t end) {
					const Copy& copy = copies[c];
					for (size_t i = begin; i < end; i++) {
						Vertex v = from.Vertices[i];
						v.Position = copy.At->Position + copy.Turn * v.Position * copy.Size;
						v.Normal = copy.Turn * v.Normal;
						v.Tangent = copy.Turn * v.Tangent;
						v.Bitangent = copy.Turn * v.Bitangent;
						v.Color.r *= copy.Size;
						if (v.Color.b > 0.0f) v.Color.b *= copy.Size;
						v.Color.g = glm::fract(v.Color.g + Chance(copy.At->Key, Moment));
						s.Vertices.push_back(v);
					}
					maker.Tie(o, *copy.At);
				};
				for (size_t c = 0; c < copies.size(); c++) {
					if ((c & 63) == 0 && stop && stop()) { out.Stopped = true; return; }
					const auto from = part(*copies[c].Of);
					nearAt[c] = static_cast<uint32_t>(s.Vertices.size());
					if (from == copies[c].Of->Surfaces.end()) continue;
					place(c, *from, 0, from->Far.Levels.empty() ? from->Vertices.size() : from->Near);
					for (const uint32_t i : from->Indices) s.Indices.push_back(nearAt[c] + i);
				}
				s.Near = s.Vertices.size();
				if (!levels) continue;
				for (size_t c = 0; c < copies.size(); c++) {
					const auto from = part(*copies[c].Of);
					farAt[c] = static_cast<uint32_t>(s.Vertices.size());
					if (from != copies[c].Of->Surfaces.end()) place(c, *from, from->Near, from->Vertices.size());
				}
				for (size_t level = 0; level < levels; level++) {
					MeshLods::Level made{ static_cast<uint32_t>(s.Far.Indices.size()), 0, 0.0f };
					for (size_t c = 0; c < copies.size(); c++) {
						const auto from = part(*copies[c].Of);
						if (from == copies[c].Of->Surfaces.end()) continue;
						const MeshLods::Level& l = from->Far.Levels[level];
						made.Error = std::max(made.Error, l.Error * copies[c].Size);
						for (uint32_t i = l.First; i < l.First + l.Count; i++) {
							const uint32_t v = from->Far.Indices[i];
							s.Far.Indices.push_back(v < from->Near ? nearAt[c] + v : farAt[c] + v - static_cast<uint32_t>(from->Near));
						}
					}
					made.Count = static_cast<uint32_t>(s.Far.Indices.size()) - made.First;
					if (made.Count) s.Far.Levels.push_back(made);
				}
			}
		}
	}

	namespace {
		// As many of the roots as asked, as far from each other as they can be
		std::vector<Root> Apart(const std::vector<Root>& roots, size_t many) {
			std::vector<Root> out;
			if (roots.empty()) return out;
			std::vector<float> near_(roots.size(), FLT_MAX);
			size_t next = 0;
			while (out.size() < std::min(many, roots.size())) {
				out.push_back(roots[next]);
				float most = -1.0f;
				for (size_t i = 0; i < roots.size(); i++) {
					const glm::vec3 d = roots[i].Position - out.back().Position;
					// (both sides of something thin have their own)
					near_[i] = std::min(near_[i], glm::dot(d, d) * (1.0f + 4.0f * (1.0f - glm::dot(roots[i].Normal, out.back().Normal))));
					if (near_[i] > most) { most = near_[i]; next = i; }
				}
				if (most <= 0.0f) break;
			}
			return out;
		}

		HairStyle InMesh(const HairStyle& inMeters, float meter) {
			HairStyle style = inMeters;
			style.Length *= meter;
			style.ChildRadius *= meter;
			style.LockWidth *= meter;
			if (style.Is == HairShape::Strands) style.Width *= meter;   // (that of cards is in their own)
			return style;
		}

		// The parts of a body as capsules, but those hair grows on
		void AddLimbs(HairRig& rig, const HairSkin& skin, const std::vector<int>& under) {
			glm::vec3 low(FLT_MAX), high(-FLT_MAX);
			std::vector<std::vector<uint32_t>> of(static_cast<size_t>(skin.Palette));
			for (uint32_t v = 0; v < skin.Positions.size(); v++) {
				low = glm::min(low, skin.Positions[v]); high = glm::max(high, skin.Positions[v]);
				for (int k = 0; k < 8; k++) if (const int bone = skin.Bones[v][k / 4][k % 4]; skin.Weights[v][k / 4][k % 4] >= 0.5f && bone >= 0 && bone < skin.Palette) of[bone].push_back(v);
			}
			const float whole = glm::distance(low, high);
			for (int bone = 0; bone < skin.Palette; bone++) {
				if (of[bone].size() < 8 || std::find(under.begin(), under.end(), bone) != under.end()) continue;
				glm::dvec3 middle(0.0);
				for (const uint32_t v : of[bone]) middle += glm::dvec3(skin.Positions[v]) / static_cast<double>(of[bone].size());
				glm::dmat3 spread(0.0);
				for (const uint32_t v : of[bone]) { const glm::dvec3 d = glm::dvec3(skin.Positions[v]) - middle; spread += glm::outerProduct(d, d); }
				// (the way it is longest)
				glm::dvec3 axis(0.31, 0.87, 0.38);
				for (int i = 0; i < 40; i++) { axis = spread * axis; const double l = glm::length(axis); if (l < 1e-30) break; axis /= l; }
				if (!(std::abs(glm::length(axis) - 1.0) < 1e-3)) continue;
				double from = 1e30, to = -1e30, radius = 0.0;
				for (const uint32_t v : of[bone]) {
					const glm::dvec3 d = glm::dvec3(skin.Positions[v]) - middle;
					const double at = glm::dot(d, axis);
					from = std::min(from, at); to = std::max(to, at);
					radius += glm::length(d - axis * at) / of[bone].size();
				}
				if (to - from + radius < whole * 0.04) continue;   // (fingers)
				HairRig::Limb limb;
				limb.Bone = bone;
				limb.Radius = static_cast<float>(std::min(radius, (to - from) * 0.5));
				from = std::min(from + limb.Radius, (from + to) * 0.5); to = std::max(to - limb.Radius, from);
				limb.A = glm::vec3(middle + axis * from); limb.B = glm::vec3(middle + axis * to);
				rig.Limbs.push_back(limb);
			}
		}

		std::shared_ptr<HairRig> MakeRig(const HairStyle& asIs, const HairSkin& skin, const HairPhysics& physics, bool boned) {
			HairStyle style = asIs;
			const int strands = std::clamp(physics.Strands, 1, kMostHairStrands);
			style.Count = strands * 12;
			style.Spread = style.Frizz = style.Curl = 0.0f;
			auto rig = std::make_shared<HairRig>();
			rig->Joints = std::clamp(physics.Joints, 2, kMostHairJoints);
			const Combed combed(style);
			std::vector<Root> roots = Roots(style, skin);
			if (combed) std::erase_if(roots, [&](const Root& root) { const int tie = combed.At(root).Tie; return tie && tie <= static_cast<int>(combed.Of->Ties.size()); });
			const bool locks = style.Locks > 0;
			for (const Root& root : Apart(roots, locks ? std::min(strands, style.Locks) : strands)) {
				HairGuide guide;
				if (combed) guide = combed.At(root);
				HairRig::Strand strand;
				strand.Normal = root.Normal;
				strand.Weights[0].x = 1.0f;
				strand.Hold = root.Hold;
				strand.Gel = combed ? guide.Gel : 0.0f;
				strand.Whole = locks;
				strand.Width = locks ? style.LockWidth : 0.0f;
				if (boned) BonesAt(skin, root, strand.Bones, strand.Weights);
				rig->Strands.push_back(strand);
				const Line line = Grown(style, root, style.Length * root.Length * (combed ? guide.Length : 1.0f), rig->Joints, combed ? &guide : nullptr);
				rig->Points.insert(rig->Points.end(), line.Points.begin(), line.Points.end());
			}
			HairSkin whole;
			whole.Positions = skin.Positions; whole.Normals = skin.Normals; whole.Indices = skin.Indices;
			HairStyle all;
			all.Count = 6000;
			const std::vector<Root> around = Roots(all, whole);
			// One more for each tail, from where it is tied
			if (combed) for (size_t t = 0; t < combed.Of->Ties.size(); t++) {
				const HairTie& tie = combed.Of->Ties[t];
				if (tie.Is == Weave::Bun || around.empty() || std::none_of(combed.Of->Guides.begin(), combed.Of->Guides.end(), [&](const HairGuide& g) { return g.Tie == t + 1; })) continue;
				const Rail tail = TailOf(tie);
				if (!(tail.Length() > 1e-5f)) continue;
				HairRig::Strand strand;
				strand.Normal = tie.Out;
				strand.Weights[0].x = 1.0f;
				strand.Hold = 0.0f; strand.Gel = tie.Gel;
				strand.Whole = strand.Tied = true;
				strand.Width = tie.Width * 0.7f;
				if (boned) BonesAt(skin, *std::min_element(around.begin(), around.end(), [&](const Root& a, const Root& b) { return glm::distance(a.Position, tie.Point) < glm::distance(b.Position, tie.Point); }), strand.Bones, strand.Weights);
				rig->Tails.push_back({ static_cast<int>(t), static_cast<int>(rig->Strands.size()) });
				rig->Strands.push_back(strand);
				for (int i = 0; i <= rig->Joints; i++) rig->Points.push_back(tail.At(tail.Length() * i / rig->Joints).At);
			}
			if (rig->Strands.empty()) return nullptr;
			if (physics.Collide) {
				// (what bends under it is not where it was: those are capsules)
				std::vector<int> under;
				for (const HairRig::Strand& strand : rig->Strands) if (boned && std::find(under.begin(), under.end(), strand.Bones[0].x) == under.end()) under.push_back(strand.Bones[0].x);
				for (const Root& root : around) {
					if (boned) {
						std::array<glm::ivec4, 2> bones;
						std::array<glm::vec4, 2> weights;
						BonesAt(skin, root, bones, weights);
						if (std::find(under.begin(), under.end(), bones[0].x) == under.end()) continue;
					}
					rig->Skin.push_back(root.Position); rig->SkinNormals.push_back(root.Normal);
				}
				if (boned) AddLimbs(*rig, skin, under);
			}
			return rig;
		}
	}

	HairGroom MakeGroom(const HairStyle& inMeters, const HairSkin& skin, int guides) {
		HairGroom groom;
		if (skin.Positions.empty() || skin.Normals.size() != skin.Positions.size() || guides <= 0) return groom;
		HairStyle style = InMesh(inMeters, skin.Meter);
		style.Count = guides * 8;
		style.Spread = style.Frizz = style.Curl = 0.0f;
		const Combed combed(style);
		for (const Root& root : Apart(Roots(style, skin), static_cast<size_t>(guides))) {
			HairGuide guide;
			if (combed) guide = combed.At(root);
			else {
				const Line line = Grown(style, root, 1.0f, kGuideSteps);
				for (int i = 0; i < kGuideSteps; i++) guide.Ways[i] = Unit(line.Points[i + 1] - line.Points[i], root.Normal);
			}
			guide.Root = root.Position;
			guide.Normal = root.Normal;
			groom.Guides.push_back(guide);
		}
		return groom;
	}

	std::vector<float> LengthsOf(const HairGroom& groom, const HairStyle& style, const HairSkin& skin) {
		std::vector<float> lengths(groom.Guides.size(), style.Length * skin.Meter);
		if (skin.Length.size() != skin.Positions.size() || skin.Length.empty()) return lengths;
		const Nearest around(skin.Positions, skin.Normals);
		for (size_t g = 0; g < lengths.size(); g++) {
			uint32_t ids[3];
			float shares[3], length = 0.0f;
			const int many = around.Find(groom.Guides[g].Root, groom.Guides[g].Normal, 3, ids, shares);
			for (int k = 0; k < many; k++) length += glm::clamp(skin.Length[ids[k]], 0.0f, 1.0f) * shares[k];
			lengths[g] *= std::max(length, 0.02f);
		}
		return lengths;
	}

	Recipe HairRecipe(const HairStyle& style, const Recipe* plant) {
		if (style.Is == HairShape::Nature && plant) return *plant;
		Recipe recipe;
		Part& part = recipe.Add(style.Is == HairShape::Models ? Kind::Model : Kind::Leaf, "Hair");
		if (style.Is == HairShape::Models) {
			part.Mesh = style.Source;
			part.Set(P::Length, 1.0f).Set(P::Amount, 1.0f).Set(P::Area, 0.0f).Set(P::Sink, 0.0f).Set(P::SizeVary, 0.0f).Set(P::Angle, 0.0f).Set(P::AngleVary, 0.0f);
			return recipe;
		}
		if (style.Is == HairShape::Cards) part.Scan = style.Source;
		part.Set(P::Pattern, Pattern::Petal).Set(P::Roughness, style.Roughness).Set(P::Translucent, style.Translucent).Set(P::Relief, 0.0f);
		if (part.Scan.empty()) part.Set(P::Silk, 0.8f);
		part.Set(P::Tint, part.Scan.empty() ? 1.0f : style.Tint);
		part.Colors = { style.Tip, style.Root, style.Root, style.Tip };
		return recipe;
	}

	HairGrowth GrowHair(const HairStyle& inMeters, const HairSkin& skin, const Recipe& recipe, const std::function<bool()>& stop, const HairPhysics& physics) {
		HairGrowth growth;
		growth.Of = recipe;
		Shape& out = growth.Made;
		if (recipe.Parts.empty() || skin.Positions.empty() || skin.Normals.size() != skin.Positions.size()) return growth;
		const HairStyle style = InMesh(inMeters, skin.Meter);
		const std::vector<Root> roots = Roots(style, skin);
		Maker maker{ style, skin, growth, skin.Bones.size() == skin.Positions.size() && skin.Weights.size() == skin.Positions.size() };
		if (physics.On && !roots.empty()) growth.Rig = MakeRig(style, skin, physics, maker.Boned);
		if (growth.Rig) {
			std::vector<glm::vec3> places, normals;
			for (size_t s = 0; s < growth.Rig->Strands.size() && !growth.Rig->Strands[s].Tied; s++) { places.push_back(growth.Rig->Points[s * (growth.Rig->Joints + 1)]); normals.push_back(growth.Rig->Strands[s].Normal); }
			maker.Strands = Nearest(std::move(places), std::move(normals));
		}
		if (style.Is == HairShape::Strands || style.Is == HairShape::Cards) Hairs(maker, roots, stop);
		else Copies(maker, roots, stop);
		out.Min = glm::vec3(FLT_MAX);
		out.Max = glm::vec3(-FLT_MAX);
		for (const Surface& s : out.Surfaces) {
			for (size_t i = 0; i < (s.Far.Levels.empty() ? s.Vertices.size() : s.Near); i++) {
				out.Min = glm::min(out.Min, s.Vertices[i].Position);
				out.Max = glm::max(out.Max, s.Vertices[i].Position);
			}
			out.Triangles += s.Indices.size() / 3;
		}
		if (!out.Triangles) out.Min = out.Max = glm::vec3(0.0f);
		return growth;
	}

}
