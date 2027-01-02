#include "stpch.h"
#include "HairGuides.h"
#include "Parts/Pieces.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Lunex::Nature {

	namespace {
		constexpr float kMostLength = 6.0f, kLeastLength = 0.02f;
		constexpr size_t kGuideBytes = 12 + 4 + 2 + 4 * kGuideSteps, kMoreBytes = 2, kTieBytes = 1 + 4 * 21;
		constexpr char kSecond[] = "v2:";          // what was saved before had guides only, without gel nor ties
		constexpr size_t kMostGuides = 100'000;

		uint32_t PackWay(const glm::vec3& way) {
			const glm::vec3 n = way / std::max(std::abs(way.x) + std::abs(way.y) + std::abs(way.z), 1e-9f);
			glm::vec2 e(n);
			if (n.z < 0.0f) e = (1.0f - glm::abs(glm::vec2(n.y, n.x))) * glm::vec2(n.x >= 0.0f ? 1.0f : -1.0f, n.y >= 0.0f ? 1.0f : -1.0f);
			return glm::packSnorm2x16(e);
		}
		glm::vec3 UnpackWay(uint32_t packed) {
			const glm::vec2 e = glm::unpackSnorm2x16(packed);
			glm::vec3 n(e, 1.0f - std::abs(e.x) - std::abs(e.y));
			if (n.z < 0.0f) { const glm::vec2 turned = (1.0f - glm::abs(glm::vec2(n.y, n.x))) * glm::vec2(n.x >= 0.0f ? 1.0f : -1.0f, n.y >= 0.0f ? 1.0f : -1.0f); n.x = turned.x; n.y = turned.y; }
			return Unit(n);
		}

		// Hair does not start into the skin
		void KeepOut(HairGuide& guide) {
			float up = 0.0f;
			for (int i = 0; i < kGuideSteps; i++) {
				glm::vec3& way = guide.Ways[i];
				const float in = glm::dot(way, guide.Normal);
				if (in < 0.0f && up + in < 0.0f) way = Unit(way - guide.Normal * (in + up) * 0.98f, guide.Normal);
				up += glm::dot(way, guide.Normal);
			}
		}
	}

	std::string HairGroom::Encoded() const {
		std::vector<uint8_t> bytes;
		bytes.reserve(8 + Guides.size() * (kGuideBytes + kMoreBytes) + Ties.size() * kTieBytes);
		const auto put = [&](const auto& value) { const auto* p = reinterpret_cast<const uint8_t*>(&value); bytes.insert(bytes.end(), p, p + sizeof(value)); };
		put(Reach);
		put(static_cast<uint32_t>(Ties.size()));
		for (const HairTie& tie : Ties) {
			put(static_cast<uint8_t>(tie.Is));
			put(tie.Point); put(tie.Out); put(tie.Path);
			put(tie.Width); put(tie.Belly); put(tie.Tip); put(tie.Turns); put(tie.Fuzz); put(tie.Gel);
		}
		for (const HairGuide& guide : Guides) {
			put(guide.Root);
			put(PackWay(guide.Normal));
			put(static_cast<uint16_t>(std::lround(glm::clamp(guide.Length / kMostLength, 0.0f, 1.0f) * 65535.0f)));
			for (const glm::vec3& way : guide.Ways) put(PackWay(way));
			put(static_cast<uint8_t>(std::lround(glm::clamp(guide.Gel, 0.0f, 1.0f) * 255.0f)));
			put(guide.Tie);
		}
		constexpr char kDigits[] = "0123456789abcdef";
		std::string text = kSecond;
		text.reserve(text.size() + bytes.size() * 2);
		for (const uint8_t b : bytes) { text += kDigits[b >> 4]; text += kDigits[b & 15]; }
		return text;
	}

	bool HairGroom::Decode(const std::string& all, HairGroom& groom) {
		groom = {};
		const bool second = all.starts_with(kSecond);
		const std::string_view text = std::string_view(all).substr(second ? sizeof(kSecond) - 1 : 0);
		const size_t each = kGuideBytes + (second ? kMoreBytes : 0);
		if (text.size() % 2 || text.size() / (each * 2) > kMostGuides + kMostTies) return false;
		const auto digit = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
		std::vector<uint8_t> bytes(text.size() / 2);
		for (size_t i = 0; i < bytes.size(); i++) {
			const int high = digit(text[i * 2]), low = digit(text[i * 2 + 1]);
			if (high < 0 || low < 0) return false;
			bytes[i] = static_cast<uint8_t>(high << 4 | low);
		}
		const uint8_t* at = bytes.data();
		const auto take = [&](auto& value) { std::memcpy(&value, at, sizeof(value)); at += sizeof(value); };
		size_t left = bytes.size();
		HairGroom read;
		const auto sound = [](const auto& v) { const float* f = reinterpret_cast<const float*>(&v); for (size_t i = 0; i < sizeof(v) / 4; i++) if (!std::isfinite(f[i])) return false; return true; };
		if (second) {
			uint32_t ties;
			if (left < 8) return false;
			take(read.Reach); take(ties);
			left -= 8;
			if (!sound(read.Reach) || ties > kMostTies || left < ties * kTieBytes) return false;
			left -= ties * kTieBytes;
			for (uint32_t t = 0; t < ties; t++) {
				HairTie& tie = read.Ties.emplace_back();
				uint8_t is;
				take(is);
				take(tie.Point); take(tie.Out); take(tie.Path);
				take(tie.Width); take(tie.Belly); take(tie.Tip); take(tie.Turns); take(tie.Fuzz); take(tie.Gel);
				if (is > static_cast<uint8_t>(Weave::Bun) || !sound(tie.Point) || !sound(tie.Out) || !sound(tie.Path) || !sound(tie.Width) || !sound(tie.Belly) || !sound(tie.Tip) || !sound(tie.Turns) || !sound(tie.Fuzz) || !sound(tie.Gel)) return false;
				tie.Is = static_cast<Weave>(is);
				tie.Out = Unit(tie.Out, { 0, 0, -1 });
				tie.Turns = glm::clamp(tie.Turns, 0.0f, 60.0f);
			}
		}
		if (left % each) return false;
		std::vector<HairGuide> guides(left / each);
		for (HairGuide& guide : guides) {
			uint32_t packed;
			uint16_t length;
			take(guide.Root);
			for (int c = 0; c < 3; c++) if (!std::isfinite(guide.Root[c])) return false;
			take(packed); guide.Normal = UnpackWay(packed);
			take(length); guide.Length = static_cast<float>(length) / 65535.0f * kMostLength;
			for (glm::vec3& way : guide.Ways) { take(packed); way = UnpackWay(packed); }
			if (!second) continue;
			uint8_t gel;
			take(gel); guide.Gel = static_cast<float>(gel) / 255.0f;
			take(guide.Tie);
			if (guide.Tie > read.Ties.size()) guide.Tie = 0;
		}
		read.Guides = std::move(guides);
		groom = std::move(read);
		return true;
	}

	Nearest::Nearest(std::vector<glm::vec3> places, std::vector<glm::vec3> normals) : m_Places(std::move(places)), m_Normals(std::move(normals)) {
		if (m_Places.empty()) return;
		glm::vec3 high = m_Low = m_Places[0];
		for (const glm::vec3& p : m_Places) { m_Low = glm::min(m_Low, p); high = glm::max(high, p); }
		// (they are over a surface: about two in each cell that has some)
		const glm::vec3 size = high - m_Low;
		const float area = size.x * size.y + size.y * size.z + size.z * size.x, longest = std::max({ size.x, size.y, size.z, 1e-6f });
		m_Cell = std::max({ std::sqrt(4.0f * area / static_cast<float>(m_Places.size())), longest / 128.0f, 1e-6f });
		m_Cells = glm::clamp(glm::ivec3(size / m_Cell) + 1, glm::ivec3(1), glm::ivec3(129));
		m_First.assign(static_cast<size_t>(m_Cells.x) * m_Cells.y * m_Cells.z + 1, 0);
		const auto cell = [&](const glm::vec3& p) { const glm::ivec3 c = CellOf(p); return static_cast<size_t>(c.x) + static_cast<size_t>(m_Cells.x) * (c.y + static_cast<size_t>(m_Cells.y) * c.z); };
		for (const glm::vec3& p : m_Places) m_First[cell(p) + 1]++;
		for (size_t i = 1; i < m_First.size(); i++) m_First[i] += m_First[i - 1];
		m_Items.resize(m_Places.size());
		std::vector<uint32_t> next(m_First.begin(), m_First.end() - 1);
		for (uint32_t i = 0; i < m_Places.size(); i++) m_Items[next[cell(m_Places[i])]++] = i;
	}

	glm::ivec3 Nearest::CellOf(const glm::vec3& p) const { return glm::clamp(glm::ivec3(glm::floor((p - m_Low) / m_Cell)), glm::ivec3(0), m_Cells - 1); }

	int Nearest::Find(const glm::vec3& point, const glm::vec3& normal, int most, uint32_t* ids, float* shares) const {
		if (m_Places.empty()) return 0;
		most = std::clamp(most, 1, 8);
		float apart[8];
		int many = 0;
		const glm::ivec3 at = CellOf(point);
		const int farthest = std::max({ m_Cells.x, m_Cells.y, m_Cells.z });
		// Rings of cells around, until nothing in the next one may be nearer
		for (int ring = 0; ring <= farthest; ring++) {
			if (many == most && apart[many - 1] <= static_cast<float>(ring - 1) * m_Cell) break;
			for (int z = at.z - ring; z <= at.z + ring; z++) for (int y = at.y - ring; y <= at.y + ring; y++) {
				if (z < 0 || y < 0 || z >= m_Cells.z || y >= m_Cells.y) continue;
				const bool edge = z == at.z - ring || z == at.z + ring || y == at.y - ring || y == at.y + ring;
				for (int x = at.x - ring; x <= at.x + ring; x += edge || !ring ? 1 : 2 * ring) {
					if (x < 0 || x >= m_Cells.x) continue;
					const size_t cell = static_cast<size_t>(x) + static_cast<size_t>(m_Cells.x) * (y + static_cast<size_t>(m_Cells.y) * z);
					for (uint32_t i = m_First[cell]; i < m_First[cell + 1]; i++) {
						const uint32_t id = m_Items[i];
						// (the other side of something thin is far)
						const float turned = m_Normals.size() == m_Places.size() ? 1.0f - glm::dot(m_Normals[id], normal) : 0.0f;
						const float distance = glm::distance(m_Places[id], point) * (1.0f + 2.0f * turned);
						if (many == most && distance >= apart[many - 1]) continue;
						int slot = many < most ? many++ : many - 1;
						for (; slot > 0 && apart[slot - 1] > distance; slot--) { apart[slot] = apart[slot - 1]; ids[slot] = ids[slot - 1]; }
						apart[slot] = distance;
						ids[slot] = id;
					}
				}
			}
		}
		// The last one counts nothing, so nobody notices when another takes its place
		const float reach = many > 1 ? std::max(apart[many - 1] * 1.05f, 1e-9f) : 1.0f;
		float sum = 0.0f;
		for (int i = 0; i < many; i++) {
			const float near_ = many > 1 ? 1.0f - apart[i] / reach : 1.0f;
			shares[i] = near_ * near_ / (apart[i] / reach + 0.05f);
			sum += shares[i];
		}
		for (int i = 0; i < many; i++) shares[i] /= sum;
		return many;
	}

	int Nearest::Closest(const glm::vec3& point, float reach) const {
		if (m_Places.empty()) return -1;
		const glm::vec3 low = (point - reach - m_Low) / m_Cell, high = (point + reach - m_Low) / m_Cell;
		if (glm::any(glm::lessThan(high, glm::vec3(0.0f))) || glm::any(glm::greaterThan(low, glm::vec3(m_Cells)))) return -1;
		const glm::ivec3 from = CellOf(point - reach), to = CellOf(point + reach);
		float best = reach * reach;
		int found = -1;
		for (int z = from.z; z <= to.z; z++) for (int y = from.y; y <= to.y; y++) for (int x = from.x; x <= to.x; x++) {
			const size_t cell = static_cast<size_t>(x) + static_cast<size_t>(m_Cells.x) * (y + static_cast<size_t>(m_Cells.y) * z);
			for (uint32_t i = m_First[cell]; i < m_First[cell + 1]; i++) {
				const glm::vec3 d = m_Places[m_Items[i]] - point;
				if (const float apart = glm::dot(d, d); apart < best) { best = apart; found = static_cast<int>(m_Items[i]); }
			}
		}
		return found;
	}

	HairGuide Blend(const HairGroom& groom, const Nearest& guides, const glm::vec3& root, const glm::vec3& normal) {
		uint32_t ids[4];
		float shares[4];
		const int many = guides.Find(root, normal, 4, ids, shares);
		HairGuide out;
		out.Root = root;
		out.Normal = normal;
		out.Ways.fill(glm::vec3(0.0f));
		out.Length = 0.0f;
		for (int k = 0; k < many; k++) {
			const HairGuide& guide = groom.Guides[ids[k]];
			out.Length += guide.Length * shares[k];
			out.Gel += guide.Gel * shares[k];
			if (k == 0) out.Tie = guide.Tie;   // (the nearest one)
			for (int i = 0; i < kGuideSteps; i++) out.Ways[i] += guide.Ways[i] * shares[k];
		}
		for (glm::vec3& way : out.Ways) way = Unit(way, normal);
		if (!many) out.Length = 1.0f;
		return out;
	}

	std::array<glm::vec3, kGuideSteps + 1> PointsOf(const HairGuide& guide, float length) {
		std::array<glm::vec3, kGuideSteps + 1> points;
		points[0] = guide.Root;
		for (int i = 0; i < kGuideSteps; i++) points[i + 1] = points[i] + guide.Ways[i] * (length * guide.Length / kGuideSteps);
		return points;
	}

	bool Brush(HairGroom& groom, const HairStroke& stroke) {
		if (!stroke.Reaches || stroke.Lengths.size() != groom.Guides.size()) return false;
		bool touched = false;
		// (Smooth looks at the guides as they were)
		Nearest around;
		std::vector<HairGuide> before;
		if (stroke.Tool == Comb::Smooth) {
			std::vector<glm::vec3> places, normals;
			for (const HairGuide& guide : groom.Guides) { places.push_back(guide.Root); normals.push_back(guide.Normal); }
			around = Nearest(std::move(places), std::move(normals));
			before = groom.Guides;
		}
		for (size_t g = 0; g < groom.Guides.size(); g++) {
			HairGuide& guide = groom.Guides[g];
			const float length = stroke.Lengths[g];
			const auto points = PointsOf(guide, length);
			const float step = std::max(length * guide.Length / kGuideSteps, 1e-9f);
			std::array<float, kGuideSteps + 1> reach;
			float most = 0.0f;
			for (int i = 0; i <= kGuideSteps; i++) most = std::max(most, reach[i] = glm::clamp(stroke.Reaches(points[i]), 0.0f, 1.0f));
			// (scissors can pass between two points: they look at what is between them on their own)
			if (most <= 0.0f && stroke.Tool != Comb::Cut) continue;
			if (stroke.Tool != Comb::Cut) touched = true;
			const float strength = glm::clamp(stroke.Strength, 0.0f, 1.0f);
			switch (stroke.Tool) {
				case Comb::Comb: {
					// The points go with the brush and pull the others; then each part has its length again
					if (!stroke.Moves) break;
					glm::vec3 at = points[0];
					for (int i = 1; i <= kGuideSteps; i++) {
						const glm::vec3 wanted = points[i] + stroke.Moves(points[i]) * (reach[i] * strength);
						const glm::vec3 way = Unit(wanted - at, guide.Ways[i - 1]);
						guide.Ways[i - 1] = way;
						at += way * step;
					}
					break;
				}
				case Comb::Lengthen: guide.Length = std::min(guide.Length * (1.0f + 0.12f * most * strength), kMostLength); break;
				case Comb::Shorten: guide.Length = std::max(guide.Length * (1.0f - 0.12f * most * strength), kLeastLength); break;
				case Comb::Cut: {
					// It ends where the scissors pass, and what is left keeps its shape
					constexpr int kParts = 4;
					float end = -1.0f;
					for (int i = 1; i <= kGuideSteps * kParts && end < 0.0f; i++) {
						const int from = (i - 1) / kParts;
						const float part = static_cast<float>(i - from * kParts) / kParts;
						if (stroke.Reaches(glm::mix(points[from], points[from + 1], part)) > 0.35f) end = (static_cast<float>(i) - 0.5f) / (kGuideSteps * kParts);
					}
					if (end < 0.0f) break;
					touched = true;
					float left = 0.0f;   // (of what is left: across its bends it is a little less)
					glm::vec3 at = points[0];
					for (int i = 0; i < kGuideSteps; i++) {
						const float along = (i + 1) * end;
						const int low = std::min(static_cast<int>(along), kGuideSteps - 1);
						const glm::vec3 next = glm::mix(points[low], points[low + 1], along - low);
						left += glm::distance(at, next);
						guide.Ways[i] = Unit(next - at, guide.Ways[i]);
						at = next;
					}
					guide.Length = std::max(left / std::max(length, 1e-9f), kLeastLength);
					break;
				}
				case Comb::Smooth: {
					uint32_t ids[8];
					float shares[8];
					const int many = around.Find(guide.Root, guide.Normal, 8, ids, shares);
					HairGuide mean;
					mean.Ways.fill(glm::vec3(0.0f));
					mean.Length = 0.0f;
					for (int k = 0; k < many; k++) {
						mean.Length += before[ids[k]].Length / many;
						for (int i = 0; i < kGuideSteps; i++) mean.Ways[i] += before[ids[k]].Ways[i];
					}
					guide.Length = glm::mix(guide.Length, mean.Length, most * strength * 0.5f);
					for (int i = 0; i < kGuideSteps; i++) guide.Ways[i] = Unit(glm::mix(guide.Ways[i], Unit(mean.Ways[i], guide.Ways[i]), most * strength * 0.5f), guide.Ways[i]);
					break;
				}
				case Comb::Gel: guide.Gel = std::min(guide.Gel + 0.15f * most * strength, 1.0f); break;
				case Comb::Wash: guide.Gel = std::max(guide.Gel - 0.15f * most * strength, 0.0f); break;
				case Comb::Gather: if (most > 0.25f && stroke.Tie <= groom.Ties.size()) guide.Tie = stroke.Tie; break;
				case Comb::Let: if (most > 0.25f) guide.Tie = 0; break;
				case Comb::Puff:
				case Comb::Flatten:
					for (int i = 0; i < kGuideSteps; i++) {
						glm::vec3& way = guide.Ways[i];
						const glm::vec3 lying = Unit(way - guide.Normal * glm::dot(way, guide.Normal), Across(guide.Normal));
						const glm::vec3 to = stroke.Tool == Comb::Puff ? guide.Normal : Unit(lying + guide.Normal * 0.05f);
						way = Unit(way + (to - way) * (reach[i + 1] * strength * 0.25f), way);
					}
					break;
			}
			if (!stroke.Outside) { KeepOut(guide); continue; }
			// It goes around the skin, as long as it was
			glm::vec3 at = guide.Root;
			const float part = length * guide.Length / kGuideSteps;
			for (int i = 0; i < kGuideSteps; i++) {
				glm::vec3 way = guide.Ways[i];
				for (int k = 0; k < 3; k++) {
					const glm::vec3 to = at + way * part, push = stroke.Outside(to) - to;
					const float deep = glm::length(push);
					if (deep < 1e-3f * part) break;
					// (it slides along the skin: one that goes straight in would only come back to where it was)
					const glm::vec3 out = push / deep;
					way = Unit(way - out * std::min(glm::dot(way, out), 0.0f) * 0.7f + push / std::max(part, 1e-9f), way);
				}
				guide.Ways[i] = way;
				at += guide.Ways[i] * part;
			}
		}
		return touched;
	}

}
