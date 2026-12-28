#include "stpch.h"
#include "ScanMakerWindow.h"

#include "Core/JobSystem/JobSystem.h"
#include "Nature/Scan.h"
#include "Panels/ContentBrowser/ContentBrowserPayload.h"
#include "Project/Project.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/Controls/ValueSlider.h"
#include "UI/Icons/Icons.h"
#include "UI/LunexUI.h"
#include "UI/UIWidgets.h"
#include "Utils/PlatformUtils.h"

#include <imgui.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstring>

namespace Lunex {

	struct ScanMakerWindow::Task {
		std::atomic<bool> Done = false;
		bool Making = false, Ok = false;
		Nature::Sheet Sheet;                     // what was read
		std::filesystem::path Folder;
		std::string Error;
	};

	namespace {
		std::string Lower(std::string s) {
			for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			return s;
		}
		bool IsPicture(const std::filesystem::path& file) {
			const std::string e = Lower(file.extension().string());
			return e == ".png" || e == ".jpg" || e == ".jpeg" || e == ".tga" || e == ".bmp";
		}
		std::filesystem::path FolderOf(const std::string& name) { return Project::GetActive()->GetAssetDirectory() / "Nature" / name; }

		// The others of the set, by the usual endings of their names
		void Siblings(Nature::SheetSource& source) {
			std::string base = Lower(source.Color.stem().string());
			for (const char* end : { "_basecolor", "_base_color", "_albedo", "_diffuse", "_color", "_diff", "_col" })
				if (base.size() > std::strlen(end) && base.ends_with(end)) { base.resize(base.size() - std::strlen(end)); break; }
			const auto take = [&](std::filesystem::path& to, const std::filesystem::path& file, const std::string& stem, std::initializer_list<const char*> ends) {
				for (const char* end : ends) if (to.empty() && stem == base + end) to = file;
			};
			std::error_code ec;
			for (std::filesystem::directory_iterator it(source.Color.parent_path(), ec), none; !ec && it != none; it.increment(ec)) {
				const std::filesystem::path file = it->path();
				if (!IsPicture(file) || file == source.Color) continue;
				const std::string stem = Lower(file.stem().string());
				take(source.Opacity, file, stem, { "_opacity", "_alpha" });
				take(source.Normal, file, stem, { "_normalgl", "_nor_gl", "_normal", "_nrm", "_n" });
				take(source.Roughness, file, stem, { "_roughness", "_rough" });
				take(source.Occlusion, file, stem, { "_ambientocclusion", "_occlusion", "_ao" });
				take(source.Height, file, stem, { "_displacement", "_height", "_disp" });
				if (source.Normal.empty() && (stem == base + "_normaldx" || stem == base + "_nor_dx")) { source.Normal = file; source.NormalFlipped = true; }
			}
			// (a set that has both: the OpenGL one)
			if (const std::string n = Lower(source.Normal.stem().string()); n.ends_with("gl")) source.NormalFlipped = false;
		}
	}

	void ScanMakerWindow::Open(bool skins) {
		*this = {};
		m_Open = true;
		m_Skins = skins;
	}

	void ScanMakerWindow::Choose(const std::filesystem::path& color) {
		m_Source = {};
		m_Source.Color = color;
		Siblings(m_Source);
		m_Name = color.stem().string();
		for (const char* end : { "_Color", "_color", "_diffuse", "_albedo", "_diff" }) if (m_Name.ends_with(end)) { m_Name.resize(m_Name.size() - std::strlen(end)); break; }
		Read();
	}

	void ScanMakerWindow::Read() {
		m_Sheet.reset();
		m_Preview = nullptr;
		m_Error.clear();
		if (m_Source.Color.empty()) return;
		m_Task = std::make_shared<Task>();
		auto work = [task = m_Task, source = m_Source] {
			try { task->Ok = Nature::OpenSheet(source, task->Sheet, task->Error); }
			catch (const std::exception& e) { task->Error = e.what(); }
			task->Done = true;
		};
		if (JobSystem::IsInitialized()) JobSystem::Get().ScheduleIO(std::move(work));
		else work();
	}

	void ScanMakerWindow::Create() {
		m_Error.clear();
		m_Task = std::make_shared<Task>();
		m_Task->Making = true;
		m_Task->Folder = FolderOf(m_Name);
		// (nothing changes the sheet while it is being made)
		auto work = [task = m_Task, source = m_Source, sheet = m_Sheet, skins = m_Skins, meters = m_Meters, depth = m_Depth * 0.01f] {
			try {
				task->Ok = skins ? Nature::MakeSkinScan(source, meters, depth, task->Folder, task->Error)
					: Nature::MakeLeafScan(source, *sheet, task->Folder, task->Error);
			}
			catch (const std::exception& e) { task->Error = e.what(); }
			task->Done = true;
		};
		if (JobSystem::IsInitialized()) JobSystem::Get().ScheduleIO(std::move(work));
		else work();
	}

	void ScanMakerWindow::Show() {
		const Nature::Sheet& s = *m_Sheet;
		// (bottom row first, as the engine loads its images)
		std::vector<uint8_t> rows(s.Rgba.size());
		const size_t row = static_cast<size_t>(s.Width) * 4;
		for (int y = 0; y < s.Height; y++) std::memcpy(&rows[row * y], &s.Rgba[row * (s.Height - 1 - y)], row);
		m_Preview = Texture2D::Create(static_cast<uint32_t>(s.Width), static_cast<uint32_t>(s.Height));
		if (m_Preview) m_Preview->SetData(rows.data(), static_cast<uint32_t>(rows.size()));
	}

	bool ScanMakerWindow::FileRow(const char* label, std::filesystem::path& path, const char* help) {
		bool changed = false;
		ImGui::PushID(label);
		UI::BeginPropertyRow(label, help);
		const std::string shown = path.empty() ? std::string("Choose...") : path.filename().string();
		const float clear = path.empty() ? 0.0f : ImGui::GetFrameHeight() + 4.0f;
		if (ImGui::Button(shown.c_str(), ImVec2(std::max(1.0f, ImGui::GetContentRegionAvail().x - clear), 0))) {
			const std::string file = FileDialogs::OpenFile("Images (*.png;*.jpg;*.tga;*.bmp)\0*.png;*.jpg;*.jpeg;*.tga;*.bmp\0");
			if (!file.empty()) { path = file; changed = true; }
		}
		if (ImGui::IsItemHovered() && !path.empty()) ImGui::SetTooltip("%s", path.string().c_str());
		if (ImGui::BeginDragDropTarget()) {
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
				const std::filesystem::path file = static_cast<const ContentBrowserPayload*>(payload->Data)->FilePath;
				if (IsPicture(file)) { path = file; changed = true; }
			}
			ImGui::EndDragDropTarget();
		}
		if (!path.empty()) {
			ImGui::SameLine(0, 4);
			if (UI::RemoveButton()) { path.clear(); changed = true; }
		}
		UI::EndPropertyRow();
		ImGui::PopID();
		return changed;
	}

	void ScanMakerWindow::DrawSheet() {
		const ImVec2 at = ImGui::GetCursorScreenPos(), room = ImGui::GetContentRegionAvail();
		ImDrawList* dl = ImGui::GetWindowDrawList();
		if (!m_Sheet || !m_Preview || room.x < 16.0f || room.y < 16.0f) {
			ImGui::TextDisabled(m_Task && !m_Task->Making ? "Reading..." : "Choose the color picture");
			return;
		}
		const float k = std::min(room.x / m_Sheet->Width, room.y / m_Sheet->Height);
		const ImVec2 size(m_Sheet->Width * k, m_Sheet->Height * k), p(at.x + (room.x - size.x) * 0.5f, at.y + (room.y - size.y) * 0.5f), q(p.x + size.x, p.y + size.y);
		dl->PushClipRect(p, q, true);
		for (int y = 0; y * 12.0f < size.y; y++) for (int x = 0; x * 12.0f < size.x; x++)
			dl->AddRectFilled(ImVec2(p.x + x * 12.0f, p.y + y * 12.0f), ImVec2(p.x + x * 12.0f + 12.0f, p.y + y * 12.0f + 12.0f), (x + y) & 1 ? IM_COL32(70, 70, 74, 255) : IM_COL32(52, 52, 56, 255));
		dl->PopClipRect();
		dl->AddImage((ImTextureID)(intptr_t)m_Preview->GetRendererID(), p, q, ImVec2(0, 1), ImVec2(1, 0));
		if (m_Skins) return;

		ImGui::SetCursorScreenPos(at);
		ImGui::InvisibleButton("##sheet", room, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
		const bool over = ImGui::IsItemHovered(), busy = m_Task != nullptr;
		const ImVec2 mouse = ImGui::GetIO().MousePos;
		// (image coordinates, from the bottom)
		const glm::vec2 uv = glm::clamp(glm::vec2((mouse.x - p.x) / size.x, (q.y - mouse.y) / size.y), 0.0f, 1.0f);
		std::vector<Nature::SheetCut>& cuts = m_Sheet->Cuts;
		int hovered = -1;
		float smallest = 1e9f;
		for (int i = 0; over && i < static_cast<int>(cuts.size()); i++) {
			const glm::vec4& b = cuts[i].Box;
			const float area = (b.z - b.x) * (b.w - b.y);
			if (uv.x >= b.x && uv.x <= b.z && uv.y >= b.y && uv.y <= b.w && area < smallest) { hovered = i; smallest = area; }
		}

		for (int i = 0; i < static_cast<int>(cuts.size()); i++) {
			const Nature::SheetCut& cut = cuts[i];
			const ImVec2 a(p.x + cut.Box.x * size.x, q.y - cut.Box.w * size.y), b(p.x + cut.Box.z * size.x, q.y - cut.Box.y * size.y), c((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
			const ImU32 color = cut.On ? UI::Colors::Primary().ToImU32() : IM_COL32(130, 130, 134, 170);
			dl->AddRect(a, b, color, 0.0f, 0, i == hovered ? 2.5f : 1.5f);
			const std::string number = std::to_string(i + 1);
			dl->AddRectFilled(a, ImVec2(a.x + ImGui::CalcTextSize(number.c_str()).x + 6.0f, a.y + ImGui::GetTextLineHeight()), IM_COL32(20, 20, 22, 210));
			dl->AddText(ImVec2(a.x + 3.0f, a.y), color, number.c_str());
			if (!cut.On) continue;
			// From the base to the tip
			const ImVec2 way = cut.Up == 0 ? ImVec2(0, -1) : cut.Up == 1 ? ImVec2(1, 0) : cut.Up == 2 ? ImVec2(0, 1) : ImVec2(-1, 0);
			const float reach = (cut.Up & 1 ? b.x - a.x : b.y - a.y) * 0.35f, head = std::min(9.0f, reach * 0.5f);
			const ImVec2 base(c.x - way.x * reach, c.y - way.y * reach), tip(c.x + way.x * reach, c.y + way.y * reach), neck(tip.x - way.x * head, tip.y - way.y * head);
			dl->AddLine(base, neck, color, 2.0f);
			dl->AddTriangleFilled(tip, ImVec2(neck.x - way.y * head * 0.6f, neck.y + way.x * head * 0.6f), ImVec2(neck.x + way.y * head * 0.6f, neck.y - way.x * head * 0.6f), color);
			dl->AddCircleFilled(base, 3.0f, color);
		}
		if (over && !m_Adding) ImGui::SetTooltip(hovered >= 0 ? "Click: use it or not\nRight click or R: turn its arrow\nDelete: remove it" : "Drag: a new box");
		if (busy) return;

		if (hovered >= 0) {
			if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) cuts[hovered].On = !cuts[hovered].On;
			if (ImGui::IsMouseClicked(ImGuiMouseButton_Right) || ImGui::IsKeyPressed(ImGuiKey_R, false)) cuts[hovered].Up = (cuts[hovered].Up + 1) % 4;
			if (ImGui::IsKeyPressed(ImGuiKey_Delete, false)) cuts.erase(cuts.begin() + hovered);
		}
		else if (over && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) { m_Adding = true; m_From = uv; }
		if (m_Adding) {
			const glm::vec2 low = glm::min(m_From, uv), high = glm::max(m_From, uv);
			dl->AddRect(ImVec2(p.x + low.x * size.x, q.y - high.y * size.y), ImVec2(p.x + high.x * size.x, q.y - low.y * size.y), IM_COL32_WHITE);
			if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
				m_Adding = false;
				const glm::vec4 box(low, high);
				if ((high.x - low.x) * size.x > 6.0f && (high.y - low.y) * size.y > 6.0f) cuts.push_back({ box, Nature::GuessUp(*m_Sheet, box, m_Alpha), true });
			}
		}
	}

	bool ScanMakerWindow::Draw(std::string& made) {
		if (!m_Open) return false;
		if (m_Task && m_Task->Done) {
			const std::shared_ptr<Task> task = std::move(m_Task);
			if (!task->Ok) m_Error = task->Error;
			else if (task->Making) {
				made = UI::StoredAssetPath(task->Folder);
				Nature::OpenScan(made, task->Folder);   // (recipes find it by this name from now on)
				m_Open = false;
				return true;
			}
			else {
				m_Sheet = std::make_shared<Nature::Sheet>(std::move(task->Sheet));
				m_Alpha = 0.35f; m_Gap = 3;
				Show();
			}
		}

		ImGui::SetNextWindowSize(ImVec2(940, 640), ImGuiCond_Appearing);
		if (ImGui::Begin("New From Texture", &m_Open, ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings)) {
			ImGui::BeginChild("##values", ImVec2(340, 0));
			ImGui::BeginDisabled(m_Task != nullptr);
			int kind = m_Skins ? 1 : 0;
			if (UI::PropertyDropdown("Type", kind, std::vector<std::string>{ "Leaves or twigs", "Bark or stone" }, "A sheet with holes around what is in it, or a picture that repeats")) m_Skins = kind == 1;
			std::filesystem::path color = m_Source.Color;
			if (FileRow("Color", color, "The others of its set are found by their names")) {
				if (color.empty()) { m_Source.Color.clear(); Read(); }
				else Choose(color);
			}
			if (!m_Skins && FileRow("Opacity", m_Source.Opacity, "Only when the color picture has no alpha")) Read();
			FileRow("Normal", m_Source.Normal, "Optional");
			UI::PropertyCheckbox("DirectX Normal", m_Source.NormalFlipped, "Its green points down");
			FileRow("Roughness", m_Source.Roughness, "Optional");
			FileRow("Occlusion", m_Source.Occlusion, "Optional: ambient occlusion");
			if (m_Skins) {
				FileRow("Height", m_Source.Height, "Optional: without it, from the light and dark of the color");
				UI::PropertyFloat("Width (m)", m_Meters.x, 0.01f, 0.01f, 100.0f, "What the picture covers");
				UI::PropertyFloat("Height (m)", m_Meters.y, 0.01f, 0.01f, 100.0f, "What the picture covers");
				UI::PropertyFloat("Depth (cm)", m_Depth, 0.05f, 0.0f, 100.0f, "From its lowest to its highest place");
			}
			else if (m_Sheet) {
				bool again = false;
				UI::BeginPropertyRow("Opacity Over", "What counts as part of a cut");
				ImGui::SetNextItemWidth(-FLT_MIN);
				again |= UI::SliderFloat("##alpha", &m_Alpha, 0.02f, 0.95f, "%.2f");
				UI::EndPropertyRow();
				UI::BeginPropertyRow("Gap", "Pieces this close are one cut");
				ImGui::SetNextItemWidth(-FLT_MIN);
				again |= UI::SliderInt("##gap", &m_Gap, 0, 24);
				UI::EndPropertyRow();
				if (again) Nature::FindCuts(*m_Sheet, m_Alpha, m_Gap, 0.002f);
				const auto used = std::count_if(m_Sheet->Cuts.begin(), m_Sheet->Cuts.end(), [](const Nature::SheetCut& c) { return c.On; });
				ImGui::TextDisabled("%d of %d cuts", static_cast<int>(used), static_cast<int>(m_Sheet->Cuts.size()));
			}
			UI::PropertyText("Name", m_Name);

			std::string wrong;
			if (!Project::GetActive()) wrong = "Open a project first";
			else if (m_Source.Color.empty()) wrong = "Choose the color picture";
			else if (m_Name.empty() || m_Name.find_first_of("\\/:*?\"<>|") != std::string::npos || m_Name.front() == '.' || m_Name.back() == '.' || m_Name.back() == ' ') wrong = "Give it a name that a folder can have";
			else if (std::error_code ec; !m_Task && std::filesystem::exists(FolderOf(m_Name), ec)) wrong = "The project has one with that name";
			else if (!m_Skins && (!m_Sheet || std::none_of(m_Sheet->Cuts.begin(), m_Sheet->Cuts.end(), [](const Nature::SheetCut& c) { return c.On; }))) wrong = "There is no cut to make";
			ImGui::BeginDisabled(!wrong.empty());
			if (UI::ButtonBlock("Create", UI::ButtonVariant::Primary)) Create();
			ImGui::EndDisabled();
			ImGui::EndDisabled();
			if (m_Task) { UI::Spinner("##making"); ImGui::SameLine(); ImGui::TextDisabled(m_Task->Making ? "Making it..." : "Reading..."); }
			else if (!m_Error.empty()) UI::TextWrapped(m_Error, UI::TextVariant::Muted);
			else if (!wrong.empty()) UI::TextWrapped(wrong, UI::TextVariant::Muted);
			ImGui::EndChild();

			ImGui::SameLine();
			ImGui::BeginChild("##picture", ImVec2(0, 0), false, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
			DrawSheet();
			ImGui::EndChild();
		}
		ImGui::End();
		return false;
	}

}
