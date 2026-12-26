#include "stpch.h"
#include "PhysicsPage.h"

#include "UI/Controls/ValueSlider.h"
#include "Panels/Settings/SettingsSection.h"
#include "UI/LunexUI.h"

#include "Physics/PhysicsConfig.h"
#include "Physics/PhysicsCore.h"
#include "Physics/PhysicsLayers.h"

#include <imgui.h>

namespace Lunex {

	namespace {
		// A name for each layer and, on its row, which of the others it collides with
		void DrawLayers() {
			PhysicsLayers::Config& config = PhysicsLayers::Get();
			static bool s_ShowAll = false;
			std::vector<int> rows;
			for (int i = 0; i < PhysicsLayers::kCount; i++) if (s_ShowAll || !config.Names[i].empty()) rows.push_back(i);

			const float box = ImGui::GetFrameHeight(), name = 130.0f;
			const ImVec2 start = ImGui::GetCursorScreenPos();
			for (size_t c = 0; c < rows.size(); c++) {
				const std::string number = std::to_string(rows[rows.size() - 1 - c]);
				const ImVec2 size = ImGui::CalcTextSize(number.c_str());
				ImGui::GetWindowDrawList()->AddText(ImVec2(start.x + 26.0f + name + static_cast<float>(c) * (box + 2.0f) + (box - size.x) * 0.5f, start.y), ImGui::GetColorU32(ImGuiCol_TextDisabled), number.c_str());
			}
			ImGui::Dummy(ImVec2(0.0f, ImGui::GetTextLineHeight()));
			for (const int i : rows) {
				ImGui::PushID(i);
				ImGui::AlignTextToFramePadding();
				ImGui::TextDisabled("%d", i);
				ImGui::SameLine(22.0f + ImGui::GetCursorStartPos().x);
				char text[64];
				strncpy_s(text, config.Names[i].c_str(), _TRUNCATE);
				ImGui::SetNextItemWidth(name - 8.0f);
				if (ImGui::InputTextWithHint("##name", "Not used", text, sizeof(text))) config.Names[i] = text;
				if (i == 0 && config.Names[0].empty() && !ImGui::IsItemActive()) config.Names[0] = "Default";
				// (each pair once: a triangle)
				for (size_t c = 0; c < rows.size(); c++) {
					const int j = rows[rows.size() - 1 - c];
					if (j < i) break;
					ImGui::SameLine(0.0f, 0.0f);
					ImGui::SetCursorScreenPos(ImVec2(start.x + 26.0f + name + static_cast<float>(c) * (box + 2.0f), ImGui::GetCursorScreenPos().y));
					ImGui::PushID(j);
					bool collide = PhysicsLayers::Collide(i, j);
					if (UI::Checkbox("##c", &collide)) PhysicsLayers::SetCollide(i, j, collide);
					if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s %s %s", PhysicsLayers::Name(i).c_str(), collide ? "collides with" : "goes through", PhysicsLayers::Name(j).c_str());
					ImGui::PopID();
				}
				ImGui::PopID();
			}
			if (ImGui::SmallButton(s_ShowAll ? "Only the ones in use" : "Show the 16 layers")) s_ShowAll = !s_ShowAll;
			UI::TextColored(UI::Colors::TextMuted(), "Bodies and characters take these when the game starts");
		}
	}

	void PhysicsPage::Draw(const SettingsContext&) {
		using namespace UI;
		
		{
			auto& physicsCore = PhysicsCore::Get();
			PhysicsConfig config = physicsCore.GetConfig();
			bool configChanged = false;
			if (Settings::BeginSection("World Gravity")) {
			
			glm::vec3 gravity = config.Gravity;
			if (PropertyFloat("Gravity X", gravity.x, 0.1f, -100.0f, 100.0f, "Horizontal gravity (m/s^2)")) {
				config.Gravity.x = gravity.x;
				configChanged = true;
			}
			if (PropertyFloat("Gravity Y", gravity.y, 0.1f, -100.0f, 100.0f, "Vertical gravity (m/s^2), -9.81 = Earth")) {
				config.Gravity.y = gravity.y;
				configChanged = true;
			}
			if (PropertyFloat("Gravity Z", gravity.z, 0.1f, -100.0f, 100.0f, "Depth gravity (m/s^2)")) {
				config.Gravity.z = gravity.z;
				configChanged = true;
			}
			
			// Gravity presets
			AddSpacing(SpacingValues::XS);
			Text("Presets:");
			AddSpacing(SpacingValues::XS);
			
			if (Button("Earth", ButtonVariant::Outline)) {
				config.Gravity = glm::vec3(0.0f, -9.81f, 0.0f);
				configChanged = true;
			}
			SameLine();
			if (Button("Moon", ButtonVariant::Outline)) {
				config.Gravity = glm::vec3(0.0f, -1.62f, 0.0f);
				configChanged = true;
			}
			SameLine();
			if (Button("Mars", ButtonVariant::Outline)) {
				config.Gravity = glm::vec3(0.0f, -3.72f, 0.0f);
				configChanged = true;
			}
			SameLine();
			if (Button("Zero-G", ButtonVariant::Outline)) {
				config.Gravity = glm::vec3(0.0f, 0.0f, 0.0f);
				configChanged = true;
			}
				Settings::EndSection();
			}
			if (Settings::BeginSection("Collision Layers")) {
				DrawLayers();
				Settings::EndSection();
			}
			if (Settings::BeginSection("Simulation")) {
			
			const char* timestepOptions[] = { "30 Hz", "60 Hz", "120 Hz", "240 Hz" };
			float timestepValues[] = { 1.0f / 30.0f, 1.0f / 60.0f, 1.0f / 120.0f, 1.0f / 240.0f };
			int timestepIdx = 1;
			for (int i = 0; i < 4; i++) {
				if (std::abs(timestepValues[i] - config.FixedTimestep) < 0.0001f) { timestepIdx = i; break; }
			}
			if (PropertyDropdown("Fixed Timestep", timestepIdx, timestepOptions, 4, "Physics simulation frequency")) {
				config.FixedTimestep = timestepValues[timestepIdx];
				configChanged = true;
			}
			
			float maxSubStepsF = static_cast<float>(config.MaxSubSteps);
			if (PropertyFloat("Max Substeps", maxSubStepsF, 1.0f, 1.0f, 60.0f, "Maximum physics substeps per frame")) {
				config.MaxSubSteps = static_cast<int>(maxSubStepsF);
				configChanged = true;
			}
			
			float solverIterF = static_cast<float>(config.SolverIterations);
			if (PropertyFloat("Solver Iterations", solverIterF, 1.0f, 1.0f, 100.0f, "Higher = more stable stacking, slower")) {
				config.SolverIterations = static_cast<int>(solverIterF);
				configChanged = true;
			}
				Settings::EndSection();
			}
			if (Settings::BeginSection("Continuous Collision Detection")) {
			
			if (PropertyFloat("Motion Threshold", config.DefaultCcdMotionThreshold, 0.01f, 0.0f, 10.0f,
				"Objects moving faster than this (m/frame) use CCD")) {
				configChanged = true;
			}
			
			if (PropertyFloat("Swept Sphere Radius", config.DefaultCcdSweptSphereRadius, 0.01f, 0.0f, 5.0f,
				"Radius for CCD swept sphere test")) {
				configChanged = true;
			}
				Settings::EndSection();
			}
			if (Settings::BeginSection("Debug")) {
			
			bool debugDraw = config.EnableDebugDraw;
			if (PropertyCheckbox("Debug Draw", debugDraw, "Render physics debug wireframes")) {
				config.EnableDebugDraw = debugDraw;
				configChanged = true;
			}
				Settings::EndSection();
			}
			if (Settings::BeginSection("Statistics")) {
			
			auto* world = physicsCore.GetWorld();
			if (world) {
				TextColored(Colors::TextSecondary(), "  Rigid Bodies: %d", world->GetNumRigidBodies());
				TextColored(Colors::TextSecondary(), "  Contact Manifolds: %d", world->GetNumManifolds());
				TextColored(Colors::TextSecondary(), "  Sim Steps (total): %d", physicsCore.GetSimulationSteps());
			} else {
				TextColored(Colors::TextMuted(), "  Physics not initialized");
			}
				Settings::EndSection();
			}

			if (configChanged) {
				physicsCore.SetConfig(config);
			}
		}
	}

}
