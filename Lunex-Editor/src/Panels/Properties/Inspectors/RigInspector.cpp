#include "stpch.h"
#include "Panels/Properties/Inspectors.h"
#include "UI/Icons/Icons.h"

#include "UI/Controls/ValueSlider.h"
#include "UI/LunexUI.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PropertyFields.h"
#include "Scene/Components.h"
#include "Assets/Animation/RigAsset.h"
#include "Panels/ContentBrowser/ContentBrowserPayload.h"
#include "Project/Project.h"

#include <glm/gtc/constants.hpp>
#include <imgui.h>

#include <algorithm>
#include <filesystem>

// Rig: Blender-style bone constraints, IK settings, drivers and custom properties

namespace Lunex::Inspectors {

	namespace {
		using namespace Anim;

		const std::vector<std::string> kConstraintNames = {
			"Copy Location", "Copy Rotation", "Copy Scale", "Copy Transforms",
			"Limit Location", "Limit Rotation", "Limit Scale", "Limit Distance",
			"Damped Track", "Locked Track", "Track To", "Stretch To",
			"Child Of", "Transformation", "Maintain Volume", "Floor", "Inverse Kinematics" };
		const std::vector<std::string> kSpaces = { "World Space", "Pose Space", "Local With Parent", "Local Space", "Local (Owner Orientation)" };
		const std::vector<std::string> kAxes = { "X", "Y", "Z", "-X", "-Y", "-Z" };
		const std::vector<std::string> kAxes3 = { "X", "Y", "Z" };
		// Rotation modes in menu order and their enum values
		const std::vector<std::string> kRotModes = { "Quaternion (WXYZ)", "XYZ Euler", "XZY Euler", "YXZ Euler", "YZX Euler", "ZXY Euler", "ZYX Euler", "Axis Angle" };
		const RotationMode kRotModeValues[] = { RotationMode::Quaternion, RotationMode::XYZ, RotationMode::XZY, RotationMode::YXZ,
			RotationMode::YZX, RotationMode::ZXY, RotationMode::ZYX, RotationMode::AxisAngle };
		const std::vector<std::string> kEulerOrders = { "Default", "XYZ", "XZY", "YXZ", "YZX", "ZXY", "ZYX" };
		const std::vector<std::string> kDriverTypes = { "Averaged Value", "Sum Values", "Scripted Expression", "Minimum Value", "Maximum Value" };
		const std::vector<std::string> kVarTypes = { "Single Property", "Transform Channel", "Rotational Difference", "Distance" };
		const std::vector<std::string> kChannels = { "X Location", "Y Location", "Z Location", "X Rotation", "Y Rotation", "Z Rotation", "W Rotation", "X Scale", "Y Scale", "Z Scale", "Average Scale" };
		const std::vector<std::string> kDriverSpaces = { "World Space", "Transform Space", "Local Space" };
		const std::vector<std::string> kDriverRotModes = { "Auto Euler", "XYZ Euler", "XZY Euler", "YXZ Euler", "YZX Euler", "ZXY Euler", "ZYX Euler", "Quaternion", "Swing and X Twist", "Swing and Y Twist", "Swing and Z Twist" };
		const std::vector<std::string> kAnimProps = { "location", "rotation_quaternion", "rotation_euler", "rotation_axis_angle", "scale" };

		bool Angle(const char* label, float& radians) {
			float deg = glm::degrees(radians);
			if (!UI::PropertyFloat(label, deg, 0.5f)) return false;
			radians = glm::radians(deg);
			return true;
		}

		bool Bools3(const char* label, bool (&v)[3]) {
			bool changed = false;
			UI::BeginPropertyRow(label);
			ImGui::PushID(label);
			for (int i = 0; i < 3; i++) {
				if (i) ImGui::SameLine();
				changed |= UI::Checkbox(kAxes3[i].c_str(), &v[i]);
			}
			ImGui::PopID();
			UI::EndPropertyRow();
			return changed;
		}

		bool BoneDropdown(const char* label, std::string& bone, const std::vector<std::string>& bones, const char* none = "None") {
			std::vector<std::string> options{ none };
			options.insert(options.end(), bones.begin(), bones.end());
			int index = 0;
			for (size_t i = 0; i < bones.size(); i++) if (bones[i] == bone) index = int(i) + 1;
			if (!UI::PropertyDropdown(label, index, options)) return false;
			bone = index == 0 ? std::string() : bones[index - 1];
			return true;
		}

		std::vector<std::string> BonesOf(Entity entity) {
			std::vector<std::string> names;
			if (entity && entity.HasComponent<RigComponent>()) {
				const auto& rig = entity.GetComponent<RigComponent>();
				if (rig.Bridge) for (const auto& b : rig.Bridge->GetArmature()->Bones) names.push_back(b.Name);
			}
			return names;
		}

		// Target: another entity (and optionally one of its bones) or a bone of this rig
		bool Target(const char* label, Scene* scene, ConstraintTarget& t, const std::vector<std::string>& ownBones) {
			bool changed = false;
			ImGui::PushID(label);
			uint64_t id = t.External ? t.Entity : 0;
			if (UI::PropertyEntity(label, scene, id, "This Rig", false)) { t.External = id != 0; t.Entity = id; t.BoneName.clear(); changed = true; }
			const std::vector<std::string> bones = t.External ? BonesOf(scene->GetEntityByUUID(UUID(t.Entity))) : ownBones;
			if (!t.External || !bones.empty()) changed |= BoneDropdown("Bone", t.BoneName, bones, t.External ? "Object" : "None");
			if (!t.BoneName.empty()) changed |= UI::PropertySlider("Head/Tail", t.HeadTail, 0.0f, 1.0f);
			ImGui::PopID();
			return changed;
		}

		bool Mix(const char* label, Constraint::Mix& mix, std::initializer_list<std::pair<Constraint::Mix, const char*>> items) {
			std::vector<std::string> names;
			int index = 0, i = 0;
			for (const auto& [m, name] : items) { names.push_back(name); if (m == mix) index = i; i++; }
			if (!UI::PropertyDropdown(label, index, names)) return false;
			mix = std::data(items)[index].first;
			return true;
		}

		bool ConstraintFields(Constraint& c, Scene* scene, const std::vector<std::string>& bones) {
			bool ch = false;
			const ConstraintType type = c.Type;
			const bool hasTarget = type != ConstraintType::LimitLocation && type != ConstraintType::LimitRotation &&
				type != ConstraintType::LimitScale && type != ConstraintType::MaintainVolume;
			if (hasTarget) ch |= Target("Target", scene, c.Target, bones);

			auto axes = [&](bool invert) {
				ch |= UI::PropertyCheckbox("X", c.UseX); ch |= UI::PropertyCheckbox("Y", c.UseY); ch |= UI::PropertyCheckbox("Z", c.UseZ);
				if (invert) { ch |= UI::PropertyCheckbox("Invert X", c.InvertX); ch |= UI::PropertyCheckbox("Invert Y", c.InvertY); ch |= UI::PropertyCheckbox("Invert Z", c.InvertZ); }
			};
			auto limits = [&](bool angles) {
				const char* minL[3] = { "Min X", "Min Y", "Min Z" };
				const char* maxL[3] = { "Max X", "Max Y", "Max Z" };
				for (int i = 0; i < 3; i++) {
					ch |= UI::PropertyCheckbox(std::string("Use ") + minL[i], c.UseMin[i]);
					if (c.UseMin[i]) ch |= angles ? Angle(minL[i], c.Min[i]) : UI::PropertyFloat(minL[i], c.Min[i], 0.01f);
					ch |= UI::PropertyCheckbox(std::string("Use ") + maxL[i], c.UseMax[i]);
					if (c.UseMax[i]) ch |= angles ? Angle(maxL[i], c.Max[i]) : UI::PropertyFloat(maxL[i], c.Max[i], 0.01f);
				}
			};

			switch (type) {
			case ConstraintType::CopyLocation:
				axes(true); ch |= UI::PropertyCheckbox("Offset", c.UseOffset); break;
			case ConstraintType::CopyRotation: {
				axes(true);
				int order = c.EulerOrder == RotationMode::Quaternion ? 0 : int(c.EulerOrder);
				if (UI::PropertyDropdown("Order", order, kEulerOrders)) { c.EulerOrder = order == 0 ? RotationMode::Quaternion : RotationMode(order); ch = true; }
				ch |= Mix("Mix", c.MixMode, { { Constraint::Mix::Replace, "Replace" }, { Constraint::Mix::Add, "Add" }, { Constraint::Mix::Before, "Before Original" }, { Constraint::Mix::After, "After Original" }, { Constraint::Mix::Offset, "Offset (Legacy)" } });
				break;
			}
			case ConstraintType::CopyScale:
				axes(false); ch |= UI::PropertyFloat("Power", c.Power, 0.01f);
				ch |= UI::PropertyCheckbox("Make Uniform", c.MakeUniform); ch |= UI::PropertyCheckbox("Offset", c.UseOffset); ch |= UI::PropertyCheckbox("Additive", c.AddScale);
				break;
			case ConstraintType::CopyTransforms:
				ch |= UI::PropertyCheckbox("Remove Target Shear", c.RemoveTargetShear);
				ch |= Mix("Mix", c.MixMode, { { Constraint::Mix::Replace, "Replace" }, { Constraint::Mix::BeforeFull, "Before Original (Full)" }, { Constraint::Mix::Before, "Before Original (Aligned)" },
					{ Constraint::Mix::BeforeSplit, "Before Original (Split Channels)" }, { Constraint::Mix::AfterFull, "After Original (Full)" }, { Constraint::Mix::After, "After Original (Aligned)" }, { Constraint::Mix::AfterSplit, "After Original (Split Channels)" } });
				break;
			case ConstraintType::LimitLocation: case ConstraintType::LimitScale:
				limits(false); break;
			case ConstraintType::LimitRotation:
				limits(true); ch |= UI::PropertyCheckbox("Legacy Behavior", c.LegacyRotationLimit); break;
			case ConstraintType::LimitDistance:
				ch |= UI::PropertyFloat("Distance", c.Distance, 0.01f, 0.0f);
				ch |= UI::PropertyDropdown("Clamp Region", reinterpret_cast<int&>(c.DistMode), std::vector<std::string>{ "Inside", "Outside", "On Surface" });
				ch |= UI::PropertyCheckbox("Soft", c.UseSoft); if (c.UseSoft) ch |= UI::PropertyFloat("Soft Distance", c.Soft, 0.01f, 0.0f);
				break;
			case ConstraintType::DampedTrack: {
				int a = int(c.Track); if (UI::PropertyDropdown("Track Axis", a, kAxes)) { c.Track = TrackAxis(a); ch = true; } break;
			}
			case ConstraintType::LockedTrack: {
				int a = int(c.Track); if (UI::PropertyDropdown("To", a, kAxes)) { c.Track = TrackAxis(a); ch = true; }
				int l = int(c.Lock); if (UI::PropertyDropdown("Lock", l, kAxes3)) { c.Lock = TrackAxis(l); ch = true; }
				break;
			}
			case ConstraintType::TrackTo: {
				int a = int(c.Track); if (UI::PropertyDropdown("Track Axis", a, kAxes)) { c.Track = TrackAxis(a); ch = true; }
				int u = int(c.Up); if (UI::PropertyDropdown("Up", u, kAxes3)) { c.Up = TrackAxis(u); ch = true; }
				ch |= UI::PropertyCheckbox("Target Z", c.TargetZ);
				break;
			}
			case ConstraintType::StretchTo:
				ch |= UI::PropertyFloat("Original Length", c.RestLength, 0.01f, 0.0f, 0.0f, "0 = measured on the first frame");
				ch |= UI::PropertyFloat("Volume Variation", c.Bulge, 0.01f, 0.0f);
				ch |= UI::PropertyDropdown("Volume", reinterpret_cast<int&>(c.VolumeMode), std::vector<std::string>{ "XZ", "X", "Z", "None" });
				ch |= UI::PropertyDropdown("Keep Axis", reinterpret_cast<int&>(c.Keep), std::vector<std::string>{ "X", "Z", "Swing" });
				break;
			case ConstraintType::ChildOf:
				ch |= Bools3("Location", c.ChildLoc); ch |= Bools3("Rotation", c.ChildRot); ch |= Bools3("Scale", c.ChildScale);
				if (UI::Button("Set Inverse", UI::ButtonVariant::Default, UI::ButtonSize::Small)) { c.SetInversePending = true; ch = true; }
				ImGui::SameLine();
				if (UI::Button("Clear Inverse", UI::ButtonVariant::Default, UI::ButtonSize::Small)) { c.InverseMatrix = glm::mat4(1.0f); ch = true; }
				break;
			case ConstraintType::Transformation: {
				const std::vector<std::string> kinds = { "Location", "Rotation", "Scale" };
				ch |= UI::PropertyDropdown("Map From", reinterpret_cast<int&>(c.MapFrom), kinds);
				ch |= UI::PropertyVec3("From Min", c.FromMin); ch |= UI::PropertyVec3("From Max", c.FromMax);
				ch |= UI::PropertyDropdown("Map To", reinterpret_cast<int&>(c.MapTo), kinds);
				for (int i = 0; i < 3; i++) {
					const std::string l = std::string(kAxes3[i]) + " From";
					ch |= UI::PropertyDropdown(l, c.MapAxis[i], kAxes3);
				}
				ch |= UI::PropertyVec3("To Min", c.ToMin); ch |= UI::PropertyVec3("To Max", c.ToMax);
				ch |= UI::PropertyCheckbox("Extrapolate", c.Extrapolate);
				break;
			}
			case ConstraintType::MaintainVolume:
				ch |= UI::PropertyDropdown("Mode", reinterpret_cast<int&>(c.VolumeType), std::vector<std::string>{ "Strict", "Uniform", "Single Axis" });
				ch |= UI::PropertyDropdown("Free Axis", c.FreeAxis, kAxes3);
				ch |= UI::PropertyFloat("Volume", c.VolumeValue, 0.01f, 0.001f);
				break;
			case ConstraintType::Floor:
				ch |= UI::PropertyFloat("Offset", c.Offset, 0.01f);
				{ int a = int(c.Track); if (UI::PropertyDropdown("Min/Max", a, kAxes)) { c.Track = TrackAxis(a); ch = true; } }
				ch |= UI::PropertyCheckbox("Use Rotation", c.UseRotation);
				break;
			case ConstraintType::IK:
				ch |= Target("Pole Target", scene, c.PoleTarget, bones);
				if (c.PoleTarget.External || !c.PoleTarget.BoneName.empty()) ch |= Angle("Pole Angle", c.PoleAngle);
				ch |= UI::PropertyInt("Chain Length", c.ChainLength, 0.1f, 0, 255, "0 = up to the root");
				ch |= UI::PropertyCheckbox("Use Tail", c.UseTail);
				ch |= UI::PropertyCheckbox("Stretch", c.UseStretch);
				ch |= UI::PropertySlider("Weight Position", c.Weight, 0.01f, 1.0f);
				ch |= UI::PropertyCheckbox("Rotation", c.UseRotationTarget);
				if (c.UseRotationTarget) ch |= UI::PropertySlider("Weight Rotation", c.OrientWeight, 0.01f, 1.0f);
				ch |= UI::PropertyInt("Iterations", c.Iterations, 1.0f, 1, 10000);
				break;
			}

			const bool hasSpaces = type != ConstraintType::IK && type != ConstraintType::DampedTrack && type != ConstraintType::LockedTrack &&
				type != ConstraintType::StretchTo && type != ConstraintType::ChildOf;
			if (hasSpaces) {
				if (hasTarget) ch |= UI::PropertyDropdown("Target Space", reinterpret_cast<int&>(c.TargetSpace), kSpaces);
				ch |= UI::PropertyDropdown("Owner Space", reinterpret_cast<int&>(c.OwnerSpace), kSpaces);
			}
			ch |= UI::PropertySlider("Influence", c.Influence, 0.0f, 1.0f);
			return ch;
		}

		bool DriverTargetFields(DriverVariable& v, int index, Scene* scene, const std::vector<std::string>& ownBones) {
			bool ch = false;
			DriverTarget& t = v.Targets[index];
			ImGui::PushID(index);
			uint64_t id = t.Object.empty() ? 0 : std::strtoull(t.Object.c_str(), nullptr, 10);
			if (UI::PropertyEntity(index == 0 ? "Object" : "Object 2", scene, id, "This Rig", false)) { t.Object = id ? std::to_string(id) : std::string(); t.Bone.clear(); ch = true; }
			if (v.Type == DriverVarType::SingleProperty) {
				ch |= UI::PropertyText("Path", t.Path);
			}
			else {
				const std::vector<std::string> bones = t.Object.empty() ? ownBones : BonesOf(scene->GetEntityByUUID(UUID(id)));
				ch |= BoneDropdown("Bone", t.Bone, bones, "Object");
				if (v.Type == DriverVarType::TransformChannel) {
					ch |= UI::PropertyDropdown("Type", reinterpret_cast<int&>(t.Channel), kChannels);
					if (t.Channel >= TransformChannelType::RotX && t.Channel <= TransformChannelType::RotW) {
						int m = t.RotationMode;
						if (UI::PropertyDropdown("Mode", m, kDriverRotModes)) { t.RotationMode = uint8_t(m); ch = true; }
					}
				}
				if (v.Type != DriverVarType::RotationalDifference)
					ch |= UI::PropertyDropdown("Space", reinterpret_cast<int&>(t.Space), kDriverSpaces);
			}
			ImGui::PopID();
			return ch;
		}

		// Relative to the project's assets when inside them
		std::string StoredAssetPath(const std::filesystem::path& p) {
			std::error_code ec;
			const auto& assets = Project::GetActiveAssetDirectory();
			if (!assets.empty()) {
				auto rel = std::filesystem::relative(p, assets, ec);
				if (!ec && !rel.empty() && rel.string().rfind("..", 0) != 0) return rel.generic_string();
			}
			return p.generic_string();
		}

		// The .lurig this rig shares: link one (drop it), save the setup to it, or save a new one
		void DrawRigAsset(Entity entity, RigComponent& rig) {
			using namespace UI;
			ComponentDrawer::DrawSectionHeader("", "Rig Asset");
			ComponentDrawer::BeginIndent();
			if (rig.RigAsset.empty()) {
				TextWrapped("Only on this entity. Save it as a .lurig to share it, or drop one here.", TextVariant::Muted);
				if (ImGui::Button("Save as .lurig")) {
					std::string stem = entity.HasComponent<MeshComponent>() && !entity.GetComponent<MeshComponent>().FilePath.empty()
						? std::filesystem::path(entity.GetComponent<MeshComponent>().FilePath).stem().string() : std::string("Character");
					const auto dir = Project::GetActiveAssetDirectory().empty() ? std::filesystem::path("Rigs") : Project::GetActiveAssetDirectory() / "Rigs";
					auto file = dir / (stem + ".lurig");
					for (int n = 2; std::filesystem::exists(file); n++) file = dir / (stem + "_" + std::to_string(n) + ".lurig");
					RigAsset asset(file.stem().string());
					asset.Setup.CopySetup(rig);
					asset.FrameRate = rig.FrameRate;
					if (asset.SaveToFile(file)) {
						rig.RigAsset = StoredAssetPath(file);
						rig.LinkedVersion = 0;   // picks the file up next frame (same setup)
						LNX_LOG_INFO("Rig saved to {0}", rig.RigAsset);
					}
				}
			}
			else {
				Text("Linked: %s", rig.RigAsset.c_str());
				const auto path = Project::ResolveAssetPath(rig.RigAsset);
				auto asset = RigAsset::GetOrLoad(path);
				if (!asset) TextWrapped("The file can't be read; the setup below is the last one copied.", TextVariant::Muted);
				else {
					TextWrapped("Edits here stay on this entity until saved to the file; then every entity linked to it gets them.", TextVariant::Muted);
					if (ImGui::Button("Save to .lurig")) {
						asset->Setup.CopySetup(rig);
						asset->FrameRate = rig.FrameRate;
						asset->MarkEdited();
						if (asset->SaveToFile(path)) rig.LinkedVersion = asset->GetVersion();
					}
					ImGui::SameLine();
					if (ImGui::Button("Revert")) rig.LinkedVersion = 0;
				}
				ImGui::SameLine();
				if (ImGui::Button("Unlink")) { rig.RigAsset.clear(); rig.LinkedVersion = 0; }
			}
			ImGui::Button("Drop a .lurig here", ImVec2(-1.0f, 0.0f));
			if (ImGui::BeginDragDropTarget()) {
				if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM")) {
					const auto* data = static_cast<const ContentBrowserPayload*>(payload->Data);
					if (std::string(data->Extension) == ".lurig") { rig.RigAsset = StoredAssetPath(data->FilePath); rig.LinkedVersion = 0; }
				}
				ImGui::EndDragDropTarget();
			}
			ComponentDrawer::EndIndent();
		}
	}

	// The body of a driver (shape keys use it too): muted, type, expression, the value, variables
	bool DrawDriverFields(Anim::DrivenProperty& d, Scene* scene, const std::vector<std::string>& bones, const float* value, bool valid) {
		using namespace UI;
		using namespace Anim;
		bool changed = false;
		changed |= PropertyCheckbox("Muted", d.Muted);
		changed |= PropertyDropdown("Type", reinterpret_cast<int&>(d.D.Type), kDriverTypes);
		if (d.D.Type == DriverType::Scripted) changed |= PropertyText("Expression", d.D.Expression);
		if (value) Text(valid ? "Driver value: %.4f" : "Driver value: %.4f (invalid)", *value);

		int removeVar = -1;
		for (size_t v = 0; v < d.D.Variables.size(); v++) {
			DriverVariable& var = d.D.Variables[v];
			ImGui::PushID(int(v));
			ImGui::Separator();
			changed |= PropertyText("Variable", var.Name);
			changed |= PropertyDropdown("Variable Type", reinterpret_cast<int&>(var.Type), kVarTypes);
			changed |= DriverTargetFields(var, 0, scene, bones);
			if (var.Type == DriverVarType::RotationalDifference || var.Type == DriverVarType::LocationDifference)
				changed |= DriverTargetFields(var, 1, scene, bones);
			if (Button("Remove Variable", ButtonVariant::Default, ButtonSize::Small)) removeVar = int(v);
			ImGui::PopID();
		}
		if (removeVar >= 0) { d.D.Variables.erase(d.D.Variables.begin() + removeVar); changed = true; }
		if (Button("+ Add Variable", ButtonVariant::Default, ButtonSize::Small)) {
			DriverVariable var;
			var.Name = d.D.Variables.empty() ? "var" : "var_" + std::to_string(d.D.Variables.size());
			var.Type = DriverVarType::TransformChannel;
			d.D.Variables.push_back(var);
			changed = true;
		}
		return changed;
	}


	void DrawRig(Entity entity, InspectorContext&) {
		using namespace UI;

		ComponentDrawer::Draw<RigComponent>("Rig", entity, [entity](auto& rig) mutable {
			Scene* scene = entity.GetScene();
			bool changed = false;
			PropertyCheckbox("Enabled", rig.Enabled);
			PropertyFloat("Frame Rate", rig.FrameRate, 0.1f, 1.0f, 240.0f, "Frames per second that drivers see as 'frame'");

			DrawRigAsset(entity, rig);

			if (!rig.Bridge) {
				TextWrapped("The rig is built from the Mesh Renderer's skeleton. Use a rigged model (FBX/glTF with bones).", TextVariant::Muted);
				return;
			}
			for (const auto& e : rig.Errors) TextWrapped(e.c_str(), TextVariant::Muted);

			std::vector<std::string> bones;
			for (const auto& b : rig.Bridge->GetArmature()->Bones) bones.push_back(b.Name);
			if (rig.EditorBone.empty() && !bones.empty()) rig.EditorBone = bones.front();

			// ---- Bone ----
			ComponentDrawer::DrawSectionHeader("", "Bone");
			ComponentDrawer::BeginIndent();
			BoneDropdown("Bone", rig.EditorBone, bones);
			if (!rig.EditorBone.empty()) {
				RigComponent::BoneSetup* setup = rig.FindBone(rig.EditorBone);
				RigComponent::BoneSetup scratch{ rig.EditorBone };
				RigComponent::BoneSetup& b = setup ? *setup : scratch;
				bool boneChanged = false;

				int mode = 0;
				for (int i = 0; i < int(kRotModes.size()); i++) if (kRotModeValues[i] == b.Mode) mode = i;
				if (PropertyDropdown("Rotation Mode", mode, kRotModes)) { b.Mode = kRotModeValues[mode]; boneChanged = true; }

				// Constraints stack, evaluated top to bottom
				int remove = -1, moveUp = -1;
				for (size_t i = 0; i < b.Constraints.size(); i++) {
					Constraint& c = b.Constraints[i];
					ImGui::PushID(int(i));
					const std::string title = (c.Name.empty() ? kConstraintNames[size_t(c.Type)] : c.Name) + "###con";
					const bool open = ImGui::CollapsingHeader(title.c_str(), ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_AllowOverlap);
					ImGui::SameLine(ImGui::GetContentRegionAvail().x - 70.0f);
					if (UI::Checkbox("##on", &c.Enabled)) boneChanged = true;
					ImGui::SameLine();
					if (i > 0 && ImGui::SmallButton("^")) moveUp = int(i);
					ImGui::SameLine();
					if (UI::RemoveButton()) remove = int(i);
					if (open) {
						boneChanged |= PropertyText("Name", c.Name);
						boneChanged |= ConstraintFields(c, scene, bones);
					}
					ImGui::PopID();
				}
				if (remove >= 0) { b.Constraints.erase(b.Constraints.begin() + remove); boneChanged = true; }
				if (moveUp > 0) { std::swap(b.Constraints[moveUp], b.Constraints[moveUp - 1]); boneChanged = true; }

				static int addType = 0;
				PropertyDropdown("New Constraint", addType, kConstraintNames);
				if (ButtonBlock("+ Add Bone Constraint")) {
					Constraint c;
					c.Type = ConstraintType(addType);
					if (c.Type == ConstraintType::ChildOf) { c.SpaceOnce = true; c.OwnerSpace = c.TargetSpace = ConstraintSpace::World; c.SetInversePending = true; }
					if (c.Type == ConstraintType::IK) c.ChainLength = 2;
					if (c.Type == ConstraintType::LimitRotation || c.Type == ConstraintType::LimitLocation || c.Type == ConstraintType::LimitScale) c.OwnerSpace = ConstraintSpace::Local;
					b.Constraints.push_back(c);
					boneChanged = true;
				}

				// IK settings of this bone (used when it's part of an IK chain)
				if (ImGui::TreeNode("Inverse Kinematics")) {
					IKLimits& ik = b.IK;
					boneChanged |= Bools3("Lock", ik.Lock);
					boneChanged |= Bools3("Limit", ik.Limit);
					for (int i = 0; i < 3; i++) if (ik.Limit[i]) {
						boneChanged |= Angle((std::string("Min ") + kAxes3[i]).c_str(), ik.Min[i]);
						boneChanged |= Angle((std::string("Max ") + kAxes3[i]).c_str(), ik.Max[i]);
					}
					boneChanged |= PropertyVec3("Stiffness", ik.Stiffness);
					boneChanged |= PropertySlider("IK Stretch", ik.Stretch, 0.0f, 1.0f);
					ImGui::TreePop();
				}

				if (boneChanged) {
					if (!setup) rig.Bones.push_back(scratch);
					changed = true;
				}
			}
			ComponentDrawer::EndIndent();

			// ---- Custom properties ----
			ComponentDrawer::DrawSectionHeader("", "Custom Properties");
			ComponentDrawer::BeginIndent();
			TextWrapped("Values drivers read and scripts set (Rig.SetProperty). Use them to drive the rig from gameplay.", TextVariant::Muted);
			int removeProp = -1;
			for (size_t i = 0; i < rig.Properties.size(); i++) {
				auto& p = rig.Properties[i];
				ImGui::PushID(int(1000 + i));
				changed |= PropertyText("Name", p.Name);
				changed |= BoneDropdown("On Bone", p.Bone, bones, "Object");
				changed |= PropertyFloat("Min", p.Min, 0.01f);
				changed |= PropertyFloat("Max", p.Max, 0.01f);
				if (PropertySlider("Value", p.Value, p.Min, std::max(p.Max, p.Min + 1e-4f))) {
					if (rig.Instance) rig.Instance->SetProperty(p.Bone, p.Name, p.Value);
				}
				if (Button("Remove Property", ButtonVariant::Default, ButtonSize::Small)) removeProp = int(i);
				ImGui::Separator();
				ImGui::PopID();
			}
			if (removeProp >= 0) { rig.Properties.erase(rig.Properties.begin() + removeProp); changed = true; }
			if (ButtonBlock("+ Add Property")) { rig.Properties.push_back({ {}, "prop" + std::to_string(rig.Properties.size()) }); changed = true; }
			ComponentDrawer::EndIndent();

			// ---- Drivers ----
			ComponentDrawer::DrawSectionHeader("", "Drivers");
			ComponentDrawer::BeginIndent();
			int removeDriver = -1;
			for (size_t i = 0; i < rig.Drivers.size(); i++) {
				DrivenProperty& d = rig.Drivers[i];
				ImGui::PushID(int(2000 + i));
				const std::string title = d.DataPath + "[" + std::to_string(d.Index) + "]###drv";
				if (ImGui::CollapsingHeader(title.c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
					// Destination: bone + property + index, or a custom property
					PropertyPath path = PropertyPath::Parse(d.DataPath);
					std::string bone = path.BoneName;
					int prop = 0;
					for (size_t k = 0; k < kAnimProps.size(); k++) if (d.DataPath.size() >= kAnimProps[k].size() && d.DataPath.compare(d.DataPath.size() - kAnimProps[k].size(), std::string::npos, kAnimProps[k]) == 0) prop = int(k);
					bool pathChanged = BoneDropdown("Bone", bone, bones, "Object");
					pathChanged |= PropertyDropdown("Property", prop, kAnimProps);
					if (pathChanged) {
						d.DataPath = bone.empty() ? kAnimProps[prop] : "pose.bones[" + PropertyPath::Quote(bone) + "]." + kAnimProps[prop];
						changed = true;
					}
					changed |= PropertyInt("Index", d.Index, 0.1f, 0, 3);
					changed |= PropertyText("Data Path", d.DataPath);
					bool valid = true;
					const float value = rig.Instance && i < rig.Instance->Drivers.size() ? rig.Instance->DriverValue(i, &valid) : 0.0f;
					changed |= DrawDriverFields(d, scene, bones, rig.Instance && i < rig.Instance->Drivers.size() ? &value : nullptr, valid);
					ImGui::SameLine();
					if (Button("Remove Driver", ButtonVariant::Default, ButtonSize::Small)) removeDriver = int(i);
				}
				ImGui::PopID();
			}
			if (removeDriver >= 0) { rig.Drivers.erase(rig.Drivers.begin() + removeDriver); changed = true; }
			if (ButtonBlock("+ Add Driver")) {
				DrivenProperty d;
				d.DataPath = rig.EditorBone.empty() ? "location" : "pose.bones[" + PropertyPath::Quote(rig.EditorBone) + "].rotation_quaternion";
				d.Index = rig.EditorBone.empty() ? 0 : 1;
				d.D.Expression = "var";
				DriverVariable var;
				var.Type = DriverVarType::TransformChannel;
				d.D.Variables.push_back(var);
				rig.Drivers.push_back(std::move(d));
				changed = true;
			}
			ComponentDrawer::EndIndent();

			if (changed) rig.Revision++;
		});
	}

}
