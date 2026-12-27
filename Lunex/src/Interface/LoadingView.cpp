#include "stpch.h"
#include "LoadingView.h"

#include "ImGui/ImGuiLayer.h"
#include "Interface/UIText.h"
#include "Project/Project.h"
#include "Renderer/Texture.h"
#include "Scene/Scene.h"
#include "Scene/Serialization/SceneReader.h"
#include "Scene/Systems/UISystem.h"

#include <imgui.h>

#include <cctype>
#include <cmath>
#include <sstream>

namespace Lunex {

	namespace {
		ImU32 Tint(const glm::vec3& color, float alpha) { return ImGui::ColorConvertFloat4ToU32(ImVec4(color.r, color.g, color.b, alpha)); }

		// "Compiling shaders" is translated with "loading.compiling_shaders"
		std::string Translated(const std::string& stage) {
			std::string key = "loading.";
			for (const char c : stage) key += c == ' ' ? '_' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			return Localization::Has(key) ? Localization::Get(key) : stage;
		}

		std::string TipAt(const LoadingScreenConfig& config, float seconds) {
			std::vector<std::string> tips;
			std::istringstream lines(config.Tips);
			for (std::string line; std::getline(lines, line);) {
				while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back()))) line.pop_back();
				if (!line.empty()) tips.push_back(line);
			}
			if (tips.empty()) return {};
			// Another one first each time a loading screen is shown
			static size_t s_First = 0;
			static float s_Last = 0.0f;
			if (seconds < s_Last) s_First++;
			s_Last = seconds;
			return tips[(s_First + static_cast<size_t>(seconds / std::max(config.TipSeconds, 0.5f))) % tips.size()];
		}

		struct Pen {
			ImDrawList* List;
			float Unit;   // pixels of one of a screen of 1080 lines

			glm::vec2 Measure(ImFont* font, float size, const std::string& text, float wrap = 0.0f) const {
				const ImVec2 s = font->CalcTextSizeA(size * Unit, FLT_MAX, wrap, text.c_str());
				return { s.x, s.y };
			}
			// x: 0 its left, 0.5 its middle, 1 its right is there
			void Text(ImFont* font, float size, glm::vec2 at, float x, ImU32 color, const std::string& text, float wrap = 0.0f) const {
				if (text.empty()) return;
				at.x -= Measure(font, size, text, wrap).x * x;
				List->AddText(font, size * Unit, ImVec2(at.x + Unit, at.y + Unit), IM_COL32(0, 0, 0, 140), text.c_str(), nullptr, wrap);
				List->AddText(font, size * Unit, ImVec2(at.x, at.y), color, text.c_str(), nullptr, wrap);
			}
			void Bar(const glm::vec2& min, float width, float progress, const glm::vec3& color, float seconds) const {
				const float height = std::max(5.0f * Unit, 1.0f);
				const ImVec2 a(min.x, min.y), b(min.x + width, min.y + height), filled(min.x + width * std::clamp(progress, 0.0f, 1.0f), b.y);
				List->AddRectFilled(a, b, IM_COL32(255, 255, 255, 40), height * 0.5f);
				if (filled.x - a.x < height) return;
				List->AddRectFilled(a, filled, Tint(color, 1.0f), height * 0.5f);
				// A light along it: alive even while one step takes long
				const float half = 70.0f * Unit, at = a.x - half + (filled.x - a.x + half * 2.0f) * std::fmod(seconds * 0.6f, 1.0f);
				const ImU32 none = IM_COL32(255, 255, 255, 0), glow = IM_COL32(255, 255, 255, 110);
				List->PushClipRect(a, filled, true);
				List->AddRectFilledMultiColor(ImVec2(at - half, a.y), ImVec2(at, b.y), none, glow, glow, none);
				List->AddRectFilledMultiColor(ImVec2(at, a.y), ImVec2(at + half, b.y), glow, none, none, glow);
				List->PopClipRect();
			}
			void Ring(const glm::vec2& center, float radius, float progress, const glm::vec3& color, float seconds) const {
				const float turn = seconds * 4.0f, arc = 0.6f + 5.4f * std::clamp(progress, 0.0f, 1.0f);
				List->AddCircle(ImVec2(center.x, center.y), radius * Unit, IM_COL32(255, 255, 255, 40), 48, 3.0f * Unit);
				List->PathArcTo(ImVec2(center.x, center.y), radius * Unit, turn, turn + arc, 48);
				List->PathStroke(Tint(color, 1.0f), 0, 3.0f * Unit);
			}
		};
	}

	LoadingScreenConfig& LoadingScreenConfig::Get() {
		static LoadingScreenConfig s_Config;
		return s_Config;
	}

	std::string LoadingView::NameOf(const std::string& scene) {
		std::string name;
		bool start = true, small = false;
		for (char c : std::filesystem::path(scene).stem().string()) {
			const unsigned char u = static_cast<unsigned char>(c);
			if (c == '_' || c == '-') c = ' ';
			else if (small && std::isupper(u)) name += ' ';
			else if (start) c = static_cast<char>(std::toupper(u));
			small = std::islower(u) != 0;
			start = c == ' ';
			name += c;
		}
		return name;
	}

	void LoadingView::Reset() {
		m_PicturePath.clear();
		m_InterfacePath.clear();
		m_Picture = nullptr;
		m_Interface = nullptr;
	}

	// (each path is tried once, not every frame)
	void LoadingView::Prepare(const LoadingScreenConfig& config) {
		if (m_PicturePath != config.Picture) {
			m_PicturePath = config.Picture;
			m_Picture = nullptr;
			std::error_code error;
			const std::filesystem::path file = Project::ResolveAssetPath(config.Picture);
			if (!config.Picture.empty() && std::filesystem::is_regular_file(file, error)) m_Picture = Texture2D::Create(file.string());
			else if (!config.Picture.empty()) LNX_LOG_WARN("Loading screen: there is no picture {0}", config.Picture);
		}
		if (m_InterfacePath != config.Interface) {
			m_InterfacePath = config.Interface;
			m_Interface = nullptr;
			if (config.Interface.empty()) return;
			SceneReader reader(Project::ResolveAssetPath(config.Interface));
			if (!reader.Parse()) { LNX_LOG_WARN("Loading screen: could not read the interface {0}", config.Interface); return; }
			// (only its canvases are used, and its World and shadows are not applied)
			Ref<Scene> whole = CreateRef<Scene>();
			reader.ReadAll(whole);
			m_Interface = UISystem::CopyInterface(*whole);
		}
	}

	void LoadingView::Publish(const State& state, const std::string& tip) const {
		UIData::Set("loading.progress", static_cast<double>(state.Progress));
		UIData::Set("loading.percent", std::floor(state.Progress * 100.0 + 0.5));
		UIData::Set("loading.stage", state.Waiting ? Localization::Show(LoadingScreenConfig::Get().WaitText) : Translated(state.Stage));
		UIData::Set("loading.detail", state.Detail);
		UIData::Set("loading.scene", state.Scene);
		UIData::Set("loading.tip", tip);
	}

	void LoadingView::Draw(ImDrawList* dl, const glm::vec2& min, const glm::vec2& size, const State& state, float seconds, float alpha, bool running) {
		if (!dl || alpha <= 0.0f || size.x < 1.0f || size.y < 1.0f) return;
		const LoadingScreenConfig& c = LoadingScreenConfig::Get();
		Prepare(c);
		std::string tip = TipAt(c, seconds);
		Publish(state, {});
		tip = Localization::Show(tip);   // (it may have variables too)
		UIData::Set("loading.tip", tip);

		const int drawn = dl->VtxBuffer.Size;
		const ImVec2 a(min.x, min.y), b(min.x + size.x, min.y + size.y);
		dl->PushClipRect(a, b, true);
		dl->AddRectFilled(a, b, Tint(c.Background, 1.0f));
		if (m_Interface) {
			UISystem::View view;
			view.Min = min;
			view.Size = size;
			view.Running = running;
			UISystem::Render(*m_Interface, dl, view);
		}
		else {
			if (m_Picture && m_Picture->IsLoaded()) {
				const float w = static_cast<float>(m_Picture->GetWidth()), h = static_cast<float>(m_Picture->GetHeight());
				const float zoom = std::max(size.x / w, size.y / h) * (c.PictureMoves ? 1.0f + 0.06f * (1.0f - std::exp(-seconds * 0.08f)) : 1.0f);
				const ImVec2 half(size.x / (w * zoom) * 0.5f, size.y / (h * zoom) * 0.5f);
				dl->AddImage((ImTextureID)(intptr_t)m_Picture->GetRendererID(), a, b, ImVec2(0.5f - half.x, 0.5f + half.y), ImVec2(0.5f + half.x, 0.5f - half.y),
					Tint(glm::vec3(std::clamp(c.PictureBrightness, 0.0f, 1.0f)), 1.0f));
				// The texts are read over any picture
				if (c.Style != LoadingScreenConfig::Layout::Minimal)
					dl->AddRectFilledMultiColor(ImVec2(a.x, a.y + size.y * 0.5f), b, Tint(c.Background, 0.0f), Tint(c.Background, 0.0f), Tint(c.Background, 0.92f), Tint(c.Background, 0.92f));
			}
			const auto& fonts = ImGuiLayer::Fonts();
			const Pen pen{ dl, size.y / 1080.0f };
			const float u = pen.Unit;
			const ImU32 strong = Tint(c.TextColor, 1.0f), soft = Tint(c.TextColor, 0.72f), faint = Tint(c.TextColor, 0.55f);
			const std::string title = Localization::Show(c.Title);
			std::string stage = c.ShowStage || state.Waiting ? UIData::Text("loading.stage") : "";
			if (c.ShowDetail && !state.Waiting && !state.Detail.empty()) stage += (stage.empty() ? "" : "   ") + state.Detail;
			const std::string percent = c.ShowPercent && !state.Waiting ? std::to_string(static_cast<int>(state.Progress * 100.0f + 0.5f)) + " %" : "";
			// (what waits for the player breathes)
			const ImU32 stageColor = state.Waiting ? Tint(c.TextColor, 0.65f + 0.35f * std::sin(seconds * 3.5f)) : soft;

			switch (c.Style) {
				case LoadingScreenConfig::Layout::Corner: {
					const float left = a.x + 72.0f * u, right = b.x - 72.0f * u, bar = b.y - 92.0f * u;
					pen.Text(fonts.SemiBold, 60.0f, { left, bar - 128.0f * u }, 0.0f, strong, title);
					pen.Text(fonts.Regular, 22.0f, { left, bar - 40.0f * u }, 0.0f, stageColor, stage);
					pen.Text(fonts.SemiBold, 22.0f, { right, bar - 40.0f * u }, 1.0f, strong, percent);
					pen.Bar({ left, bar }, right - left, state.Progress, c.BarColor, seconds);
					pen.Text(fonts.Regular, 20.0f, { left, bar + 22.0f * u }, 0.0f, faint, tip, right - left);
					break;
				}
				case LoadingScreenConfig::Layout::Center: {
					const float x = a.x + size.x * 0.5f, y = a.y + size.y * 0.62f, width = std::min(620.0f * u, size.x * 0.8f);
					pen.Text(fonts.SemiBold, 64.0f, { x, y - 108.0f * u }, 0.5f, strong, title);
					pen.Bar({ x - width * 0.5f, y }, width, state.Progress, c.BarColor, seconds);
					pen.Text(fonts.Regular, 22.0f, { x, y + 22.0f * u }, 0.5f, stageColor, stage.empty() || percent.empty() ? stage + percent : stage + "   " + percent);
					pen.Text(fonts.Regular, 20.0f, { x, b.y - 96.0f * u }, 0.5f, faint, tip, size.x * 0.7f);
					break;
				}
				case LoadingScreenConfig::Layout::Minimal: {
					const glm::vec2 ring(b.x - 76.0f * u, b.y - 76.0f * u);
					if (!state.Waiting) pen.Ring(ring, 22.0f, state.Progress, c.BarColor, seconds);
					pen.Text(fonts.Regular, 22.0f, { ring.x - (state.Waiting ? -22.0f : 40.0f) * u, ring.y - 12.0f * u }, 1.0f, stageColor, stage);
					break;
				}
			}
		}
		dl->PopClipRect();
		if (alpha >= 1.0f) return;
		for (int i = drawn; i < dl->VtxBuffer.Size; i++) {
			ImU32& color = dl->VtxBuffer[i].col;
			const ImU32 faded = static_cast<ImU32>(static_cast<float>((color >> IM_COL32_A_SHIFT) & 0xFF) * alpha);
			color = (color & ~IM_COL32_A_MASK) | (faded << IM_COL32_A_SHIFT);
		}
	}

}
