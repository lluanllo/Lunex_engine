#include "stpch.h"
#include "CloudMapPanel.h"

#include "Editor/Undo/UndoHistory.h"
#include "Project/Project.h"
#include "Renderer/Sky/Lightning.h"
#include "Renderer/Texture.h"
#include "Scene/World/World.h"
#include "UI/Controls/ValueSlider.h"
#include "UI/LunexUI.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>

namespace Lunex {

	using namespace UI;

	namespace {
		struct BrushInfo { const char* Name; const char* Tip; };
		constexpr BrushInfo kBrushes[] = {
			{ "Clouds", "More clouds, up to a covered sky" },
			{ "Clear", "Fewer clouds, down to a clear sky" },
			{ "Tall", "Towers: storm clouds" },
			{ "Flat", "A thin, flat layer" },
			{ "Automatic", "What the settings of the clouds say, as if nothing had been painted" },
		};

		void Tip(const char* text) { if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", text); }
		uint8_t Toward(uint8_t from, float to, float amount) {
			const float value = static_cast<float>(from) + (to - static_cast<float>(from)) * amount;
			// (a brush that moves a pixel by less than one still gets there)
			const float whole = to > from ? std::ceil(value) : std::floor(value);
			return static_cast<uint8_t>(std::clamp(amount > 0.002f ? whole : std::round(value), 0.0f, 255.0f));
		}
	}

	void CloudMapPanel::Open() {
		if (!s_Instance) return;
		World& world = World::Get();
		if (!world.FindClouds()) return;
		if (world.GetCloudMapPath().empty() && Project::GetActive()) {
			const std::filesystem::path folder = Project::GetActiveAssetDirectory() / "Textures";
			std::filesystem::path path = folder / "CloudMap.png";
			for (int i = 1; std::filesystem::exists(path); i++) path = folder / ("CloudMap_" + std::to_string(i) + ".png");
			if (!world.CreateCloudMap(Project::StoredAssetPath(path))) return;
		}
		s_Instance->m_Open = true;
		s_Instance->m_Focus = 2;
	}

	void CloudMapPanel::OnImGuiRender() {
		if (!m_Open) return;
		World& world = World::Get();
		if (!world.FindClouds() || world.GetCloudMapPath().empty()) { m_Open = false; EndStroke(); return; }
		ImGui::SetNextWindowSize(ImVec2(470.0f, 640.0f), ImGuiCond_FirstUseEver);
		if (m_Focus > 0) { ImGui::SetNextWindowFocus(); m_Focus--; }
		if (ImGui::Begin("Cloud Map###CloudMapPanel", &m_Open, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
			DrawTools(world);
			UpdatePicture();
			DrawCanvas(world);
		}
		else EndStroke();
		ImGui::End();
		if (!m_Open) EndStroke();
	}

	void CloudMapPanel::DrawTools(World& world) {
		const float gap = ImGui::GetStyle().ItemSpacing.x;
		const float width = (ImGui::GetContentRegionAvail().x - gap * 4.0f) / 5.0f;
		for (int i = 0; i < 5; i++) {
			if (i) ImGui::SameLine();
			const bool on = static_cast<int>(m_Brush) == i;
			if (Button(kBrushes[i].Name, on ? ButtonVariant::Primary : ButtonVariant::Default, ButtonSize::Medium, Size(width, 0))) m_Brush = static_cast<Brush>(i);
			Tip(kBrushes[i].Tip);
		}
		Graph::Node& clouds = *world.FindClouds();
		Graph::Pin* size = clouds.FindInput("Map Size");
		float kilometers = size ? size->DefaultValue.x : 20.0f;
		const float third = (ImGui::GetContentRegionAvail().x - gap * 2.0f) / 3.0f;
		float across = m_Radius * 2.0f * kilometers;
		if (ValueSlider("##BrushSize", "Brush (km)", &across, 0.0f, kilometers, third)) m_Radius = std::clamp(across / (2.0f * kilometers), 0.01f, 0.5f);
		Tip("Width of the brush. In the map: the mouse wheel");
		ImGui::SameLine();
		ValueSlider("##BrushStrength", "Strength", &m_Strength, 0.02f, 1.0f, third);
		Tip("How fast it paints");
		ImGui::SameLine();
		if (ValueSlider("##MapSize", "Map (km)", &kilometers, 1.0f, 100.0f, third) && size) {
			size->DefaultValue = glm::vec4(std::max(kilometers, 0.1f));
			world.GetGraph()->Touch();
		}
		Tip("Side of the square of the world that is painted. Out of it the clouds follow the settings");
		const float quarter = (ImGui::GetContentRegionAvail().x - gap * 3.0f) / 4.0f;
		if (Button("Fill: Covered", ButtonVariant::Default, ButtonSize::Small, Size(quarter, 0))) Fill(255);
		Tip("The whole map covered");
		ImGui::SameLine();
		if (Button("Fill: Clear", ButtonVariant::Default, ButtonSize::Small, Size(quarter, 0))) Fill(0);
		Tip("The whole map without clouds, to paint them one by one");
		ImGui::SameLine();
		if (Button("Fill: Automatic", ButtonVariant::Default, ButtonSize::Small, Size(quarter, 0))) Fill(CloudMap::kAutomatic);
		Tip("Nothing painted");
		ImGui::SameLine();
		if (Button("Center on View", ButtonVariant::Default, ButtonSize::Small, Size(quarter, 0))) {
			const glm::vec3 eye = WorldLightning::Get().Eye;
			if (Graph::Pin* x = clouds.FindInput("Map X")) x->DefaultValue = glm::vec4(std::round(eye.x));
			if (Graph::Pin* z = clouds.FindInput("Map Z")) z->DefaultValue = glm::vec4(std::round(eye.z));
			world.GetGraph()->Touch();
		}
		Tip("Moves the map so that the camera is in its middle");
	}

	void CloudMapPanel::UpdatePicture() {
		const WorldClouds::State& clouds = WorldClouds::Get();
		const CloudParams& c = clouds.Params;
		const glm::vec4 noiseOf(static_cast<float>(c.Seed) + c.MapSize * 4096.0f, c.WeatherScale, c.MapCenter);
		const bool another = m_Noise.empty() || noiseOf != m_NoiseOf;
		if (another) { m_Noise.assign(static_cast<size_t>(kPicture) * kPicture, 0.0f); m_NoiseOf = noiseOf; m_Row = 0; m_NoiseDrift = clouds.Drift; }
		else if (m_Row >= kPicture && glm::length(clouds.Drift - m_NoiseDrift) > c.MapSize * 1000.0f / kPicture) { m_Row = 0; m_NoiseDrift = clouds.Drift; }
		const bool working = m_Row < kPicture;
		for (int rows = another ? kPicture : 8; rows > 0 && m_Row < kPicture; rows--, m_Row++)
			for (int x = 0; x < kPicture; x++) {
				const glm::vec2 at = c.MapCenter + (glm::vec2(x + 0.5f, m_Row + 0.5f) / static_cast<float>(kPicture) - 0.5f) * c.MapSize * 1000.0f;
				m_Noise[static_cast<size_t>(m_Row) * kPicture + x] = CloudWeather::Noise(c.Seed, (at - m_NoiseDrift) / (std::max(c.WeatherScale, 1.0f) * 1000.0f));
			}
		const glm::vec4 shownOf(clouds.Map ? static_cast<float>(clouds.Map->Version % 1048576u) : -1.0f, c.Coverage, c.MapSize, c.Type);
		if (!working && m_Picture && shownOf == m_ShownOf) return;
		m_ShownOf = shownOf;
		std::vector<uint8_t> pixels(static_cast<size_t>(kPicture) * kPicture * 4, 255);
		for (int y = 0; y < kPicture; y++)
			for (int x = 0; x < kPicture; x++) {
				const glm::vec2 painted = clouds.Map ? clouds.Map->At((glm::vec2(x, y) + 0.5f) / static_cast<float>(kPicture)) : glm::vec2(0.5f);
				const float cover = CloudWeather::Cover(m_Noise[static_cast<size_t>(y) * kPicture + x], c.Coverage, painted.x);
				const float type = painted.y < 0.5f ? c.Type * painted.y * 2.0f : glm::mix(c.Type, 1.0f, painted.y * 2.0f - 1.0f);
				// Towers are bright above; a flat layer is grey
				const glm::vec3 sky(0.13f, 0.26f, 0.42f), cloud = glm::mix(glm::vec3(0.56f, 0.6f, 0.66f), glm::vec3(1.0f, 0.97f, 0.92f), type);
				// Where the height is painted: gold for tall and violet for flat, also with no cloud there yet
				const float tall = std::max(painted.y * 2.0f - 1.0f, 0.0f), flat = std::max(1.0f - painted.y * 2.0f, 0.0f);
				glm::vec3 color = glm::mix(sky, cloud, cover);
				color = glm::mix(color, glm::vec3(1.0f, 0.74f, 0.32f) * (0.45f + 0.55f * cover), tall * 0.55f);
				color = glm::mix(color, glm::vec3(0.62f, 0.5f, 0.95f) * (0.45f + 0.55f * cover), flat * 0.55f) * 255.0f;
				uint8_t* p = &pixels[(static_cast<size_t>(y) * kPicture + x) * 4];
				for (int i = 0; i < 3; i++) p[i] = static_cast<uint8_t>(color[i]);
			}
		if (!m_Picture) m_Picture = Texture2D::Create(kPicture, kPicture);
		m_Picture->SetData(pixels.data(), static_cast<uint32_t>(pixels.size()));
	}

	void CloudMapPanel::DrawCanvas(World& world) {
		const ImVec2 room = ImGui::GetContentRegionAvail();
		const float line = ImGui::GetTextLineHeightWithSpacing(), side = std::max(std::min(room.x, room.y - line * 2.0f), 64.0f);
		ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (room.x - side) * 0.5f);
		const ImVec2 o = ImGui::GetCursorScreenPos(), end(o.x + side, o.y + side);
		ImGui::InvisibleButton("##CloudCanvas", ImVec2(side, side));
		const bool hovered = ImGui::IsItemHovered();
		ImDrawList* draw = ImGui::GetWindowDrawList();
		if (m_Picture) draw->AddImage((ImTextureID)(intptr_t)m_Picture->GetRendererID(), o, end);

		// Kilometers, and which way is what
		const CloudParams& c = WorldClouds::Get().Params;
		const float kilometers = std::max(c.MapSize, 0.1f);
		float every = 1.0f;
		for (const float step : { 1.0f, 2.0f, 5.0f, 10.0f, 20.0f, 50.0f, 100.0f }) { every = step; if (kilometers / step <= 10.0f) break; }
		const auto place = [&](const glm::vec2& world) {
			const glm::vec2 uv = CloudWeather::MapPlace(c, world);
			return ImVec2(o.x + uv.x * side, o.y + uv.y * side);
		};
		draw->PushClipRect(o, end, true);
		for (float k = std::ceil(-kilometers * 0.5f / every) * every; k <= kilometers * 0.5f; k += every) {
			const float at = (k / kilometers + 0.5f) * side;
			draw->AddLine(ImVec2(o.x + at, o.y), ImVec2(o.x + at, end.y), IM_COL32(255, 255, 255, 26));
			draw->AddLine(ImVec2(o.x, o.y + at), ImVec2(end.x, o.y + at), IM_COL32(255, 255, 255, 26));
		}
		draw->AddText(ImVec2(o.x + side * 0.5f - 4.0f, o.y + 4.0f), IM_COL32(20, 24, 32, 220), "N");
		char label[48];
		std::snprintf(label, sizeof(label), "%g km a square", every);
		draw->AddText(ImVec2(o.x + 7.0f, end.y - line), IM_COL32(0, 0, 0, 170), label);
		draw->AddText(ImVec2(o.x + 6.0f, end.y - line - 1.0f), IM_COL32(255, 255, 255, 220), label);
		// The camera and what it looks at
		const WorldLightning::State& view = WorldLightning::Get();
		const ImVec2 eye = place({ view.Eye.x, view.Eye.z });
		const glm::vec2 ahead(view.Ahead.x, view.Ahead.z);
		const glm::vec2 way = glm::length(ahead) > 1e-3f ? glm::normalize(ahead) : glm::vec2(0.0f, -1.0f), across(-way.y, way.x);
		const ImU32 accent = ImGui::GetColorU32(ImGuiCol_CheckMark);
		const glm::vec2 left = way * 46.0f + across * 26.0f, right = way * 46.0f - across * 26.0f;
		draw->AddTriangleFilled(eye, ImVec2(eye.x + left.x, eye.y + left.y), ImVec2(eye.x + right.x, eye.y + right.y), (accent & 0x00FFFFFF) | 0x46000000);
		draw->AddCircleFilled(eye, 5.0f, accent);
		draw->AddCircle(eye, 5.0f, IM_COL32(0, 0, 0, 200), 0, 1.5f);

		const ImGuiIO& io = ImGui::GetIO();
		const glm::vec2 at((io.MousePos.x - o.x) / side, (io.MousePos.y - o.y) / side);
		if (hovered) {
			if (io.MouseWheel != 0.0f) m_Radius = std::clamp(m_Radius * std::pow(1.15f, io.MouseWheel), 0.01f, 0.5f);
			draw->AddCircle(io.MousePos, m_Radius * side, IM_COL32(0, 0, 0, 160), 0, 3.0f);
			draw->AddCircle(io.MousePos, m_Radius * side, IM_COL32(255, 255, 255, 230), 0, 1.5f);
			ImGui::SetMouseCursor(ImGuiMouseCursor_None);
			draw->AddCircleFilled(io.MousePos, 2.0f, IM_COL32(255, 255, 255, 230));
		}
		draw->PopClipRect();
		draw->AddRect(o, end, ImGui::GetColorU32(ImGuiCol_Border));

		if (ImGui::IsItemActivated()) { m_Before = WorldClouds::Get().Map; m_Last = at; m_Painting = m_Before != nullptr || !world.GetCloudMapPath().empty(); }
		if (ImGui::IsItemActive() && m_Painting) {
			// Shift: the opposite
			Brush brush = m_Brush;
			if (io.KeyShift) {
				constexpr Brush kOpposite[] = { Brush::Clear, Brush::Clouds, Brush::Flat, Brush::Tall, Brush::Automatic };
				brush = kOpposite[static_cast<int>(brush)];
			}
			Paint(at, brush, std::min(io.DeltaTime, 0.1f));
		}
		else if (m_Painting) EndStroke();

		if (hovered) {
			const glm::vec2 where = c.MapCenter + (at - 0.5f) * kilometers * 1000.0f;
			char text[128];
			std::snprintf(text, sizeof(text), "%.1f km %s, %.1f km %s of the origin", std::abs(where.x) * 0.001f, where.x >= 0.0f ? "east" : "west",
				std::abs(where.y) * 0.001f, where.y >= 0.0f ? "south" : "north");
			ImGui::TextDisabled("%s", text);
		}
		else ImGui::TextDisabled("%s", std::filesystem::path(world.GetCloudMapPath()).filename().string().c_str());
		ImGui::TextDisabled("Drag: paint   Shift: opposite   Wheel: size   Ctrl+Z: undo");
	}

	void CloudMapPanel::Paint(const glm::vec2& at, Brush brush, float seconds) {
		const Map now = WorldClouds::Get().Map;
		auto map = now ? std::make_shared<CloudMap>(*now) : std::make_shared<CloudMap>();
		map->Version = CloudMap::NextVersion();
		constexpr int N = CloudMap::kSize;
		// Along the way the mouse came, as much for a fast stroke as for a slow one
		const glm::vec2 way = at - m_Last;
		const int dabs = std::clamp(static_cast<int>(glm::length(way) / std::max(m_Radius * 0.25f, 0.002f)) + 1, 1, 64);
		const float amount = 1.0f - std::exp(-m_Strength * m_Strength * 22.0f * std::max(seconds, 0.03f * static_cast<float>(dabs - 1)) / static_cast<float>(dabs));
		for (int i = 1; i <= dabs; i++) {
			const glm::vec2 center = (m_Last + way * (static_cast<float>(i) / static_cast<float>(dabs))) * static_cast<float>(N);
			const float radius = m_Radius * N;
			const int x0 = std::max(static_cast<int>(center.x - radius), 0), x1 = std::min(static_cast<int>(center.x + radius) + 1, N - 1);
			const int y0 = std::max(static_cast<int>(center.y - radius), 0), y1 = std::min(static_cast<int>(center.y + radius) + 1, N - 1);
			for (int y = y0; y <= y1; y++)
				for (int x = x0; x <= x1; x++) {
					const float d = glm::length(glm::vec2(x + 0.5f, y + 0.5f) - center) / radius;
					if (d >= 1.0f) continue;
					const float soft = 1.0f - d * d, k = amount * soft * soft;
					glm::u8vec2& p = map->Pixels[static_cast<size_t>(y) * N + x];
					switch (brush) {
						case Brush::Clouds: p.r = Toward(p.r, 255.0f, k); break;
						case Brush::Clear: p.r = Toward(p.r, 0.0f, k); break;
						case Brush::Tall: p.g = Toward(p.g, 255.0f, k); break;
						case Brush::Flat: p.g = Toward(p.g, 0.0f, k); break;
						case Brush::Automatic: p.r = Toward(p.r, CloudMap::kAutomatic, k); p.g = Toward(p.g, CloudMap::kAutomatic, k); break;
					}
				}
		}
		m_Last = at;
		World::Get().PaintCloudMap(std::move(map));
	}

	void CloudMapPanel::EndStroke() {
		if (!m_Painting) return;
		m_Painting = false;
		Commit(m_Before, WorldClouds::Get().Map, "Paint clouds");
		m_Before = nullptr;
	}

	void CloudMapPanel::Fill(uint8_t amount) {
		const Map before = WorldClouds::Get().Map;
		auto map = std::make_shared<CloudMap>();
		std::fill(map->Pixels.begin(), map->Pixels.end(), glm::u8vec2(amount, CloudMap::kAutomatic));
		World::Get().PaintCloudMap(map);
		Commit(before, map, "Fill the cloud map");
	}

	void CloudMapPanel::Commit(const Map& before, const Map& after, const char* name) {
		if (before == after || !after) return;
		World& world = World::Get();
		world.SaveCloudMap();
		// (another scene, or another map, may be open when it is undone: then it is not touched)
		const auto put = [path = world.GetCloudMapPath()](const Map& map) {
			World& now = World::Get();
			if (now.GetCloudMapPath() != path) return;
			now.PaintCloudMap(map ? map : std::make_shared<const CloudMap>());
			now.SaveCloudMap();
		};
		UndoHistory::Get().Push({ name, [put, before] { put(before); }, [put, after] { put(after); } });
	}

}
