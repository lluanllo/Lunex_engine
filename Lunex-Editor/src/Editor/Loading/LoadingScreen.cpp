#include "stpch.h"
#include "LoadingScreen.h"

#include "ImGui/ImGuiLayer.h"
#include "UI/UICore.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <iterator>

namespace Lunex {

	namespace {
		constexpr const char* kTips[] = {
			"Ctrl+L and the mouse move the sun of a Day and Night Sky in the viewport",
			"+ Create > Path > Patrol Route for Selection makes the selected characters walk around",
			"G, R and S move, rotate and scale what is selected; X, Y or Z keep it on one axis",
			"Preview, in the bar of a curve, shows who walks along it without playing",
			"Settings > World > Clouds has the weather in one click: Fair, Cloudy, Overcast, Storm",
			"Shift+A adds a node in any node editor",
			"The arrow next to Play chooses how many players a multiplayer game starts with",
			"Drop a model, a sound or a material on the viewport to put it in the scene",
		};

		ImU32 Fade(const UI::Color& color, float alpha) { return color.WithAlpha(color.a * alpha).ToImU32(); }

		void Text(ImDrawList* dl, ImFont* font, float size, const ImVec2& at, ImU32 color, const std::string& text) {
			dl->AddText(font, size, at, color, text.c_str());
		}

		// Pixels for a design made at 1080p with text of 15: it grows with the window and with the interface
		float Unit(const ImVec2& size) { return std::max(ImGui::GetFontSize() / 15.0f, std::clamp(size.y / 1080.0f, 0.8f, 2.0f)); }

		ImTextureID IdOf(const Ref<Texture2D>& texture) { return (ImTextureID)(intptr_t)texture->GetRendererID(); }
	}

	void LoadingScreen::Start(const std::string& title, const std::string& subtitle, bool cover, const std::filesystem::path& picture) {
		if (!m_Active) m_Alpha = cover ? 1.0f : 0.0f;
		m_Active = true;
		m_Done = false;
		m_Cover = cover;
		m_Title = title;
		m_Subtitle = subtitle;
		m_Stage = m_Detail = "";
		m_Progress = m_Shown = m_Time = 0.0f;
		m_Tip = (m_Tip + 1 + static_cast<int>(ImGui::GetTime() * 7.0)) % static_cast<int>(std::size(kTips));
		m_Picture = nullptr;
		std::error_code error;
		if (!picture.empty() && std::filesystem::exists(picture, error)) m_Picture = Texture2D::Create(picture.string());
		if (cover && !m_Logo) m_Logo = Texture2D::Create("Resources/Icons/LunexLogo/LunexLogo.png");
	}

	void LoadingScreen::Show(const std::string& stage, const std::string& detail, float progress) {
		m_Stage = stage;
		m_Detail = detail;
		m_Progress = std::max(m_Progress, std::clamp(progress, 0.0f, 1.0f));
	}

	void LoadingScreen::OnImGuiRender() {
		if (!m_Active) return;
		// (a frame that took long must not end the fade at once)
		const float dt = std::min(ImGui::GetIO().DeltaTime, 0.05f);
		m_Time += dt;
		if (m_Done) {
			m_Progress = 1.0f;
			m_Alpha -= dt / 0.35f;
			if (m_Alpha <= 0.0f) { m_Active = false; m_Picture = nullptr; return; }
		}
		// A card only when it takes long enough to be read
		else if (m_Cover || m_Time > 0.12f) m_Alpha = std::min(m_Alpha + dt / 0.15f, 1.0f);
		m_Shown += (m_Progress - m_Shown) * (1.0f - std::exp(-dt * 12.0f));

		const ImGuiViewport* vp = ImGui::GetMainViewport();
		ImGui::SetNextWindowPos(vp->Pos);
		ImGui::SetNextWindowSize(vp->Size);
		ImGui::SetNextWindowViewport(vp->ID);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
		ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoBackground;
		if (m_Done) flags |= ImGuiWindowFlags_NoInputs;   // fading out: the editor is usable
		ImGui::Begin("##LoadingScreen", nullptr, flags);
		ImGui::PopStyleVar(3);
		ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
		if (!m_Done && ImGui::IsWindowAppearing()) ImGui::SetWindowFocus();
		ImDrawList* dl = ImGui::GetWindowDrawList();
		if (m_Cover) DrawCover(dl, vp->Pos, vp->Size, m_Alpha);
		else DrawCard(dl, vp->Pos, vp->Size, m_Alpha);
		ImGui::End();
	}

	void LoadingScreen::DrawBar(ImDrawList* dl, const ImVec2& min, const ImVec2& max, float alpha) const {
		const float height = max.y - min.y, filled = min.x + (max.x - min.x) * m_Shown;
		dl->AddRectFilled(min, max, IM_COL32(255, 255, 255, static_cast<int>(30 * alpha)), height * 0.5f);
		if (filled - min.x < height) return;
		dl->AddRectFilled(min, ImVec2(filled, max.y), Fade(UI::Colors::Primary(), alpha), height * 0.5f);
		// A light that runs along it: it is alive even while one step takes long
		const float at = min.x + (filled - min.x + 160.0f) * std::fmod(m_Time * 0.6f, 1.0f) - 80.0f;
		const ImU32 glow = Fade(UI::Colors::Primary().Lighter(0.4f), alpha * 170.0f / 255.0f), none = Fade(UI::Colors::Primary().Lighter(0.4f), 0.0f);
		dl->PushClipRect(min, ImVec2(filled, max.y), true);
		dl->AddRectFilledMultiColor(ImVec2(at - 60.0f, min.y), ImVec2(at, max.y), none, glow, glow, none);
		dl->AddRectFilledMultiColor(ImVec2(at, min.y), ImVec2(at + 60.0f, max.y), glow, none, none, glow);
		dl->PopClipRect();
	}

	void LoadingScreen::DrawCover(ImDrawList* dl, const ImVec2& origin, const ImVec2& size, float alpha) {
		const auto& fonts = ImGuiLayer::Fonts();
		const ImVec2 end(origin.x + size.x, origin.y + size.y);
		const auto shade = [&](int a) { return Fade(UI::Colors::BgDark().Darker(0.035f), static_cast<float>(a) / 255.0f * alpha); };
		dl->AddRectFilled(origin, end, shade(255));
		if (m_Picture && m_Picture->IsLoaded()) {
			// Covers the window, coming slowly closer
			const float w = static_cast<float>(m_Picture->GetWidth()), h = static_cast<float>(m_Picture->GetHeight());
			const float zoom = std::max(size.x / w, size.y / h) * (1.04f + 0.02f * std::min(m_Time * 0.1f, 1.0f));
			const ImVec2 half(size.x / (w * zoom) * 0.5f, size.y / (h * zoom) * 0.5f);
			dl->AddImage(IdOf(m_Picture), origin, end, ImVec2(0.5f - half.x, 0.5f + half.y), ImVec2(0.5f + half.x, 0.5f - half.y), IM_COL32(255, 255, 255, static_cast<int>(190 * alpha)));
		}
		dl->AddRectFilledMultiColor(origin, end, shade(120), shade(60), shade(235), shade(250));

		const float u = Unit(size);
		const float x = origin.x + 64.0f * u, bottom = end.y - 56.0f * u, title = 48.0f * u;
		if (m_Logo && m_Logo->IsLoaded()) {
			const float height = 54.0f * u, width = height * static_cast<float>(m_Logo->GetWidth()) / static_cast<float>(std::max(m_Logo->GetHeight(), 1u));
			dl->AddImage(IdOf(m_Logo), ImVec2(x, origin.y + 44.0f * u), ImVec2(x + width, origin.y + 44.0f * u + height), ImVec2(0, 1), ImVec2(1, 0), IM_COL32(255, 255, 255, static_cast<int>(255 * alpha)));
			Text(dl, fonts.SemiBold, 24.0f * u, ImVec2(x + width + 16.0f * u, origin.y + 58.0f * u), Fade(UI::Colors::TextPrimary(), alpha), "LUNEX ENGINE");
		}
		Text(dl, fonts.SemiBold, title, ImVec2(x, bottom - 92.0f * u - title), IM_COL32(255, 255, 255, static_cast<int>(255 * alpha)), m_Title);
		Text(dl, fonts.Regular, 15.0f * u, ImVec2(x + 2.0f * u, bottom - 86.0f * u), Fade(UI::Colors::TextSecondary(), alpha), m_Subtitle);

		Text(dl, fonts.SemiBold, 17.0f * u, ImVec2(x, bottom - 46.0f * u), Fade(UI::Colors::Primary(), alpha), m_Stage);
		const float stage = fonts.SemiBold->CalcTextSizeA(17.0f * u, FLT_MAX, 0.0f, m_Stage.c_str()).x;
		Text(dl, fonts.Regular, 15.0f * u, ImVec2(x + stage + 14.0f * u, bottom - 44.0f * u), Fade(UI::Colors::TextSecondary(), alpha), m_Detail);
		const std::string percent = std::to_string(static_cast<int>(m_Shown * 100.0f + 0.5f)) + " %";
		const float width = fonts.SemiBold->CalcTextSizeA(17.0f * u, FLT_MAX, 0.0f, percent.c_str()).x;
		Text(dl, fonts.SemiBold, 17.0f * u, ImVec2(end.x - 64.0f * u - width, bottom - 46.0f * u), Fade(UI::Colors::TextPrimary(), alpha), percent);
		DrawBar(dl, ImVec2(x, bottom - 16.0f * u), ImVec2(end.x - 64.0f * u, bottom - 10.0f * u), alpha);
		Text(dl, fonts.Regular, 14.0f * u, ImVec2(x, bottom + 6.0f * u), Fade(UI::Colors::TextMuted(), alpha), kTips[m_Tip]);
	}

	void LoadingScreen::DrawCard(ImDrawList* dl, const ImVec2& origin, const ImVec2& size, float alpha) {
		const auto& fonts = ImGuiLayer::Fonts();
		dl->AddRectFilled(origin, ImVec2(origin.x + size.x, origin.y + size.y), IM_COL32(0, 0, 0, static_cast<int>(130 * alpha)));
		const float u = Unit(size);
		const ImVec2 card(std::min(520.0f * u, size.x - 40.0f * u), 138.0f * u);
		const ImVec2 min(origin.x + (size.x - card.x) * 0.5f, origin.y + (size.y - card.y) * 0.45f), max(min.x + card.x, min.y + card.y);
		dl->AddRectFilled(ImVec2(min.x - 1.0f, min.y + 6.0f * u), ImVec2(max.x + 1.0f, max.y + 10.0f * u), IM_COL32(0, 0, 0, static_cast<int>(90 * alpha)), 10.0f * u);
		dl->AddRectFilled(min, max, Fade(UI::Colors::BgMedium(), alpha), 8.0f);
		dl->AddRect(min, max, Fade(UI::Colors::BorderLight(), alpha), 8.0f);
		dl->PushClipRect(min, max, true);
		const float x = min.x + 24.0f * u, right = max.x - 24.0f * u;
		Text(dl, fonts.SemiBold, 21.0f * u, ImVec2(x, min.y + 20.0f * u), Fade(UI::Colors::TextPrimary(), alpha), m_Title);
		Text(dl, fonts.Regular, 14.0f * u, ImVec2(x, min.y + 47.0f * u), Fade(UI::Colors::TextMuted(), alpha), m_Subtitle);
		Text(dl, fonts.Medium, 15.0f * u, ImVec2(x, min.y + 80.0f * u), Fade(UI::Colors::Primary(), alpha), m_Stage);
		const float stage = fonts.Medium->CalcTextSizeA(15.0f * u, FLT_MAX, 0.0f, m_Stage.c_str()).x;
		Text(dl, fonts.Regular, 14.0f * u, ImVec2(x + stage + 10.0f * u, min.y + 81.0f * u), Fade(UI::Colors::TextSecondary(), alpha), m_Detail);
		DrawBar(dl, ImVec2(x, min.y + 108.0f * u), ImVec2(right, min.y + 113.0f * u), alpha);
		dl->PopClipRect();
	}

}
