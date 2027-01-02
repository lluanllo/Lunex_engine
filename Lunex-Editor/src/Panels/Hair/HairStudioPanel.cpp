#include "stpch.h"
#include "HairStudioCommon.h"

#include "Assets/Materials/MaterialAsset.h"
#include "Assets/Materials/MaterialRegistry.h"
#include "Assets/Mesh/MeshAsset.h"
#include "Nature/NatureAsset.h"
#include "Project/Project.h"
#include "Renderer/MaterialPreviewRenderer.h"
#include "Resources/Mesh/Model.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/Input/ShortcutScopes.h"
#include "UI/Input/Shortcuts.h"
#include "UI/LunexUI.h"

#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace Lunex {

	using namespace Nature;
	using UI::Icon;

	// ------------------------------------------------------------------ growth

	void HairStudioPanel::Growth::Run() {
		const auto begun = std::chrono::steady_clock::now();
		if (!Stop) Result = GrowHair(Of.Style, *Skin, Recipe, [this] { return Stop.load(std::memory_order_relaxed); }, Of.Physics);
		Time = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - begun).count();
		Done.store(true, std::memory_order_release);
		Done.notify_all();
	}

	std::shared_ptr<const HairSkin> HairStudio::MakeBall() {
		constexpr uint32_t kAround = 64, kDown = 40;
		auto skin = std::make_shared<HairSkin>();
		for (uint32_t y = 0; y <= kDown; y++) for (uint32_t x = 0; x <= kAround; x++) {
			const float a = static_cast<float>(x) / kAround * glm::two_pi<float>(), b = static_cast<float>(y) / kDown * glm::pi<float>();
			const glm::vec3 n(std::sin(b) * std::sin(a), std::cos(b), std::sin(b) * std::cos(a));
			skin->Positions.push_back(n * 0.1f);
			skin->Normals.push_back(n);
		}
		for (uint32_t y = 0; y < kDown; y++) for (uint32_t x = 0; x < kAround; x++) {
			const uint32_t i = y * (kAround + 1) + x, under = i + kAround + 1;
			if (y) skin->Indices.insert(skin->Indices.end(), { i, under, i + 1 });
			if (y + 1 < kDown) skin->Indices.insert(skin->Indices.end(), { i + 1, under, under + 1 });
		}
		return skin;
	}

	std::vector<Ref<Mesh>> HairStudio::MeshesOf(const HairSkin& skin) {
		std::vector<Vertex> vertices(skin.Positions.size());
		for (size_t i = 0; i < vertices.size(); i++) {
			Vertex& v = vertices[i];
			v.Position = skin.Positions[i];
			v.Normal = skin.Normals[i];
			const glm::vec3 across = std::abs(v.Normal.y) < 0.95f ? glm::vec3(0, 1, 0) : glm::vec3(1, 0, 0);
			v.Tangent = glm::normalize(glm::cross(across, v.Normal));
			v.Bitangent = glm::cross(v.Normal, v.Tangent);
		}
		auto mesh = CreateRef<Mesh>(vertices, skin.Indices);
		// (it goes with the first bone: the head)
		mesh->SetBoneData(std::vector<glm::ivec4>(vertices.size(), glm::ivec4(0)), std::vector<glm::vec4>(vertices.size(), glm::vec4(1, 0, 0, 0)), {}, {});
		return { mesh };
	}

	// ------------------------------------------------------------------ files

	HairStudioPanel::HairStudioPanel() {
		s_Instance = this;
		m_Preview.Grab = [this] { return Mouse(); };
		m_Preview.ShowButtons(false);
		m_Preview.LeftIsFree(true);
		m_Preview.Person() = false;
		m_Preview.Size() = false;
		m_Preview.LookFrom(0.6f, 0.08f);
	}
	HairStudioPanel::~HairStudioPanel() {
		if (m_Job) m_Job->Stop = true;
		for (auto& [name, card] : m_Cards) if (card.Job) card.Job->Stop = true;
		if (s_Instance == this) s_Instance = nullptr;
	}

	void HairStudioPanel::Open(const std::filesystem::path& path) { if (s_Instance) s_Instance->OpenFile(path); }

	std::filesystem::path HairStudioPanel::CreateIn(const std::filesystem::path& folder, const std::string& name, const char* preset) {
		std::error_code ec;
		std::filesystem::create_directories(folder, ec);
		std::filesystem::path path = folder / (name + kHairExtension);
		for (int i = 1; std::filesystem::exists(path, ec); i++) path = folder / (name + "_" + std::to_string(i) + kHairExtension);
		const auto ball = HairStudio::MakeBall();
		HairAsset asset;
		asset.Path = path;
		asset.Name = path.stem().string();
		HairDo made = MakeHairDo(preset ? preset : "Long", *ball);
		asset.Style = std::move(made.Style);
		asset.Physics = made.Physics;
		asset.Head = HeadOf(*ball);
		asset.Meter = ball->Meter;
		if (!asset.Save()) { LNX_LOG_ERROR("Cannot create {0}", path.string()); return {}; }
		LNX_LOG_INFO("Hairstyle created: {0}", path.string());
		if (s_Instance) s_Instance->m_AskPreset = !preset;
		return path;
	}

	void HairStudioPanel::OpenFile(const std::filesystem::path& path) {
		const auto asset = HairAsset::GetOrLoad(path);
		if (!asset) { LNX_LOG_ERROR("Cannot open {0}", path.string()); return; }
		if (asset != m_Asset) {
			if (m_Asset && m_Dirty) Save();
			m_Asset = asset;
			m_Dirty = m_Any = m_Stroking = false;
			m_Editing = nullptr;
			m_LengthsOf = nullptr;
			m_Grown = nullptr;
			m_Chains = nullptr;
			if (m_Job) { m_Job->Stop = true; m_Job = nullptr; }
			m_Tie = m_Asset->Style.Groom && !m_Asset->Style.Groom->Ties.empty() ? 0 : -1;
			m_HeadOf = "?";
			OpenHead();
			if (!m_Asset->Style.Groom) {   // (made with settings alone: it can be combed from there on)
				auto groom = std::make_shared<HairGroom>(MakeGroom(m_Asset->Style, *m_Skin));
				m_Asset->Style.Groom = std::move(groom);
			}
			m_History = { Now() };
			m_At = 0;
		}
		m_Starts = m_AskPreset;
		m_AskPreset = false;
		m_Open = true;
		m_Focus = 3;
	}

	void HairStudioPanel::Save() {
		if (!m_Asset) return;
		if (m_Asset->Save()) m_Dirty = false;
		else LNX_LOG_ERROR("Failed to save {0}", m_Asset->Path.string());
	}

	void HairStudioPanel::CollectDocuments(OpenDocuments& out) {
		if (!m_Asset) return;
		out.push_back({ m_Asset->Path, m_Dirty, [this] { Save(); return !m_Dirty; }, [this] { return m_Asset->FileText(); }, [this] {
			m_Asset->Forget();
			m_Asset = nullptr;
			m_Open = m_Dirty = false;
		} });
	}

	// ------------------------------------------------------------------ undo

	HairStudioPanel::State HairStudioPanel::Now() const { return { m_Asset->Style, m_Asset->Physics, m_Asset->Material }; }

	void HairStudioPanel::Take(const State& state) {
		m_Asset->Style = state.Style;
		m_Asset->Physics = state.Physics;
		m_Asset->Material = state.Material;
		const size_t ties = m_Asset->Style.Groom ? m_Asset->Style.Groom->Ties.size() : 0;
		m_Tie = std::min(m_Tie, static_cast<int>(ties) - 1);
		Changed();
	}

	void HairStudioPanel::Record() {
		if (ImGui::IsAnyItemActive() || ImGui::IsMouseDown(ImGuiMouseButton_Left)) return;
		const State now = Now();
		if (!m_History.empty() && m_History[m_At] == now) return;
		if (!m_History.empty()) m_History.resize(m_At + 1);
		m_History.push_back(now);
		if (m_History.size() > kSteps + 1) m_History.erase(m_History.begin());
		m_At = m_History.size() - 1;
	}

	void HairStudioPanel::Step(int way) {
		if (way < 0 ? m_At == 0 : m_At + 1 >= m_History.size()) return;
		m_At += way;
		Take(m_History[m_At]);
	}

	// ------------------------------------------------------------------ the head

	void HairStudioPanel::OpenHead() {
		if (m_HeadOf == m_Asset->Model) return;
		m_HeadOf = m_Asset->Model;
		std::shared_ptr<const HairSkin> skin;
		if (!m_HeadOf.empty()) {
			const auto asset = MeshAsset::LoadShared(Project::ResolveAssetPath(m_HeadOf));
			if (const Ref<Model> model = asset ? asset->GetModel() : nullptr) {
				auto all = std::make_shared<HairSkin>();
				for (const Ref<Mesh>& mesh : model->GetMeshes()) {
					const uint32_t first = static_cast<uint32_t>(all->Positions.size());
					for (const Vertex& v : mesh->GetVertices()) { all->Positions.push_back(v.Position); all->Normals.push_back(v.Normal); }
					for (const uint32_t i : mesh->GetIndices()) all->Indices.push_back(first + i);
				}
				if (!all->Indices.empty()) { all->Meter = LikelyMeter(HeadOf(*all).Radius); skin = std::move(all); }
			}
			if (!skin) LNX_LOG_WARN("Hair Studio: cannot open {0}, a ball is used instead", m_HeadOf);
		}
		m_Skin = skin ? skin : HairStudio::MakeBall();
		m_Head = HeadOf(*m_Skin);
		m_Seats = SeatsOf(*m_Skin, 2000);
		// (a body: as many places on its head as on a head alone)
		glm::vec3 low(FLT_MAX), high(-FLT_MAX);
		for (const glm::vec3& p : m_Skin->Positions) { low = glm::min(low, p); high = glm::max(high, p); }
		if (const float more = glm::length(high - low) / std::max(m_Head.Radius * 3.5f, 1e-6f); more > 1.3f) m_Seats = SeatsOf(*m_Skin, static_cast<int>(std::min(2000.0f * more * 1.5f, 9000.0f)));
		m_Outside = HairOutside(m_Seats, m_Head.Radius * 0.015f);
		m_HeadMeshes = HairStudio::MeshesOf(*m_Skin);
		if (!m_Clay) {
			m_Clay = CreateRef<MaterialAsset>("Head");
			m_Clay->SetAlbedo(glm::vec4(0.60f, 0.47f, 0.40f, 1.0f));
			m_Clay->SetRoughness(0.55f);
		}
		const glm::vec3 around(m_Head.Radius * 1.75f);
		m_Preview.FrameOn(m_Head.Center - around - glm::vec3(0, m_Head.Radius * 0.9f, 0), m_Head.Center + around * glm::vec3(1, 0.85f, 1));
		m_Any = false;
		m_LengthsOf = nullptr;
	}

	// The same hair, on another head
	void HairStudioPanel::ChooseHead(const std::string& model) {
		const HairHead from = m_Head;
		const float meter = m_Skin->Meter;
		m_Asset->Model = model;
		OpenHead();
		if (m_Asset->Style.Groom) m_Asset->Style.Groom = std::make_shared<HairGroom>(Fitted(*m_Asset->Style.Groom, from, meter, *m_Skin));
		m_Asset->Head = m_Head;
		m_Asset->Meter = m_Skin->Meter;
		// (what was undone was of the other head)
		m_History = { Now() };
		m_At = 0;
		Changed();
	}

	// ------------------------------------------------------------------ growing

	void HairStudioPanel::Grow() {
		const State now = Now();
		if (m_Job && m_Job->Done) {
			const std::shared_ptr<Growth> job = std::move(m_Job);
			m_Job = nullptr;
			if (!job->Result.Made.Stopped && job->Skin == m_Skin) {
				m_Time = job->Time;
				m_Chains = job->Result.Rig ? std::make_unique<HairChains>(job->Result.Rig) : nullptr;
				m_Grown = Finish(std::move(job->Result), m_Grown.get());
				m_ShownWhole = job->Whole;
				Assemble();
			}
		}
		const bool holding = ImGui::IsMouseDown(ImGuiMouseButton_Left);
		if (m_Job || (m_Any && m_Shown == now && (m_ShownWhole || holding))) return;
		auto job = std::make_shared<Growth>();
		job->Of = now;
		job->Skin = m_Skin;
		job->Whole = !holding || m_Time < 60.0f;
		HairStyle& style = job->Of.Style;
		if (!job->Whole && style.Children > 1) {
			// (as much hair to the eye, in fewer strands)
			style.Width *= std::sqrt((style.Children + 1) / 2.0f);
			style.Children = 1;
			style.Segments = std::max(style.Segments * 2 / 3, std::min(style.Segments, 6));
		}
		job->Of.Physics.Collide = true;
		Ref<NatureAsset> plant;
		if (style.Is == HairShape::Nature && !style.Source.empty()) plant = NatureAsset::GetOrLoad(Project::ResolveAssetPath(style.Source));
		job->Recipe = HairRecipe(style, plant ? &plant->Of : nullptr);
		if (!now.Material.empty()) for (Part& part : job->Recipe.Parts) part.Material = now.Material;
		m_Shown = now;
		m_Any = true;
		m_Job = Growth::Start(std::move(job));
	}

	void HairStudioPanel::Assemble() {
		std::vector<Ref<Mesh>> meshes = m_HeadMeshes;
		std::vector<Ref<MaterialAsset>> materials(meshes.size(), m_Clay);
		if (m_Grown && m_Grown->Shown) {
			const auto& hair = m_Grown->Shown->GetMeshes();
			meshes.insert(meshes.end(), hair.begin(), hair.end());
			materials.insert(materials.end(), m_Grown->Materials.begin(), m_Grown->Materials.end());
		}
		std::vector<uint32_t> slots(meshes.size());
		for (uint32_t i = 0; i < slots.size(); i++) slots[i] = i;
		m_Preview.SetModel(Model::CreateFromMeshes(std::move(meshes), std::move(slots)), std::move(materials));
	}

	// ------------------------------------------------------------------ frame

	void HairStudioPanel::OnImGuiRender() {
		if (!m_Open || !m_Asset) return;
		const std::string title = "Hair - " + m_Asset->Path.stem().string() + (m_Dirty ? " *" : "") + "###HairStudioPanel";
		bool open = true;
		if (UI::BeginGraphWindow(title.c_str(), open, m_Focus)) {
			Shortcuts::ActivateIfFocused(ShortcutScope::HairStudio);
			if (Shortcuts::Pressed("Hair.Save")) Save();
			if (!ImGui::IsAnyItemActive()) {
				if (Shortcuts::Pressed("Hair.Undo", true)) Step(-1);
				else if (Shortcuts::Pressed("Hair.Redo", true)) Step(1);
			}
			Grow();
			DrawToolbar();
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 8));
			const float height = ImGui::GetContentRegionAvail().y;
			ImGui::BeginChild("##library", ImVec2(200.0f, height), ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_ResizeX);
			DrawLibrary();
			ImGui::EndChild();
			ImGui::SameLine(0, 2);
			const float right = std::clamp(ImGui::GetContentRegionAvail().x * 0.32f, 310.0f, 430.0f);
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
			ImGui::BeginChild("##view", ImVec2(std::max(ImGui::GetContentRegionAvail().x - right - 2.0f, 80.0f), height), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
			DrawView(ImGui::GetContentRegionAvail());
			ImGui::EndChild();
			ImGui::PopStyleVar();
			ImGui::SameLine(0, 2);
			ImGui::BeginChild("##values", ImVec2(0, height), ImGuiChildFlags_AlwaysUseWindowPadding);
			DrawValues();
			ImGui::EndChild();
			ImGui::PopStyleVar();
		}
		ImGui::End();
		Record();
		if (!open) {
			if (m_Dirty) Save();
			m_Open = false;
		}
	}

	void HairStudioPanel::DrawToolbar() {
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 5));
		ImGui::PushStyleColor(ImGuiCol_ChildBg, UI::Colors::BgDark().ToImVec4());
		ImGui::BeginChild("##toolbar", ImVec2(0, ImGui::GetFrameHeight() + 10.0f), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
		const float side = ImGui::GetFrameHeight();
		const auto button = [&](const char* id, Icon icon, const char* tooltip, bool enabled = true) {
			const bool pressed = UI::IconButton(id, icon, { .Size = side, .Enabled = enabled, .Tooltip = tooltip });
			ImGui::SameLine(0, 4);
			return pressed && enabled;
		};
		if (button("##save", Icon::Save, "Save (Ctrl+S)")) Save();
		if (button("##undo", Icon::Undo, "Undo (Ctrl+Z)", m_At > 0)) Step(-1);
		if (button("##redo", Icon::Redo, "Redo (Ctrl+Y)", m_At + 1 < m_History.size())) Step(1);
		ImGui::SameLine(0, 18);
		ImGui::AlignTextToFramePadding();
		ImGui::TextDisabled("On");
		ImGui::SameLine(0, 6);
		if (UI::IconButton("##ball", Icon::EntityPointLight, { .Size = side, .Selected = m_Asset->Model.empty(), .Tooltip = "A ball" }) && !m_Asset->Model.empty()) ChooseHead("");
		ImGui::SameLine(0, 4);
		if (UI::IconButton("##model", Icon::EntitySkinnedMesh, { .Size = side, .Selected = !m_Asset->Model.empty(), .Tooltip = "A 3D model. The hair goes to its head" })) ImGui::OpenPopup("PickAsset");
		std::string model = m_Asset->Model;
		if (UI::PickAsset({ ".lumesh" }, model) && model != m_Asset->Model) ChooseHead(model);
		ImGui::SameLine(0, 6);
		ImGui::TextUnformatted(m_Asset->Model.empty() ? "Ball" : std::filesystem::path(m_Asset->Model).stem().string().c_str());

		const char* place = "Put On Selected";
		const float width = ImGui::CalcTextSize(place).x + ImGui::GetStyle().FramePadding.x * 2.0f + 8.0f;
		ImGui::SameLine();
		ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetWindowWidth() - width - 8.0f));
		ImGui::PushStyleColor(ImGuiCol_Button, UI::Colors::Primary().ToImVec4());
		if (ImGui::Button(place, ImVec2(width, 0)) && OnPlace) { Save(); OnPlace(m_Asset->Path); }
		ImGui::PopStyleColor();
		if (ImGui::IsItemHovered()) ImGui::SetTooltip("Puts it on the model that is selected in the scene. It can also be dragged from the Content Browser onto any model");
		ImGui::EndChild();
		ImGui::PopStyleColor();
		ImGui::PopStyleVar();
	}

	// ------------------------------------------------------------------ the ones to start from

	void HairStudioPanel::LoadPreset(const char* name) {
		const HairDo made = MakeHairDo(name, *m_Skin);
		const HairStyle before = m_Asset->Style;
		m_Asset->Style = made.Style;
		m_Asset->Physics = made.Physics;
		m_Asset->Style.Seed = before.Seed;
		m_Asset->Head = m_Head;
		m_Asset->Meter = m_Skin->Meter;
		m_Tie = made.Style.Groom && !made.Style.Groom->Ties.empty() ? 0 : -1;
		m_Starts = false;
		Changed();
	}

	// One at a time, when it is seen for the first time
	Ref<Texture2D> HairStudioPanel::Picture(const char* name) {
		Card& card = m_Cards[name];
		if (card.Picture) return card.Picture;
		if (!card.Asked) {
			for (const auto& [other, busy] : m_Cards) if (busy.Job) return nullptr;
			if (!m_Ball) m_Ball = HairStudio::MakeBall();
			auto job = std::make_shared<Growth>();
			job->Skin = m_Ball;
			job->Of.Style = MakeHairDo(name, *m_Ball).Style;
			job->Recipe = HairRecipe(job->Of.Style, nullptr);
			card.Job = Growth::Start(std::move(job));
			card.Asked = true;
			return nullptr;
		}
		if (!card.Job || !card.Job->Done) return nullptr;
		const Ref<Grown> grown = Finish(std::move(card.Job->Result));
		card.Job = nullptr;
		if (!grown->Shown) return nullptr;
		if (!m_Painter) {
			m_Painter = CreateScope<MaterialPreviewRenderer>();
			m_Painter->SetAutoRotate(false);
			m_Painter->SetResolution(256, 256);
			m_Painter->SetBackgroundColor({ 0.27f, 0.3f, 0.32f, 1.0f });
			m_Painter->SetLightIntensity(3.5f);
		}
		std::vector<Ref<Mesh>> meshes = HairStudio::MeshesOf(*m_Ball);
		std::vector<Ref<MaterialAsset>> materials(meshes.size(), m_Clay);
		meshes.insert(meshes.end(), grown->Shown->GetMeshes().begin(), grown->Shown->GetMeshes().end());
		materials.insert(materials.end(), grown->Materials.begin(), grown->Materials.end());
		std::vector<uint32_t> slots(meshes.size());
		for (uint32_t i = 0; i < slots.size(); i++) slots[i] = i;
		m_Painter->SetPreviewModel(Model::CreateFromMeshes(std::move(meshes), std::move(slots)));
		m_Painter->SetSubmeshMaterials(materials);
		// From behind for what is tied there
		const std::string_view group = std::find_if(HairPresets().begin(), HairPresets().end(), [&](const HairPreset& p) { return std::string_view(p.Name) == name; })->Group;
		const float yaw = group == "Tied" ? 2.3f : -0.55f, distance = group == "Short" ? 0.62f : 0.95f;
		const glm::mat4 turn = glm::rotate(glm::rotate(glm::mat4(1.0f), 0.12f, glm::vec3(1, 0, 0)), yaw, glm::vec3(0, 1, 0)) * glm::translate(glm::mat4(1.0f), glm::vec3(0, group == "Short" ? 0.0f : 0.1f, 0));
		m_Painter->SetView(turn, distance, 0.05f, 3.0f);
		card.Picture = m_Painter->RenderToTexture(m_Clay);
		return card.Picture;
	}

	void HairStudioPanel::DrawLibrary() {
		ImGui::TextUnformatted("Start From");
		if (m_Starts) { ImGui::SameLine(); ImGui::TextColored(UI::Colors::Primary().ToImVec4(), "choose one"); }
		ImGui::Spacing();
		ImGui::BeginChild("##cards");
		constexpr float kGap = 6.0f;
		const float avail = ImGui::GetContentRegionAvail().x, line = ImGui::GetTextLineHeight();
		const int columns = std::max(1, static_cast<int>((avail + kGap) / (96.0f + kGap)));
		const float side = std::max(48.0f, (avail - kGap * (columns - 1)) / columns);
		const char* group = "";
		int shown = 0;
		for (const HairPreset& preset : HairPresets()) {
			if (std::string_view(group) != preset.Group) {
				group = preset.Group;
				shown = 0;
				ImGui::TextDisabled("%s", group);
			}
			if (shown++ % columns) ImGui::SameLine(0, kGap);
			ImGui::PushID(preset.Name);
			const ImVec2 at = ImGui::GetCursorScreenPos(), end(at.x + side, at.y + side), all(end.x, end.y + line + 6.0f);
			const bool pressed = ImGui::InvisibleButton((std::string(preset.Name) + "##card").c_str(), ImVec2(side, side + line + 6.0f));
			const bool hovered = ImGui::IsItemHovered();
			if (ImGui::IsItemVisible()) {
				ImDrawList* dl = ImGui::GetWindowDrawList();
				dl->AddRectFilled(at, all, (hovered ? UI::Colors::BgHover() : UI::Colors::BgCard()).ToImU32(), 6.0f);
				if (const Ref<Texture2D> picture = Picture(preset.Name)) dl->AddImageRounded((ImTextureID)(intptr_t)picture->GetRendererID(), at, end, ImVec2(0, 1), ImVec2(1, 0), IM_COL32_WHITE, 6.0f);
				const float width = ImGui::CalcTextSize(preset.Name).x;
				dl->AddText(ImVec2(at.x + std::max(4.0f, (side - width) * 0.5f), end.y + 3.0f), UI::Colors::TextPrimary().ToImU32(), preset.Name);
				if (hovered) dl->AddRect(at, all, UI::Colors::Primary().ToImU32(), 6.0f, 0, 1.5f);
			}
			if (hovered) ImGui::SetTooltip("%s\n%s\nUndo brings back what there is now", preset.Name, preset.Help);
			ImGui::PopID();
			if (pressed) LoadPreset(preset.Name);
		}
		ImGui::EndChild();
	}

}
