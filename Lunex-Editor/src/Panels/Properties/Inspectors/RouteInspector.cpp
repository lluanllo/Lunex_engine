#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Scene/Systems/RouteSystem.h"
#include "Viewport/CurveTool.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/LunexUI.h"

#include <imgui.h>

#include <algorithm>

// Curve: the points something walks along (drawn in the viewport while selected)
// Route: the entity walks along a curve, stops on it and attends who uses it

namespace Lunex::Inspectors {

	void DrawCurve(Entity entity, InspectorContext&) {
		using namespace UI;
		ComponentDrawer::Draw<CurveComponent>("Curve", entity, [](CurveComponent& c) {
			ComponentDrawer::BeginIndent();
			PropertyEnum("Kind", c.Kind, { "Catmull-Rom", "Bezier", "Linear" });
			PropertyCheckbox("Closed", c.Closed, "The last point joins the first (three or more)");

			int remove = -1, insert = -1;
			for (int i = 0; i < static_cast<int>(c.Points.size()); i++) {
				Math::SplinePoint& p = c.Points[static_cast<size_t>(i)];
				ImGui::PushID(i);
				PropertyVec3("Point " + std::to_string(i), p.Position, 0.05f, "From the entity");
				if (c.Kind == Math::SplineKind::Bezier) {
					PropertyVec3("Tangent In", p.TangentIn, 0.05f, "Handle towards the point before, from this one");
					PropertyVec3("Tangent Out", p.TangentOut, 0.05f, "Handle towards the next point");
				}
				if (ImGui::SmallButton("Insert after")) insert = i;
				ImGui::SameLine();
				if (ImGui::SmallButton("Remove")) remove = i;
				ImGui::PopID();
			}
			if (insert >= 0) {
				const size_t i = static_cast<size_t>(insert);
				Math::SplinePoint p = c.Points[i];
				p.Position = i + 1 < c.Points.size() ? glm::mix(p.Position, c.Points[i + 1].Position, 0.5f) : p.Position + glm::vec3(1.0f, 0.0f, 0.0f);
				c.Points.insert(c.Points.begin() + insert + 1, p);
			}
			if (remove >= 0) c.Points.erase(c.Points.begin() + remove);
			if (ImGui::Button("Add Point", ImVec2(-1.0f, 0.0f))) {
				Math::SplinePoint p = c.Points.empty() ? Math::SplinePoint{} : c.Points.back();
				if (!c.Points.empty()) p.Position += glm::vec3(1.0f, 0.0f, 0.0f);
				c.Points.push_back(p);
			}
			ComponentDrawer::EndIndent();
		});
	}

	void DrawRoute(Entity entity, InspectorContext&) {
		using namespace UI;
		ComponentDrawer::Draw<RouteComponent>("Route", entity, [entity](RouteComponent& c) mutable {
			ComponentDrawer::BeginIndent();
			PropertyCheckbox("Enabled", c.Enabled);
			PropertyEntity("Curve", entity.GetScene(), c.Curve, "This entity", false);
			if (!RouteSystem::CurveEntity(*entity.GetScene(), entity)) {
				TextColored(Colors::Warning(), "It has no curve to walk along");
				if (ImGui::Button("Draw a Curve", ImVec2(-1.0f, 0.0f))) {
					Entity walker = entity;
					Entity curve = walker.GetScene()->CreateEntity(walker.GetName() + " Route");
					curve.AddComponent<CurveComponent>().Points.clear();
					curve.GetComponent<TransformComponent>().Translation = glm::vec3(entity.GetScene()->GetWorldTransform(entity)[3]);
					// (creating the entity may have moved the components)
					walker.GetComponent<RouteComponent>().Curve = curve.GetUUID();
					CurveTool::DrawNext();
					ComponentDrawer::EndIndent();
					return;
				}
			}
			PropertyEnum("Mode", c.Mode, { "Loop", "Ping Pong", "Once", "Held" });
			if (c.Mode == Route::Mode::Held) {
				PropertySlider("Place", c.Start, 0.0f, 1.0f, "%.3f", "Where on the curve it is kept, also while editing. Key it in the Sequencer (Place on Curve), or set it from a script or a blueprint:\na camera on a rail, a train, a lift");
				PropertyCheckbox("Look Along", c.FaceMovement, "It looks where the curve goes. Off: it keeps its own rotation, which can be keyed too");
				if (entity.HasComponent<CharacterController3DComponent>() || entity.HasComponent<NavAgentComponent>())
					TextColored(Colors::Warning(), "One that walks by itself cannot be held: use another mode");
				ComponentDrawer::EndIndent();
				return;
			}
			PropertyFloat("Speed", c.Speed, 0.05f, 0.0f, 1000.0f, "Meters per second");
			PropertySlider("Start", c.Start, 0.0f, 1.0f, "%.2f", "Where on the curve it starts: several characters spread over one");
			PropertyCheckbox("Face Movement", c.FaceMovement, "A Nav Agent turns as its own setting says");
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Interaction (with an Interactable)");
			ComponentDrawer::BeginIndent();
			PropertyCheckbox("Pause On Interact", c.PauseOnInteract, "Using it makes it stop, attend, and go back to its route");
			if (c.PauseOnInteract) {
				PropertyFloat("Interact Time", c.InteractTime, 0.1f, 0.0f, 3600.0f, "Seconds that it attends. 0: until a script or blueprint resumes it");
				PropertyCheckbox("Face Interactor", c.FaceInteractor);
			}
			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Stops");
			ComponentDrawer::BeginIndent();
			int remove = -1;
			for (int i = 0; i < static_cast<int>(c.Stops.size()); i++) {
				Route::Stop& s = c.Stops[static_cast<size_t>(i)];
				ImGui::PushID(i);
				ImGui::Text("Stop %d", i);
				ImGui::SameLine();
				if (ImGui::SmallButton("Remove")) remove = i;
				PropertySlider("At", s.At, 0.0f, 1.0f, "%.2f", "Where on the curve");
				PropertyFloat("Wait", s.Wait, 0.1f, 0.0f, 3600.0f, "Seconds");
				PropertyText("Animation", s.Animation);
				if (ImGui::IsItemHovered()) ImGui::SetTooltip("Clip (or montage, with an animation graph) played on arrival");
				PropertyText("Send Event", s.Event);
				if (ImGui::IsItemHovered()) ImGui::SetTooltip("Custom Event (blueprints) and OnEvent (C++ scripts) of this entity");
				PropertyFloat("Speed", s.Speed, 0.05f, 0.0f, 1000.0f, "From here to the next stop with a speed. 0: no change");
				ImGui::PopID();
			}
			if (remove >= 0) c.Stops.erase(c.Stops.begin() + remove);
			if (ImGui::Button("Add Stop", ImVec2(-1.0f, 0.0f))) c.Stops.emplace_back();
			ComponentDrawer::EndIndent();
		});
	}

}
