#include "stpch.h"
#include "VersionControlView.h"
#include "UI/Controls/ValueSlider.h"

#include "ImGui/ImGuiLayer.h"
#include "../UICore.h"
#include "../Controls/UIButton.h"

#include <imgui_internal.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>

namespace Lunex::UI {

	namespace {
		constexpr float kRow = 268.0f, kLane = 360.0f;
		constexpr float kCardW = 256.0f, kCardH = 144.0f;
		constexpr float kPanelL = 340.0f, kPanelR = 370.0f;

		double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
		ImU32 U32(const ImVec4& c) { return ImGui::ColorConvertFloat4ToU32(c); }
		ImVec4 Alpha(ImVec4 c, float a) { c.w *= a; return c; }
		ImVec4 Mix(const ImVec4& a, const ImVec4& b, float t) { return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t); }
		ImVec2 Bezier(const ImVec2& a, const ImVec2& b, const ImVec2& c, const ImVec2& d, float t) {
			const float u = 1.0f - t, w0 = u * u * u, w1 = 3 * u * u * t, w2 = 3 * u * t * t, w3 = t * t * t;
			return ImVec2(a.x * w0 + b.x * w1 + c.x * w2 + d.x * w3, a.y * w0 + b.y * w1 + c.y * w2 + d.y * w3);
		}
		uint32_t Hash(uint32_t x, uint32_t y, uint32_t z) {
			uint32_t h = x * 374761393u + y * 668265263u + z * 2246822519u;
			h = (h ^ (h >> 13)) * 1274126177u;
			return h ^ (h >> 16);
		}
		float Hash01(uint32_t x, uint32_t y, uint32_t z) { return static_cast<float>(Hash(x, y, z) & 0xFFFFFF) / 16777215.0f; }

		std::string Date(int64_t t) {
			std::time_t time = static_cast<std::time_t>(t);
			std::tm tm{};
			localtime_s(&tm, &time);
			char b[48];
			std::strftime(b, sizeof(b), "%d %b %Y  %H:%M", &tm);
			return b;
		}
		std::string Ago(int64_t t) {
			const int64_t s = std::max<int64_t>(0, static_cast<int64_t>(std::time(nullptr)) - t);
			auto n = [](int64_t v, const char* unit) { return std::to_string(v) + " " + unit + (v == 1 ? "" : "s") + " ago"; };
			if (s < 60) return "just now";
			if (s < 3600) return n(s / 60, "minute");
			if (s < 86400) return n(s / 3600, "hour");
			if (s < 86400 * 30) return n(s / 86400, "day");
			if (s < 86400 * 365) return n(s / (86400 * 30), "month");
			return n(s / (86400 * 365), "year");
		}

		ImVec4 StatusColor(char s) {
			switch (s) {
				case 'A': case '?': return ImVec4(0.45f, 0.85f, 0.50f, 1.0f);
				case 'D': return ImVec4(0.95f, 0.45f, 0.42f, 1.0f);
				case 'R': return ImVec4(0.55f, 0.72f, 0.98f, 1.0f);
				case 'U': return ImVec4(1.00f, 0.55f, 0.20f, 1.0f);
				default: return ImVec4(0.96f, 0.80f, 0.40f, 1.0f);
			}
		}

		// Sizes of less than a couple of pixels (commits that start growing) are not text
		void Text(ImDrawList* dl, ImFont* font, float size, const ImVec2& at, ImU32 color, const char* text, float wrap = 0.0f) {
			if (size >= 4.0f) dl->AddText(font, size, at, color, text, nullptr, wrap);
		}
		ImVec2 Measure(ImFont* font, float size, float wrap, const char* text) { return size >= 4.0f ? font->CalcTextSizeA(size, FLT_MAX, wrap, text) : ImVec2(0, 0); }

		void BeginGlass(const char* id, const ImVec2& pos, const ImVec2& size) {
			ImGui::SetCursorScreenPos(pos);
			ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.045f, 0.055f, 0.085f, 0.86f));
			ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.45f, 0.60f, 0.95f, 0.22f));
			ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.02f, 0.03f, 0.05f, 0.85f));
			ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 10.0f);
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f, 12.0f));
			ImGui::BeginChild(id, size, ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding);
			ImGui::PopStyleVar(2);
			ImGui::PopStyleColor(2);
		}
		void EndGlass() { ImGui::EndChild(); ImGui::PopStyleColor(); }

		void Title(const char* text) {
			ImGui::PushFont(ImGuiLayer::Fonts().SemiBold, 0.0f);
			ImGui::TextUnformatted(text);
			ImGui::PopFont();
		}
	}

	VersionControlView::~VersionControlView() {
		if (m_Task && m_Task->Future.valid()) m_Task->Future.wait();
		if (m_Reading.valid()) m_Reading.wait();
		if (m_CoverFuture.valid()) m_CoverFuture.wait();
		if (m_FilesFuture.valid()) m_FilesFuture.wait();
	}

	// ============================================================================
	// DATA
	// ============================================================================

	void VersionControlView::SetProject(const std::filesystem::path& directory, const std::string& name) {
		if (directory == m_Dir) return;
		if (m_Task && m_Task->Future.valid()) m_Task->Future.wait();
		if (m_Reading.valid()) m_Reading.wait();
		if (m_CoverFuture.valid()) m_CoverFuture.wait();
		if (m_FilesFuture.valid()) m_FilesFuture.wait();
		m_Task.reset();
		m_Reading = {};
		m_CoverFuture = {};
		m_FilesFuture = {};
		m_Dir = directory;
		m_Name = name;
		m_State = {};
		m_Loaded = false;
		m_Placed.clear();
		m_Index.clear();
		m_Born.clear();
		m_Covers.clear();
		m_CoverQueue.clear();
		m_SelectedHash.clear();
		m_Files.clear();
		m_FilesOf.clear();
		m_Excluded.clear();
		m_Status.clear();
		m_FirstFocus = true;
		Refresh();
	}

	void VersionControlView::Refresh() {
		if (m_Dir.empty()) return;
		if (m_Reading.valid()) { m_ReadAgain = true; return; }
		m_Reading = std::async(std::launch::async, [dir = m_Dir] { return GitRepository(dir).Read(); });
	}

	void VersionControlView::Run(const std::string& label, bool changesFiles, std::function<GitResult(GitRepository&)> work, std::function<void(const GitResult&)> then) {
		if (m_Task) return;
		m_Task = std::make_unique<Task>();
		m_Task->Label = label;
		m_Task->ChangesFiles = changesFiles;
		m_Task->Then = std::move(then);
		m_Task->Future = std::async(std::launch::async, [dir = m_Dir, work = std::move(work)] { GitRepository repo(dir); return work(repo); });
		m_Status.clear();
	}

	void VersionControlView::Poll() {
		const auto ready = [](auto& f) { return f.valid() && f.wait_for(std::chrono::seconds(0)) == std::future_status::ready; };
		if (m_Task && ready(m_Task->Future)) {
			const GitResult r = m_Task->Future.get();
			const std::unique_ptr<Task> task = std::move(m_Task);
			m_StatusError = !r.Ok();
			m_Status = r.Ok() ? task->Label + ": done" : task->Label + ": " + (r.Message().empty() ? "failed" : r.Message());
			if (task->Then) task->Then(r);
			if (task->ChangesFiles && OnFilesChanged) OnFilesChanged();
			Refresh();
		}
		if (ready(m_Reading)) {
			m_State = m_Reading.get();
			const bool first = !m_Loaded;
			m_Loaded = true;
			strncpy_s(m_RemoteUrl, m_State.Remote.c_str(), sizeof(m_RemoteUrl) - 1);
			Layout();
			// The first time the tree grows from the root; later only what is new
			const double now = Now();
			const int n = static_cast<int>(m_State.Commits.size());
			const double step = std::min(0.16, 2.6 / std::max(n, 1));
			for (int i = 0; i < n; i++) {
				const std::string& hash = m_State.Commits[i].Hash;
				if (!m_Born.count(hash)) m_Born[hash] = first ? now + 0.25 + step * (n - 1 - i) : now;
			}
			if (m_FirstFocus && n > 0) { m_FirstFocus = false; FocusHead(true); }
			else if (!first) for (const GitCommit& c : m_State.Commits) if (c.Head && m_Born[c.Hash] == now) FocusHead(false);
			if (m_ReadAgain) { m_ReadAgain = false; Refresh(); }
		}
		if (ready(m_CoverFuture)) {
			Cover& c = m_Covers[m_CoverLoading];
			LoadedCover loaded = m_CoverFuture.get();
			c.File = loaded.File;
			// Commits that share a cover share the texture
			for (auto& [other, o] : m_Covers) if (&o != &c && o.Texture && o.File == c.File) { c.Texture = o.Texture; break; }
			if (!c.Texture && loaded.Image.IsValid()) c.Texture = Texture2D::CreateFromDecoded(loaded.Image);
			c.Status = c.Texture ? Cover::State::Ready : Cover::State::Missing;
			m_CoverLoading.clear();
		}
		if (!m_CoverFuture.valid() && !m_CoverQueue.empty()) {
			m_CoverLoading = m_CoverQueue.back();   // the one asked last is the one on screen
			m_CoverQueue.pop_back();
			m_CoverFuture = std::async(std::launch::async, [dir = m_Dir, hash = m_CoverLoading] {
				LoadedCover c;
				c.File = GitRepository(dir).Cover(hash);
				if (!c.File.empty()) c.Image = Texture2D::DecodeFromFile(c.File.string());
				return c;
			});
		}
		if (ready(m_FilesFuture)) m_Files = m_FilesFuture.get();
		if (!m_FilesFuture.valid() && m_FilesOf != m_SelectedHash) {
			m_FilesOf = m_SelectedHash;
			m_Files.clear();
			if (!m_SelectedHash.empty()) m_FilesFuture = std::async(std::launch::async, [dir = m_Dir, hash = m_SelectedHash] { return GitRepository(dir).FilesOf(hash); });
		}
	}

	VersionControlView::Cover& VersionControlView::CoverOf(const std::string& hash) {
		Cover& c = m_Covers[hash];
		if (c.Status == Cover::State::None) { c.Status = Cover::State::Loading; m_CoverQueue.push_back(hash); }
		return c;
	}

	const GitCommit* VersionControlView::Selected() const {
		auto it = m_Index.find(m_SelectedHash);
		return it == m_Index.end() ? nullptr : &m_State.Commits[it->second];
	}

	// Lanes: the main branch is the trunk (0), the rest take the nearest free lane on either side
	void VersionControlView::Layout() {
		const auto& commits = m_State.Commits;
		const int n = static_cast<int>(commits.size());
		m_Placed.assign(commits.size(), {});
		m_Index.clear();
		for (int i = 0; i < n; i++) m_Index[commits[i].Hash] = i;

		std::vector<int> lane(commits.size(), INT_MIN);
		struct Span { int Lane, From, To; };        // rows in use (0 = newest)
		std::vector<Span> spans;
		auto tipOf = [&](const std::string& branch) {
			for (int i = 0; i < n; i++) if (std::find(commits[i].Branches.begin(), commits[i].Branches.end(), branch) != commits[i].Branches.end()) return i;
			return -1;
		};
		auto parentOf = [&](int i, size_t which) {
			if (which >= commits[i].Parents.size()) return -1;
			auto it = m_Index.find(commits[i].Parents[which]);
			return it == m_Index.end() ? -1 : it->second;
		};
		auto take = [&](int tip) {
			if (tip < 0 || lane[tip] != INT_MIN) return;
			std::vector<int> chain;
			int at = tip;
			while (at >= 0 && lane[at] == INT_MIN) { chain.push_back(at); lane[at] = INT_MAX; at = parentOf(at, 0); }
			// Rows taken: from the merge above (if any) to the commit it left from
			int from = chain.front(), to = at >= 0 ? at : chain.back();
			for (int i = 0; i < from; i++) for (size_t p = 1; p < commits[i].Parents.size(); p++) if (parentOf(i, p) == tip) from = std::min(from, i);
			int chosen = 0;
			for (int k = 0; k < 400; k++) {
				const int candidate = spans.empty() ? 0 : (k % 2 == 0 ? k / 2 + 1 : -(k / 2 + 1));
				bool free = candidate != 0 || spans.empty();
				for (const Span& s : spans) if (s.Lane == candidate && s.From <= to && from <= s.To) free = false;
				if (free) { chosen = candidate; break; }
			}
			spans.push_back({ chosen, from, to });
			for (int c : chain) lane[c] = chosen;
		};
		int trunk = tipOf("main");
		if (trunk < 0) trunk = tipOf("master");
		if (trunk < 0) trunk = tipOf(m_State.Branch);
		if (trunk < 0 && n > 0) trunk = 0;
		take(trunk);
		for (int i = 0; i < n; i++) if (!commits[i].Branches.empty() || !commits[i].RemoteBranches.empty()) take(i);
		for (int i = 0; i < n; i++) take(i);

		for (int i = 0; i < n; i++) {
			const int row = n - 1 - i;              // 0 = root
			m_Placed[i].Lane = lane[i];
			m_Placed[i].Pos = ImVec2(static_cast<float>(lane[i]) * kLane + std::sin(row * 0.9f) * 22.0f, -static_cast<float>(row) * kRow);
		}
	}

	void VersionControlView::FocusHead(bool animate) {
		for (int i = 0; i < static_cast<int>(m_State.Commits.size()); i++) {
			if (!m_State.Commits[i].Head) continue;
			m_CamTarget = ImVec2(m_Placed[i].Pos.x, m_Placed[i].Pos.y + 70.0f);
			m_ZoomTarget = 1.05f;
			if (animate) { m_Cam = ImVec2(0.0f, 40.0f); m_Zoom = 0.45f; }   // rises from the planet
			return;
		}
	}

	ImVec4 VersionControlView::LaneColor(int lane) const {
		static const ImVec4 colors[] = { ImVec4(0.98f, 0.62f, 0.28f, 1), ImVec4(0.38f, 0.74f, 1.00f, 1), ImVec4(0.80f, 0.52f, 1.00f, 1), ImVec4(0.42f, 0.92f, 0.62f, 1),
			ImVec4(1.00f, 0.46f, 0.62f, 1), ImVec4(0.98f, 0.86f, 0.40f, 1), ImVec4(0.40f, 0.92f, 0.92f, 1), ImVec4(0.66f, 0.62f, 1.00f, 1) };
		const int k = lane == 0 ? 0 : lane > 0 ? lane * 2 - 1 : -lane * 2;
		return colors[k % 8];
	}

	ImVec2 VersionControlView::ToScreen(const ImVec2& w) const { return ImVec2(m_Center.x + (w.x - m_Cam.x) * m_Zoom, m_Center.y + (w.y - m_Cam.y) * m_Zoom); }

	float VersionControlView::BornScale(const std::string& hash) const {
		auto it = m_Born.find(hash);
		if (it == m_Born.end()) return 1.0f;
		const float t = std::clamp(static_cast<float>((Now() - it->second) / 0.55), 0.0f, 1.0f);
		const float u = t - 1.0f;
		return t <= 0.0f ? 0.0f : 1.0f + 2.2f * u * u * u + 1.2f * u * u;   // a little overshoot
	}

	void VersionControlView::Glow(ImDrawList* dl, const ImVec2& c, float radius, const ImVec4& color) {
		if (!m_GlowTexture) {
			const uint32_t size = 128;
			std::vector<uint8_t> px(static_cast<size_t>(size) * size * 4);
			for (uint32_t y = 0; y < size; y++) for (uint32_t x = 0; x < size; x++) {
				const float dx = (x + 0.5f) / size * 2.0f - 1.0f, dy = (y + 0.5f) / size * 2.0f - 1.0f;
				const float a = std::max(0.0f, 1.0f - std::sqrt(dx * dx + dy * dy));
				uint8_t* p = &px[(static_cast<size_t>(y) * size + x) * 4];
				p[0] = p[1] = p[2] = 255;
				p[3] = static_cast<uint8_t>(std::pow(a, 2.2f) * 255.0f + 0.5f);
			}
			m_GlowTexture = Texture2D::Create(size, size);
			m_GlowTexture->SetData(px.data(), static_cast<uint32_t>(px.size()));
		}
		dl->AddImage((ImTextureID)(intptr_t)m_GlowTexture->GetRendererID(), ImVec2(c.x - radius, c.y - radius), ImVec2(c.x + radius, c.y + radius), ImVec2(0, 0), ImVec2(1, 1), U32(color));
	}

	// ============================================================================
	// SPACE
	// ============================================================================

	void VersionControlView::DrawSpace(ImDrawList* dl, const ImVec2& mn, const ImVec2& mx) {
		dl->AddRectFilledMultiColor(mn, mx, IM_COL32(5, 6, 16, 255), IM_COL32(7, 8, 22, 255), IM_COL32(12, 12, 34, 255), IM_COL32(8, 10, 28, 255));
		const ImVec2 size(mx.x - mn.x, mx.y - mn.y);

		// Nebulae: wide soft clouds, far away
		struct Cloud { float X, Y, R; ImVec4 C; };
		static const Cloud clouds[] = { { 0.18f, 0.22f, 0.62f, ImVec4(0.40f, 0.18f, 0.78f, 0.34f) }, { 0.82f, 0.34f, 0.70f, ImVec4(0.12f, 0.36f, 0.80f, 0.34f) },
			{ 0.55f, 0.80f, 0.80f, ImVec4(0.66f, 0.20f, 0.42f, 0.24f) }, { 0.40f, 0.48f, 0.42f, ImVec4(0.14f, 0.54f, 0.62f, 0.20f) }, { 0.92f, 0.86f, 0.46f, ImVec4(0.72f, 0.42f, 0.16f, 0.18f) } };
		for (int i = 0; i < 5; i++) {
			const Cloud& c = clouds[i];
			const float sway = std::sin(m_Time * 0.06f + i * 1.7f) * 30.0f;
			const float py = std::fmod(c.Y * size.y - m_Cam.y * 0.04f + size.y * 100.0f, size.y * 1.6f) - size.y * 0.3f;
			const ImVec2 p(mn.x + c.X * size.x - m_Cam.x * 0.03f + sway, mn.y + py);
			Glow(dl, p, c.R * size.x * 0.55f, c.C);
			Glow(dl, ImVec2(p.x + 140.0f, p.y - 90.0f), c.R * size.x * 0.30f, Alpha(c.C, 0.9f));
		}

		// Stars: three depths, each moves with the camera by its distance
		const float depth[3] = { 0.05f, 0.12f, 0.24f };
		const float tile = 420.0f;
		for (uint32_t layer = 0; layer < 3; layer++) {
			const float ox = m_Cam.x * depth[layer], oy = m_Cam.y * depth[layer] - m_Time * (layer + 1) * 0.8f;
			const int x0 = static_cast<int>(std::floor(ox / tile)), y0 = static_cast<int>(std::floor(oy / tile));
			const int nx = static_cast<int>(size.x / tile) + 2, ny = static_cast<int>(size.y / tile) + 2;
			for (int ty = y0; ty < y0 + ny; ty++) for (int tx = x0; tx < x0 + nx; tx++) {
				for (uint32_t s = 0; s < 16 - layer * 4; s++) {
					const uint32_t a = static_cast<uint32_t>(tx * 7919 + s), b = static_cast<uint32_t>(ty * 104729), k = layer * 31u;
					const ImVec2 p(mn.x + (tx + Hash01(a, b, k)) * tile - ox, mn.y + (ty + Hash01(a, b, k + 1)) * tile - oy);
					const float twinkle = 0.55f + 0.45f * std::sin(m_Time * (0.6f + Hash01(a, b, k + 2) * 2.2f) + Hash01(a, b, k + 3) * 6.28f);
					const float r = 0.7f + layer * 0.45f + Hash01(a, b, k + 4) * 0.8f;
					const float tint = Hash01(a, b, k + 5);
					const ImVec4 color = tint < 0.2f ? ImVec4(1.0f, 0.85f, 0.72f, 1) : tint < 0.4f ? ImVec4(0.72f, 0.84f, 1.0f, 1) : ImVec4(1, 1, 1, 1);
					dl->AddCircleFilled(p, r, U32(Alpha(color, twinkle * (0.35f + layer * 0.22f))), 6);
					if (layer == 2 && Hash01(a, b, k + 6) > 0.78f) Glow(dl, p, r * 9.0f, Alpha(color, twinkle * 0.20f));
				}
			}
		}

		// A shooting star from time to time
		const float cycle = 7.0f, phase = std::fmod(m_Time, cycle);
		if (phase < 0.9f) {
			const uint32_t k = static_cast<uint32_t>(m_Time / cycle);
			const float t = phase / 0.9f;
			const ImVec2 a(mn.x + (0.1f + 0.8f * Hash01(k, 1, 9)) * size.x, mn.y + 0.5f * Hash01(k, 2, 9) * size.y);
			const ImVec2 head(a.x + t * 520.0f, a.y + t * 210.0f);
			const float fade = std::sin(t * 3.14159f);
			for (int i = 0; i < 14; i++) {
				const float u0 = i / 14.0f * 150.0f, u1 = (i + 1) / 14.0f * 150.0f;
				dl->AddLine(ImVec2(head.x - u0 * 0.93f, head.y - u0 * 0.375f), ImVec2(head.x - u1 * 0.93f, head.y - u1 * 0.375f), U32(ImVec4(0.85f, 0.92f, 1.0f, fade * (1.0f - i / 14.0f) * 0.8f)), 2.0f);
			}
			Glow(dl, head, 14.0f, ImVec4(0.9f, 0.95f, 1.0f, fade * 0.8f));
		}
	}

	// ============================================================================
	// TREE
	// ============================================================================

	void VersionControlView::DrawTree(ImDrawList* dl, const ImVec2& mn, const ImVec2& mx, bool hovered) {
		const auto& commits = m_State.Commits;
		const int n = static_cast<int>(commits.size());
		const double now = Now();

		// The planet it grows from
		{
			const float radius = 1500.0f;
			const ImVec2 center = ToScreen(ImVec2(0.0f, radius + 150.0f));
			const float r = radius * m_Zoom;
			if (center.y - r < mx.y + 400.0f) {
				for (int i = 10; i >= 1; i--) dl->AddCircle(center, r + i * 9.0f * m_Zoom, U32(ImVec4(0.36f, 0.62f, 1.0f, 0.11f * (1.0f - i / 11.0f))), 160, 10.0f * m_Zoom);
				dl->AddCircleFilled(center, r, IM_COL32(10, 16, 34, 255), 200);
				dl->AddCircle(center, r, U32(ImVec4(0.52f, 0.76f, 1.0f, 0.75f)), 200, 2.5f);
				for (int i = 1; i <= 8; i++) dl->AddCircle(center, r - i * 14.0f * m_Zoom, U32(ImVec4(0.26f, 0.46f, 0.86f, 0.20f * (1.0f - i / 9.0f))), 160, 14.0f * m_Zoom);
				// City lights on the dark side
				for (uint32_t i = 0; i < 90; i++) {
					const float a = -1.5708f + (Hash01(i, 3, 5) - 0.5f) * 1.1f, d = r - (20.0f + Hash01(i, 4, 5) * 300.0f) * m_Zoom;
					const ImVec2 p(center.x + std::cos(a) * d, center.y + std::sin(a) * d);
					if (p.x > mn.x && p.x < mx.x && p.y > mn.y && p.y < mx.y) dl->AddCircleFilled(p, std::max(0.8f, 1.8f * m_Zoom), U32(ImVec4(1.0f, 0.82f, 0.50f, 0.20f + 0.5f * Hash01(i, 6, 5))), 6);
				}
				const ImVec2 base = ToScreen(ImVec2(0.0f, 150.0f));
				Glow(dl, base, 230.0f * m_Zoom, ImVec4(1.0f, 0.66f, 0.30f, 0.50f));
			}
		}
		if (n == 0) return;

		// ---- Boughs ----
		auto bough = [&](const ImVec2& fromW, const ImVec2& toW, const ImVec4& color, float width, float grow, uint32_t seed, float alpha) {
			if (grow <= 0.0f) return;
			const ImVec2 a = ToScreen(fromW), d = ToScreen(toW);
			if (std::max(a.y, d.y) < mn.y - 60.0f || std::min(a.y, d.y) > mx.y + 60.0f) return;
			const float h = (a.y - d.y) * 0.5f;
			const ImVec2 b(a.x, a.y - h), c(d.x, d.y + h);
			const int segments = 28;
			ImVec2 points[segments + 1];
			const int count = std::max(1, static_cast<int>(segments * grow));
			for (int i = 0; i <= count; i++) points[i] = Bezier(a, b, c, d, grow * i / count);
			const float w = std::max(width * m_Zoom, 1.0f);
			dl->AddPolyline(points, count + 1, U32(Alpha(color, 0.07f * alpha)), 0, w * 5.0f);
			dl->AddPolyline(points, count + 1, U32(Alpha(color, 0.16f * alpha)), 0, w * 2.6f);
			dl->AddPolyline(points, count + 1, U32(Alpha(color, 0.85f * alpha)), 0, w);
			dl->AddPolyline(points, count + 1, U32(Alpha(Mix(color, ImVec4(1, 1, 1, 1), 0.65f), 0.8f * alpha)), 0, std::max(w * 0.32f, 1.0f));
			// Sap: light going up
			if (grow >= 1.0f && alpha > 0.5f) {
				for (int k = 0; k < 2; k++) {
					const float t = std::fmod(m_Time * 0.22f + Hash01(seed, 1, 1) + k * 0.5f, 1.0f);
					Glow(dl, Bezier(a, b, c, d, t), std::max(w * 3.0f, 5.0f), Alpha(Mix(color, ImVec4(1, 1, 1, 1), 0.5f), 0.7f * std::sin(t * 3.14159f)));
				}
			}
			else if (grow < 1.0f) Glow(dl, points[count], std::max(w * 6.0f, 12.0f), Alpha(color, 0.9f));   // growing tip
		};

		const ImVec2 base(0.0f, 150.0f);
		for (int i = n - 1; i >= 0; i--) {
			const float born = static_cast<float>(now - m_Born[commits[i].Hash]);
			const float grow = std::clamp(born / 0.5f, 0.0f, 1.0f);
			const int row = n - 1 - i;
			const float thickness = 4.0f + 7.0f * (1.0f - std::min(row / static_cast<float>(std::max(n, 12)), 1.0f));
			if (commits[i].Parents.empty()) { bough(base, m_Placed[i].Pos, LaneColor(m_Placed[i].Lane), 12.0f, grow, 0, 1.0f); continue; }
			for (size_t p = 0; p < commits[i].Parents.size(); p++) {
				auto it = m_Index.find(commits[i].Parents[p]);
				if (it == m_Index.end()) continue;
				const int parent = it->second;
				const int lane = p == 0 ? m_Placed[i].Lane : m_Placed[parent].Lane;
				const float w = lane == 0 ? thickness : thickness * 0.55f;
				bough(m_Placed[parent].Pos, m_Placed[i].Pos, LaneColor(lane), p == 0 ? w : w * 0.6f, grow, static_cast<uint32_t>(i * 3 + p), p == 0 ? 1.0f : 0.75f);
			}
		}

		// ---- Commits ----
		const ImVec2 mouse = ImGui::GetIO().MousePos;
		int hot = -1;
		for (int i = n - 1; i >= 0; i--) {
			const ImVec2 s = ToScreen(m_Placed[i].Pos);
			const float ex = (kCardW * 0.5f + 60.0f) * m_Zoom + 20.0f, ey = (kCardH * 0.5f + 90.0f) * m_Zoom + 20.0f;
			if (s.x < mn.x - ex || s.x > mx.x + ex || s.y < mn.y - ey || s.y > mx.y + ey) continue;
			const bool distant = m_Zoom < 0.36f;
			const float hx = distant ? 16.0f : kCardW * 0.5f * m_Zoom, hy = distant ? 16.0f : kCardH * 0.5f * m_Zoom;
			if (hovered && std::abs(mouse.x - s.x) <= hx && std::abs(mouse.y - s.y) <= hy) hot = i;
		}
		for (int i = n - 1; i >= 0; i--) {
			const ImVec2 s = ToScreen(m_Placed[i].Pos);
			const float ex = (kCardW * 0.5f + 60.0f) * m_Zoom + 20.0f, ey = (kCardH * 0.5f + 90.0f) * m_Zoom + 20.0f;
			if (s.x < mn.x - ex || s.x > mx.x + ex || s.y < mn.y - ey || s.y > mx.y + ey) continue;
			DrawCommit(dl, i, i == hot);
		}

		if (hot >= 0) {
			ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
			if (ImGui::IsMouseReleased(ImGuiMouseButton_Left) && ImGui::GetMouseDragDelta(ImGuiMouseButton_Left, 5.0f).x == 0.0f && ImGui::GetMouseDragDelta(ImGuiMouseButton_Left, 5.0f).y == 0.0f)
				m_SelectedHash = commits[hot].Hash;
			if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) { m_CamTarget = ImVec2(m_Placed[hot].Pos.x, m_Placed[hot].Pos.y + 40.0f); m_ZoomTarget = 1.25f; }
			if (ImGui::IsMouseReleased(ImGuiMouseButton_Right)) { m_SelectedHash = commits[hot].Hash; ImGui::OpenPopup("##commitmenu"); }
		}
		else if (hovered && ImGui::IsMouseReleased(ImGuiMouseButton_Left) && ImGui::GetMouseDragDelta(ImGuiMouseButton_Left, 5.0f).x == 0.0f && ImGui::GetMouseDragDelta(ImGuiMouseButton_Left, 5.0f).y == 0.0f)
			m_SelectedHash.clear();
	}

	void VersionControlView::DrawCommit(ImDrawList* dl, int i, bool hovered) {
		const GitCommit& c = m_State.Commits[i];
		const float pop = BornScale(c.Hash);
		if (pop <= 0.01f) return;
		const float z = m_Zoom * pop;
		ImVec2 s = ToScreen(m_Placed[i].Pos);
		s.y += std::sin(m_Time * 0.8f + i * 1.3f) * 3.0f * m_Zoom;     // floating
		const ImVec4 color = LaneColor(m_Placed[i].Lane);
		const bool selected = c.Hash == m_SelectedHash;
		ImFont* bold = ImGuiLayer::Fonts().SemiBold;
		ImFont* font = ImGuiLayer::Fonts().Regular;
		const float pulse = 0.5f + 0.5f * std::sin(m_Time * 2.4f);

		// ---- Far away: a star ----
		if (m_Zoom < 0.36f) {
			const float r = (c.Head ? 9.0f : 6.0f) * pop * (hovered ? 1.35f : 1.0f);
			Glow(dl, s, r * (c.Head ? 5.5f + pulse : 4.0f), Alpha(color, 0.75f));
			dl->AddCircleFilled(s, r, U32(Mix(color, ImVec4(1, 1, 1, 1), 0.45f)), 24);
			if (selected || c.Head) dl->AddCircle(s, r + 4.0f, IM_COL32_WHITE, 32, 1.6f);
			if (hovered || selected || (!c.Branches.empty() && m_Zoom > 0.14f)) {
				const std::string text = !c.Branches.empty() && !hovered ? c.Branches[0] : c.Subject;
				Text(dl, bold, 14.0f, ImVec2(s.x + r + 10.0f, s.y - 8.0f), U32(ImVec4(1, 1, 1, 0.92f)), text.c_str());
			}
			return;
		}

		// ---- Picture ----
		const ImVec2 half(kCardW * 0.5f * z, kCardH * 0.5f * z);
		const ImVec2 a(s.x - half.x, s.y - half.y), b(s.x + half.x, s.y + half.y);
		const float rounding = 12.0f * z;
		Glow(dl, s, kCardW * 0.95f * z, Alpha(color, c.Head ? 0.34f + 0.14f * pulse : hovered || selected ? 0.36f : 0.18f));
		dl->AddRectFilled(ImVec2(a.x - 3, a.y - 3), ImVec2(b.x + 3, b.y + 3), IM_COL32(8, 10, 20, 255), rounding + 2.0f);

		Cover& cover = CoverOf(c.Hash);
		if (cover.Texture) {
			// Cover-fit (textures are stored bottom up)
			const float image = static_cast<float>(cover.Texture->GetWidth()) / std::max(1u, cover.Texture->GetHeight()), box = kCardW / kCardH;
			ImVec2 uv0(0, 0), uv1(1, 1);
			if (image > box) { const float f = box / image; uv0.x = 0.5f - f * 0.5f; uv1.x = 0.5f + f * 0.5f; }
			else { const float f = image / box; uv0.y = 0.5f - f * 0.5f; uv1.y = 0.5f + f * 0.5f; }
			dl->AddImageRounded((ImTextureID)(intptr_t)cover.Texture->GetRendererID(), a, b, ImVec2(uv0.x, 1.0f - uv0.y), ImVec2(uv1.x, 1.0f - uv1.y), IM_COL32_WHITE, rounding);
		}
		else {
			// No picture: a little world of its own color
			dl->AddRectFilled(a, b, U32(ImVec4(color.x * 0.10f, color.y * 0.10f, color.z * 0.14f + 0.03f, 1.0f)), rounding);
			dl->PushClipRect(a, b, true);
			const float r = 44.0f * z;
			Glow(dl, s, r * 2.6f, Alpha(color, 0.5f));
			dl->AddCircleFilled(s, r, U32(ImVec4(color.x * 0.50f, color.y * 0.50f, color.z * 0.55f, 1.0f)), 48);
			Glow(dl, ImVec2(s.x - r * 0.35f, s.y - r * 0.35f), r * 0.95f, Alpha(Mix(color, ImVec4(1, 1, 1, 1), 0.5f), 0.75f));
			dl->AddEllipse(s, ImVec2(r * 1.75f, r * 0.42f), U32(Alpha(Mix(color, ImVec4(1, 1, 1, 1), 0.4f), 0.75f)), -0.35f, 48, std::max(1.0f, 2.2f * z));
			dl->PopClipRect();
			if (cover.Status == Cover::State::Loading) {
				const float t = m_Time * 5.0f;
				dl->PathArcTo(s, 16.0f * z, t, t + 4.2f, 24);
				dl->PathStroke(IM_COL32(255, 255, 255, 200), 0, 2.0f);
			}
		}
		// Soft shade at the bottom, the hash on it
		dl->AddRectFilledMultiColor(ImVec2(a.x + rounding * 0.5f, b.y - 34.0f * z), ImVec2(b.x - rounding * 0.5f, b.y - 2.0f), IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 170), IM_COL32(0, 0, 0, 170));
		Text(dl, ImGuiLayer::Fonts().Mono, 11.5f * z, ImVec2(a.x + 10.0f * z, b.y - 19.0f * z), U32(ImVec4(1, 1, 1, 0.75f)), c.Hash.substr(0, 7).c_str());
		if (c.Parents.size() > 1) Text(dl, font, 11.5f * z, ImVec2(b.x - 48.0f * z, b.y - 19.0f * z), U32(ImVec4(1, 1, 1, 0.75f)), "merge");
		dl->AddRect(a, b, U32(selected ? ImVec4(1, 1, 1, 1) : Alpha(color, hovered ? 1.0f : 0.75f)), rounding, 0, (selected ? 3.0f : 2.0f) * std::max(z, 0.6f));

		// ---- HEAD: orbits ----
		if (c.Head) {
			const ImVec2 orbit(half.x + 34.0f * z, half.y + 26.0f * z);
			dl->AddEllipse(s, orbit, U32(Alpha(color, 0.28f)), 0.0f, 80, 1.2f);
			for (int k = 0; k < 3; k++) {
				const float t = m_Time * 0.9f + k * 2.094f;
				const ImVec2 p(s.x + std::cos(t) * orbit.x, s.y + std::sin(t) * orbit.y);
				Glow(dl, p, 14.0f * z, Alpha(color, 0.9f));
				dl->AddCircleFilled(p, 3.2f * z, IM_COL32_WHITE, 12);
			}
		}

		// ---- Labels: branches and tags ----
		float x = a.x;
		auto pill = [&](const std::string& text, const ImVec4& tint, bool filled) {
			const float size = 12.5f * z;
			const float w = Measure(bold, size, 0.0f, text.c_str()).x + 16.0f * z, h = 20.0f * z;
			const ImVec2 p(x, a.y - h - 6.0f * z);
			dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), U32(filled ? tint : ImVec4(tint.x * 0.22f, tint.y * 0.22f, tint.z * 0.26f, 0.95f)), h * 0.5f);
			dl->AddRect(p, ImVec2(p.x + w, p.y + h), U32(tint), h * 0.5f, 0, 1.2f);
			Text(dl, bold, size, ImVec2(p.x + 8.0f * z, p.y + (h - size) * 0.5f), filled ? IM_COL32(12, 12, 18, 255) : U32(Mix(tint, ImVec4(1, 1, 1, 1), 0.4f)), text.c_str());
			x += w + 5.0f * z;
		};
		for (const std::string& branch : c.Branches) pill(branch, color, branch == m_State.Branch);
		for (const std::string& branch : c.RemoteBranches) pill(branch, ImVec4(0.62f, 0.68f, 0.78f, 1.0f), false);
		for (const std::string& tag : c.Tags) pill(tag, ImVec4(1.0f, 0.84f, 0.36f, 1.0f), false);

		// ---- Message below ----
		const float wrap = kCardW * z;
		const float size = 15.5f * z;
		std::string subject = c.Subject.empty() ? "(no message)" : c.Subject;
		if (subject.size() > 84) subject = subject.substr(0, 81) + "...";
		const ImVec2 ts = Measure(bold, size, wrap, subject.c_str());
		const std::string meta = c.Author + "  -  " + Ago(c.Time);
		const float ms = 12.5f * z;
		const ImVec2 mt = Measure(font, ms, 0.0f, meta.c_str());
		const ImVec2 tp(s.x - std::min(ts.x, wrap) * 0.5f, b.y + 13.0f * z);
		// Plate: the bough passes behind the text
		const float pw = std::max(std::min(ts.x, wrap), mt.x) * 0.5f + 12.0f * z;
		dl->AddRectFilled(ImVec2(s.x - pw, b.y + 8.0f * z), ImVec2(s.x + pw, tp.y + ts.y + ms + 9.0f * z), IM_COL32(7, 9, 20, 205), 8.0f * z);
		Text(dl, bold, size, tp, IM_COL32(246, 248, 255, 255), subject.c_str(), wrap);
		Text(dl, font, ms, ImVec2(s.x - mt.x * 0.5f, tp.y + ts.y + 3.0f * z), U32(ImVec4(0.70f, 0.76f, 0.90f, 0.9f)), meta.c_str());
	}

	// ============================================================================
	// DRAW
	// ============================================================================

	void VersionControlView::Draw() {
		Poll();
		const float dt = ImGui::GetIO().DeltaTime;
		m_Time += dt;
		const ImVec2 mn = ImGui::GetCursorScreenPos(), size = ImGui::GetContentRegionAvail();
		const ImVec2 mx(mn.x + size.x, mn.y + size.y);
		const bool right = Selected() != nullptr;
		const bool left = m_Loaded && m_State.Repository;
		m_Center = ImVec2((mn.x + (left ? kPanelL : 0.0f) + mx.x - (right ? kPanelR : 0.0f)) * 0.5f, (mn.y + mx.y) * 0.5f);

		// Camera
		const float k = 1.0f - std::exp(-dt * 4.5f);
		m_Cam = ImVec2(m_Cam.x + (m_CamTarget.x - m_Cam.x) * k, m_Cam.y + (m_CamTarget.y - m_Cam.y) * k);
		m_Zoom += (m_ZoomTarget - m_Zoom) * k;

		ImGui::SetNextItemAllowOverlap();
		ImGui::InvisibleButton("##space", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle | ImGuiButtonFlags_MouseButtonRight);
		const bool hovered = ImGui::IsItemHovered();
		if (ImGui::IsItemActive() && (ImGui::IsMouseDragging(ImGuiMouseButton_Left, 5.0f) || ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0f))) {
			const ImVec2 d = ImGui::GetIO().MouseDelta;
			m_CamTarget = ImVec2(m_CamTarget.x - d.x / m_Zoom, m_CamTarget.y - d.y / m_Zoom);
			m_Cam = ImVec2(m_Cam.x - d.x / m_Zoom, m_Cam.y - d.y / m_Zoom);
		}
		if (hovered && ImGui::GetIO().MouseWheel != 0.0f) {
			// Towards the mouse
			const ImVec2 mouse = ImGui::GetIO().MousePos;
			const float before = m_ZoomTarget;
			m_ZoomTarget = std::clamp(m_ZoomTarget * std::pow(1.16f, ImGui::GetIO().MouseWheel), 0.06f, 2.0f);
			m_CamTarget = ImVec2(m_CamTarget.x + (mouse.x - m_Center.x) * (1.0f / before - 1.0f / m_ZoomTarget), m_CamTarget.y + (mouse.y - m_Center.y) * (1.0f / before - 1.0f / m_ZoomTarget));
		}

		ImDrawList* dl = ImGui::GetWindowDrawList();
		dl->PushClipRect(mn, mx, true);
		DrawSpace(dl, mn, mx);
		if (m_Loaded && m_State.Repository) DrawTree(dl, mn, mx, hovered);
		dl->PopClipRect();

		if (ImGui::BeginPopup("##commitmenu")) {
			auto it = m_Index.find(m_SelectedHash);
			if (it != m_Index.end()) CommitMenu(it->second);
			ImGui::EndPopup();
		}

		if (!GitRepository::IsAvailable()) {
			const ImVec2 c(m_Center.x - 230.0f, m_Center.y - 60.0f);
			BeginGlass("##nogit", c, ImVec2(460.0f, 120.0f));
			Title("Git is not installed");
			ImGui::TextWrapped("The version control of Lunex is git itself. Install it from git-scm.com and open the launcher again.");
			EndGlass();
			return;
		}
		if (m_Loaded && !m_State.Repository) DrawSetup(mn, mx);
		if (left) {
			DrawWorkPanel(ImVec2(mn.x + 14.0f, mn.y + 14.0f), size.y - 28.0f);
			if (right) DrawDetailsPanel(ImVec2(mx.x - 14.0f, mx.y), size.y - 28.0f, mn.y + 14.0f);
			// Navigation
			ImGui::SetCursorScreenPos(ImVec2(mn.x + kPanelL + 14.0f, mx.y - 46.0f));
			if (Button("Go to HEAD", ButtonVariant::Default, ButtonSize::Medium, Size(110.0f, 30.0f))) FocusHead(false);
			ImGui::SameLine(0.0f, 6.0f);
			if (Button("Whole tree", ButtonVariant::Default, ButtonSize::Medium, Size(110.0f, 30.0f)) && !m_Placed.empty()) {
				float x0 = 1e9f, x1 = -1e9f;
				for (const Placed& p : m_Placed) { x0 = std::min(x0, p.Pos.x); x1 = std::max(x1, p.Pos.x); }
				const float h = static_cast<float>(m_Placed.size()) * kRow + 300.0f;
				m_ZoomTarget = std::clamp(std::min(size.y / h, (size.x - kPanelL - 80.0f) / (x1 - x0 + 420.0f)), 0.06f, 1.0f);
				m_CamTarget = ImVec2((x0 + x1) * 0.5f, -static_cast<float>(m_Placed.size() - 1) * kRow * 0.5f + 60.0f);
			}
			ImGui::SameLine(0.0f, 10.0f);
			ImGui::AlignTextToFramePadding();
			ImGui::TextColored(ImVec4(0.62f, 0.70f, 0.88f, 0.8f), "Drag: move   Wheel: zoom   Double click: come closer   Right click: actions");
		}

		// Working / result
		if (m_Task || m_Reading.valid()) {
			const ImVec2 c(m_Center.x, mn.y + 40.0f);
			const float t = m_Time * 5.0f;
			dl->PathArcTo(c, 12.0f, t, t + 4.4f, 24);
			dl->PathStroke(U32(Colors::Primary().ToImVec4()), 0, 3.0f);
			if (m_Task) dl->AddText(ImVec2(c.x + 22.0f, c.y - 8.0f), IM_COL32(235, 240, 255, 255), (m_Task->Label + "...").c_str());
		}
		else if (!m_Status.empty()) {
			std::string text = m_Status.size() > 220 ? m_Status.substr(0, 217) + "..." : m_Status;
			std::replace(text.begin(), text.end(), '\n', ' ');
			const float wrap = std::max(260.0f, size.x - kPanelL - (right ? kPanelR : 0.0f) - 120.0f);
			const ImVec2 ts = ImGui::CalcTextSize(text.c_str(), nullptr, false, wrap);
			const ImVec2 p(m_Center.x - ts.x * 0.5f, mn.y + 26.0f);
			dl->AddRectFilled(ImVec2(p.x - 14, p.y - 8), ImVec2(p.x + ts.x + 14, p.y + ts.y + 8), IM_COL32(8, 10, 20, 225), 8.0f);
			dl->AddText(nullptr, 0.0f, p, m_StatusError ? IM_COL32(255, 140, 120, 255) : IM_COL32(140, 235, 160, 255), text.c_str(), nullptr, wrap);
		}
		DrawDialogs();
	}

	void VersionControlView::DrawSetup(const ImVec2& mn, const ImVec2& mx) {
		(void)mn; (void)mx;
		BeginGlass("##setup", ImVec2(m_Center.x - 250.0f, m_Center.y - 130.0f), ImVec2(500.0f, 250.0f));
		Title("Plant the tree of this project");
		ImGui::Spacing();
		ImGui::TextWrapped("%s is not under version control yet. A git repository is created in its folder: every commit keeps the whole project (assets included) with a picture, and any of them can be brought back.", m_Name.c_str());
		ImGui::Spacing();
		ImGui::BeginDisabled(!GitRepository::HasLFS());
		UI::Checkbox("Git LFS for models, textures and sounds", &m_UseLFS);
		ImGui::EndDisabled();
		ImGui::TextDisabled("Better for very big projects that go to a server. It can not be changed easily later.");
		ImGui::Spacing();
		ImGui::BeginDisabled(m_Task != nullptr);
		if (Button("Create repository", ButtonVariant::Primary, ButtonSize::Large, Size(-1.0f, 38.0f)))
			Run("Create repository", false, [lfs = m_UseLFS](GitRepository& r) { return r.Init(lfs); });
		ImGui::EndDisabled();
		EndGlass();
	}

	// ============================================================================
	// PANELS
	// ============================================================================

	void VersionControlView::DrawWorkPanel(const ImVec2& pos, float height) {
		BeginGlass("##work", pos, ImVec2(kPanelL, height));
		Title(m_Name.c_str());
		const bool busy = m_Task != nullptr;
		ImGui::BeginDisabled(busy);

		// ---- Branch ----
		ImGui::SetNextItemWidth(-42.0f);
		const std::string current = m_State.Branch.empty() ? "(detached) " + m_State.Head.substr(0, 7) : m_State.Branch;
		if (ImGui::BeginCombo("##branch", current.c_str())) {
			for (const std::string& b : m_State.Branches)
				if (ImGui::Selectable(b.c_str(), b == m_State.Branch) && b != m_State.Branch) Run("Change to " + b, true, [b](GitRepository& r) { return r.Checkout(b); });
			ImGui::EndCombo();
		}
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Change branch. Pending changes are committed first, so nothing is lost");
		ImGui::SameLine(0.0f, 4.0f);
		if (ImGui::Button("+", ImVec2(36.0f, 0.0f))) { m_Dialog = Dialog::Branch; m_OpenDialog = true; m_DialogHash = m_State.Head; m_Input[0] = 0; }
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("New branch from here");

		// ---- Remote ----
		if (m_State.Remote.empty()) {
			if (ImGui::SmallButton("Connect to a server (GitHub...)")) { m_Dialog = Dialog::Remote; m_OpenDialog = true; }
		}
		else {
			const float w = (ImGui::GetContentRegionAvail().x - 8.0f) / 3.0f;
			if (ImGui::Button("Fetch", ImVec2(w, 0))) Run("Fetch", false, [](GitRepository& r) { return r.Fetch(); });
			ImGui::SameLine(0.0f, 4.0f);
			if (ImGui::Button(m_State.Behind ? ("Pull  " + std::to_string(m_State.Behind)).c_str() : "Pull", ImVec2(w, 0))) Run("Pull", true, [](GitRepository& r) { return r.Pull(); });
			ImGui::SameLine(0.0f, 4.0f);
			if (ImGui::Button(m_State.Ahead ? ("Push  " + std::to_string(m_State.Ahead)).c_str() : "Push", ImVec2(w, 0))) Run("Push", false, [](GitRepository& r) { return r.Push(); });
			ImGui::TextDisabled("%s", m_State.Remote.size() > 44 ? ("..." + m_State.Remote.substr(m_State.Remote.size() - 41)).c_str() : m_State.Remote.c_str());
			if (ImGui::IsItemClicked()) { m_Dialog = Dialog::Remote; m_OpenDialog = true; }
		}

		// ---- Conflicts ----
		if (m_State.Merging) {
			ImGui::Spacing();
			ImGui::TextColored(StatusColor('U'), "Conflicts: choose a side for each file");
			int left = 0;
			for (const GitFile& f : m_State.Changes) {
				if (f.Status != 'U') continue;
				left++;
				ImGui::PushID(f.Path.c_str());
				ImGui::TextWrapped("%s", f.Path.c_str());
				if (ImGui::SmallButton("Mine")) Run("Keep mine", true, [p = f.Path](GitRepository& r) { return r.Resolve(p, true); });
				ImGui::SameLine();
				if (ImGui::SmallButton("Theirs")) Run("Take theirs", true, [p = f.Path](GitRepository& r) { return r.Resolve(p, false); });
				ImGui::PopID();
			}
			if (left == 0 && Button("Finish", ButtonVariant::Primary, ButtonSize::Medium, Size(120, 28))) Run("Finish", true, [](GitRepository& r) { return r.FinishMerge(); });
			if (ImGui::Button("Cancel it")) Run("Cancel", true, [](GitRepository& r) { return r.AbortMerge(); });
		}

		// ---- Changes ----
		ImGui::Spacing();
		const int changes = static_cast<int>(m_State.Changes.size());
		Title(changes ? (std::to_string(changes) + (changes == 1 ? " change" : " changes")).c_str() : "Nothing to commit");
		ImGui::SameLine(ImGui::GetContentRegionAvail().x - 46.0f);
		if (ImGui::SmallButton("Refresh")) Refresh();
		const float commitH = 178.0f;
		ImGui::BeginChild("##changes", ImVec2(0.0f, std::max(60.0f, ImGui::GetContentRegionAvail().y - commitH)));
		ImGuiListClipper clipper;
		clipper.Begin(changes);
		while (clipper.Step()) for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++) {
			const GitFile& f = m_State.Changes[i];
			ImGui::PushID(i);
			bool take = !m_Excluded.count(f.Path);
			if (UI::Checkbox("##take", &take)) { if (take) m_Excluded.erase(f.Path); else m_Excluded.insert(f.Path); }
			ImGui::SameLine(0.0f, 6.0f);
			ImGui::TextColored(StatusColor(f.Status), "%c", f.Status == '?' ? '+' : f.Status);
			ImGui::SameLine(0.0f, 6.0f);
			const std::string name = std::filesystem::path(f.Path).filename().string();
			ImGui::TextUnformatted(name.c_str());
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", f.Path.c_str());
			if (ImGui::BeginPopupContextItem("##file")) {
				if (ImGui::MenuItem("Discard this change")) { m_Dialog = Dialog::Discard; m_OpenDialog = true; m_DialogName = f.Path; }
				ImGui::EndPopup();
			}
			ImGui::PopID();
		}
		ImGui::EndChild();

		// ---- Commit ----
		if (!UnsavedHint.empty()) ImGui::TextColored(ImVec4(0.96f, 0.80f, 0.40f, 1.0f), "%s", UnsavedHint.c_str());
		ImGui::InputTextMultiline("##message", m_Message, sizeof(m_Message), ImVec2(-FLT_MIN, 70.0f));
		if (!m_Message[0] && !ImGui::IsItemActive()) {
			const ImVec2 p = ImGui::GetItemRectMin();
			ImGui::GetWindowDrawList()->AddText(ImVec2(p.x + 9.0f, p.y + 6.0f), ImGui::GetColorU32(ImGuiCol_TextDisabled), "What changed?");
		}
		ImGui::BeginDisabled(changes == 0 || !m_Message[0] || m_State.Merging);
		if (Button(("Commit to " + current).c_str(), ButtonVariant::Primary, ButtonSize::Large, Size(-1.0f, 38.0f))) {
			std::vector<std::string> exclude(m_Excluded.begin(), m_Excluded.end());
			Run("Commit", false, [message = std::string(m_Message), exclude](GitRepository& r) { return r.Commit(message, exclude); },
				[this](const GitResult& r) { if (r.Ok()) { m_Message[0] = 0; m_Excluded.clear(); } });
		}
		ImGui::EndDisabled();
		ImGui::EndDisabled();
		EndGlass();
	}

	void VersionControlView::DrawDetailsPanel(const ImVec2& corner, float height, float top) {
		const GitCommit* c = Selected();
		if (!c) return;
		BeginGlass("##details", ImVec2(corner.x - kPanelR, top), ImVec2(kPanelR, height));
		const ImVec4 color = LaneColor(m_Placed[m_Index[c->Hash]].Lane);

		const float w = ImGui::GetContentRegionAvail().x, h = w * kCardH / kCardW;
		const ImVec2 p = ImGui::GetCursorScreenPos();
		ImDrawList* dl = ImGui::GetWindowDrawList();
		dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), IM_COL32(6, 8, 16, 255), 8.0f);
		if (Cover& cover = CoverOf(c->Hash); cover.Texture) dl->AddImageRounded((ImTextureID)(intptr_t)cover.Texture->GetRendererID(), p, ImVec2(p.x + w, p.y + h), ImVec2(0, 1), ImVec2(1, 0), IM_COL32_WHITE, 8.0f);
		dl->AddRect(p, ImVec2(p.x + w, p.y + h), U32(color), 8.0f, 0, 1.5f);
		ImGui::Dummy(ImVec2(w, h + 4.0f));

		ImGui::PushFont(ImGuiLayer::Fonts().SemiBold, 18.0f);
		ImGui::TextWrapped("%s", c->Subject.empty() ? "(no message)" : c->Subject.c_str());
		ImGui::PopFont();
		if (!c->Body.empty()) ImGui::TextWrapped("%s", c->Body.c_str());
		ImGui::TextDisabled("%s", c->Author.c_str());
		ImGui::TextDisabled("%s", Date(c->Time).c_str());
		ImGui::PushFont(ImGuiLayer::Fonts().Mono, 0.0f);
		ImGui::TextColored(color, "%s", c->Hash.substr(0, 10).c_str());
		ImGui::PopFont();
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Click to copy");
		if (ImGui::IsItemClicked()) ImGui::SetClipboardText(c->Hash.c_str());

		ImGui::Spacing();
		ImGui::BeginDisabled(m_Task != nullptr);
		if (!c->Head && Button("Restore the project to this commit", ButtonVariant::Primary, ButtonSize::Large, Size(-1.0f, 34.0f))) { m_Dialog = Dialog::Restore; m_OpenDialog = true; m_DialogHash = c->Hash; m_DialogName = c->Subject; }
		if (Button("Actions...", ButtonVariant::Default, ButtonSize::Medium, Size(-1.0f, 28.0f))) ImGui::OpenPopup("##actions");
		if (ImGui::BeginPopup("##actions")) { CommitMenu(m_Index[c->Hash]); ImGui::EndPopup(); }
		ImGui::EndDisabled();

		ImGui::Spacing();
		Title(m_FilesFuture.valid() ? "Files" : (std::to_string(m_Files.size()) + (m_Files.size() == 1 ? " file" : " files")).c_str());
		ImGui::BeginChild("##files");
		ImGuiListClipper clipper;
		clipper.Begin(static_cast<int>(m_Files.size()));
		while (clipper.Step()) for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++) {
			const GitFile& f = m_Files[i];
			ImGui::PushID(i);
			ImGui::TextColored(StatusColor(f.Status), "%c", f.Status);
			ImGui::SameLine(0.0f, 8.0f);
			ImGui::Selectable(f.Path.c_str());
			if (ImGui::IsItemHovered()) ImGui::SetTooltip(f.OldPath.empty() ? "Right click to bring this version back" : "from %s", f.OldPath.c_str());
			if (f.Status != 'D' && ImGui::BeginPopupContextItem("##fileactions")) {
				if (ImGui::MenuItem("Bring this version of the file back")) Run("Restore " + std::filesystem::path(f.Path).filename().string(), true, [hash = c->Hash, path = f.Path](GitRepository& r) { return r.RestoreFile(hash, path); });
				ImGui::EndPopup();
			}
			ImGui::PopID();
		}
		ImGui::EndChild();
		EndGlass();
	}

	void VersionControlView::CommitMenu(int index) {
		const GitCommit c = m_State.Commits[index];
		ImGui::BeginDisabled(m_Task != nullptr);
		ImGui::TextDisabled("%s  %s", c.Hash.substr(0, 7).c_str(), c.Subject.size() > 40 ? (c.Subject.substr(0, 37) + "...").c_str() : c.Subject.c_str());
		ImGui::Separator();
		if (ImGui::MenuItem("Restore the project to this commit", nullptr, false, !c.Head)) { m_Dialog = Dialog::Restore; m_OpenDialog = true; m_DialogHash = c.Hash; m_DialogName = c.Subject; }
		if (ImGui::MenuItem("New branch from here...")) { m_Dialog = Dialog::Branch; m_OpenDialog = true; m_DialogHash = c.Hash; m_Input[0] = 0; }
		if (ImGui::MenuItem("New tag here...")) { m_Dialog = Dialog::Tag; m_OpenDialog = true; m_DialogHash = c.Hash; m_Input[0] = 0; }
		for (const std::string& b : c.Branches) {
			ImGui::Separator();
			ImGui::PushID(b.c_str());
			if (b != m_State.Branch) {
				if (ImGui::MenuItem(("Change to " + b).c_str())) Run("Change to " + b, true, [b](GitRepository& r) { return r.Checkout(b); });
				if (ImGui::MenuItem(("Merge " + b + " into " + m_State.Branch).c_str(), nullptr, false, !m_State.Branch.empty())) Run("Merge " + b, true, [b](GitRepository& r) { return r.Merge(b); });
			}
			if (ImGui::MenuItem(("Rename " + b + "...").c_str())) { m_Dialog = Dialog::Rename; m_OpenDialog = true; m_DialogName = b; strncpy_s(m_Input, b.c_str(), sizeof(m_Input) - 1); }
			if (b != m_State.Branch && ImGui::MenuItem(("Delete " + b + "...").c_str())) { m_Dialog = Dialog::DeleteBranch; m_OpenDialog = true; m_DialogName = b; }
			ImGui::PopID();
		}
		for (const std::string& t : c.Tags) if (ImGui::MenuItem(("Delete tag " + t).c_str())) Run("Delete tag", false, [t](GitRepository& r) { return r.DeleteTag(t); });
		ImGui::Separator();
		if (ImGui::MenuItem("Undo this commit (revert)")) Run("Revert", true, [hash = c.Hash](GitRepository& r) { return r.Revert(hash); });
		if (ImGui::MenuItem("Bring only this commit here (cherry-pick)", nullptr, false, !c.Head)) Run("Cherry-pick", true, [hash = c.Hash](GitRepository& r) { return r.CherryPick(hash); });
		ImGui::Separator();
		if (ImGui::MenuItem("Copy hash")) ImGui::SetClipboardText(c.Hash.c_str());
		ImGui::EndDisabled();
	}

	void VersionControlView::DrawDialogs() {
		if (m_OpenDialog) { m_OpenDialog = false; ImGui::OpenPopup("Version control###vcdialog"); }
		ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
		if (!ImGui::BeginPopupModal("Version control###vcdialog", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
		bool accept = false;
		const char* label = "OK";
		auto input = [&](const char* hint) {
			if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
			ImGui::SetNextItemWidth(380.0f);
			accept |= ImGui::InputTextWithHint("##input", hint, m_Input, sizeof(m_Input), ImGuiInputTextFlags_EnterReturnsTrue);
		};
		switch (m_Dialog) {
			case Dialog::Branch: Title("New branch"); input("name, for example: feature/boss"); label = "Create"; break;
			case Dialog::Rename: Title(("Rename " + m_DialogName).c_str()); input("new name"); label = "Rename"; break;
			case Dialog::Tag: Title("New tag"); input("name, for example: v1.0"); label = "Create"; break;
			case Dialog::DeleteBranch: Title(("Delete the branch " + m_DialogName + "?").c_str()); ImGui::TextDisabled("Its commits have to be in another branch, or git refuses."); label = "Delete"; break;
			case Dialog::Discard: Title("Discard this change?"); ImGui::TextUnformatted(m_DialogName.c_str()); ImGui::TextColored(ImVec4(0.95f, 0.55f, 0.45f, 1.0f), "The file goes back to the last commit. This can not be undone."); label = "Discard"; break;
			case Dialog::Remote:
				Title("Server of the project");
				ImGui::SetNextItemWidth(460.0f);
				accept |= ImGui::InputTextWithHint("##url", "https://github.com/you/project.git", m_RemoteUrl, sizeof(m_RemoteUrl), ImGuiInputTextFlags_EnterReturnsTrue);
				ImGui::TextDisabled("Create the empty repository there first. Git asks for your account when it needs it.");
				label = "Save";
				break;
			case Dialog::Restore:
				Title("Restore the whole project?");
				ImGui::TextWrapped("\"%s\"", m_DialogName.c_str());
				ImGui::TextDisabled("Every file goes back to how it was. What you have now is committed first and");
				ImGui::TextDisabled("the restored project becomes a new commit, so nothing is lost.");
				label = "Restore";
				break;
			default: break;
		}
		ImGui::Spacing();
		const bool named = m_Dialog == Dialog::Branch || m_Dialog == Dialog::Rename || m_Dialog == Dialog::Tag;
		ImGui::BeginDisabled((named && !m_Input[0]) || m_Task != nullptr);
		if (Button(label, ButtonVariant::Primary, ButtonSize::Medium, Size(130, 30))) accept = true;
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (Button("Cancel", ButtonVariant::Default, ButtonSize::Medium, Size(110, 30)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::CloseCurrentPopup();
		if (accept && !(named && !m_Input[0]) && !m_Task) {
			const std::string text = m_Input, name = m_DialogName, hash = m_DialogHash, url = m_RemoteUrl;
			switch (m_Dialog) {
				case Dialog::Branch: Run("New branch " + text, true, [text, hash](GitRepository& r) { return r.CreateBranch(text, hash, true); }); break;
				case Dialog::Rename: Run("Rename", false, [text, name](GitRepository& r) { return r.RenameBranch(name, text); }); break;
				case Dialog::Tag: Run("Tag " + text, false, [text, hash](GitRepository& r) { return r.Tag(text, hash); }); break;
				case Dialog::DeleteBranch: Run("Delete " + name, false, [name](GitRepository& r) { return r.DeleteBranch(name); }); break;
				case Dialog::Discard: Run("Discard", true, [name](GitRepository& r) { return r.Discard({ name }); }); break;
				case Dialog::Remote: Run("Server", false, [url](GitRepository& r) { return r.SetRemote(url); }); break;
				case Dialog::Restore: Run("Restore", true, [hash, name](GitRepository& r) { return r.RestoreProject(hash, name); }); break;
				default: break;
			}
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}

}
