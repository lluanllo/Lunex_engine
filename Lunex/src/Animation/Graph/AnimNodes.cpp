#include "stpch.h"
#include "AnimNodes.h"

#include <algorithm>
#include <cstdlib>
#include <sstream>

namespace Lunex::Anim {

	using namespace Graph;

	namespace {
		Pin In(const char* name, PinType type, float def = 0.0f, glm::vec2 range = glm::vec2(0.0f)) {
			Pin p;
			p.Name = name;
			p.Type = type;
			p.Kind = PinKind::Input;
			p.DefaultValue = glm::vec4(def);
			p.Range = range;
			return p;
		}
		Pin InVec(const char* name, glm::vec3 def) {
			Pin p = In(name, PinType::Vec3);
			p.DefaultValue = glm::vec4(def, 0.0f);
			return p;
		}
		Pin Out(const char* name, PinType type) {
			Pin p;
			p.Name = name;
			p.Type = type;
			p.Kind = PinKind::Output;
			return p;
		}
		Pin PoseIn(const char* name) { Pin p = In(name, PinType::Pose); p.HideValue = true; return p; }
		Pin PoseOut() { return Out("Pose", PinType::Pose); }

		bool IsSet(const Node& n, const std::string& key) {
			auto it = n.Properties.find(key);
			return it != n.Properties.end() && it->second == "1";
		}
		std::string Prop(const Node& n, const std::string& key, const std::string& def = {}) {
			auto it = n.Properties.find(key);
			return it != n.Properties.end() ? it->second : def;
		}

		const std::vector<std::string> kBlendModes = { "Crossfade", "Inertialization" };
		const std::vector<std::string> kSpaces = { "Model", "World" };
		const std::vector<std::string> kCurves = { "Smooth Step", "Linear", "Ease In", "Ease Out", "Ease In Out", "Custom" };

		NodeRegistry BuildRegistry() {
			NodeRegistry r;
			auto add = [&](NodeTypeInfo info) { r.Register(info); };

			// ================================================================ Pose
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::Output; i.Title = "Output Pose"; i.Category = "Output"; i.Unique = true; i.Width = 150.0f;
				i.Description = "The pose of this graph (of the character, or of the state it is in)";
				i.Build = [](Node& n) { n.Inputs = { PoseIn("Pose") }; };
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::Clip; i.Title = "Play Clip"; i.Category = "Pose"; i.Width = 200.0f;
				i.Description = "Plays a clip of the model or an asset (.luanim / .luaction). Sync Group keeps players of the same group in step";
				i.Toggles = { "Loop" };
				i.Build = [](Node& n) {
					n.Inputs = { In("Play Rate", PinType::Float, 1.0f), In("Start", PinType::Float, 0.0f) };
					n.Outputs = { PoseOut() };
					if (!n.Properties.count("Loop")) n.Properties["Loop"] = "1";
				};
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::BlendSpace1D; i.Title = "Blend Space 1D"; i.Category = "Pose"; i.Width = 210.0f;
				i.Description = "Blends clips placed along X (e.g. idle 0, walk 1.5, run 4 by speed); they play in step";
				i.Toggles = { "Loop" };
				i.Build = [](Node& n) {
					n.Inputs = { In("X", PinType::Float), In("Play Rate", PinType::Float, 1.0f) };
					n.Outputs = { PoseOut() };
					if (!n.Properties.count("Loop")) n.Properties["Loop"] = "1";
				};
				add(i);
				i.TypeName = Nodes::BlendSpace2D; i.Title = "Blend Space 2D";
				i.Description = "Blends clips placed on a plane (e.g. direction X / speed Y); they play in step";
				i.Build = [](Node& n) {
					n.Inputs = { In("X", PinType::Float), In("Y", PinType::Float), In("Play Rate", PinType::Float, 1.0f) };
					n.Outputs = { PoseOut() };
					if (!n.Properties.count("Loop")) n.Properties["Loop"] = "1";
				};
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::EvaluateClip; i.Title = "Evaluate Clip"; i.Category = "Pose"; i.Width = 200.0f;
				i.Description = "A clip at the time given by Time instead of playing on its own (seconds, or 0..1 with Normalized): "
					"distance matching, aiming by a value, poses driven by gameplay";
				i.Toggles = { "Loop", "Normalized" };
				i.Build = [](Node& n) {
					n.Inputs = { In("Time", PinType::Float, 0.0f) };
					n.Outputs = { PoseOut() };
					if (!n.Properties.count("Loop")) n.Properties["Loop"] = "1";
				};
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::BindPose; i.Title = "Bind Pose"; i.Category = "Pose"; i.Width = 130.0f;
				i.Description = "The rest pose of the model";
				i.Build = [](Node& n) { n.Outputs = { PoseOut() }; };
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::StateMachine; i.Title = "State Machine"; i.Category = "Pose"; i.Width = 170.0f; i.Renameable = true;
				i.Description = "States and the transitions between them. Tab or double-click to open it";
				i.Build = [](Node& n) { n.Outputs = { PoseOut() }; };
				i.BuildSubgraph = [](NodeGraph& g) { g.AddNode(Nodes::Entry, { -320.0f, 0.0f }); };
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::Slot; i.Title = "Slot"; i.Category = "Pose"; i.Width = 160.0f;
				i.Description = "Montages played on this slot from code replace the pose here, blending in and out";
				i.Build = [](Node& n) {
					n.Inputs = { PoseIn("Source") };
					n.Outputs = { PoseOut() };
					if (!n.Properties.count("Slot")) n.Properties["Slot"] = "DefaultSlot";
				};
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::RandomPlayer; i.Title = "Random Sequence Player"; i.Category = "Pose"; i.Width = 220.0f;
				i.Description = "Plays its clips one after another in random order (each by its weight), crossfading over Blend Time: "
					"idle breaks, fidgets, crowds. Event fires when the next clip starts";
				i.Toggles = { "Avoid Repeat", "Shuffle" };
				i.Numbers = { { "Blend Time", 0.0f, 2.0f }, { "Seed", 0.0f, 100000.0f, true } };
				i.Build = [](Node& n) {
					n.Inputs = { In("Play Rate", PinType::Float, 1.0f) };
					n.Outputs = { PoseOut() };
					if (!n.Properties.count("Blend Time")) n.Properties["Blend Time"] = "0.25";
					if (!n.Properties.count("Avoid Repeat")) n.Properties["Avoid Repeat"] = "1";
				};
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::SavePose; i.Title = "Save Pose"; i.Category = "Pose"; i.Width = 160.0f;
				i.Description = "Computes a pose once per frame for every Use Pose with the same name";
				i.Build = [](Node& n) { n.Inputs = { PoseIn("Pose") }; if (!n.Properties.count("Name")) n.Properties["Name"] = "Cached"; };
				add(i);
				i.TypeName = Nodes::UsePose; i.Title = "Use Pose";
				i.Description = "The pose of the Save Pose with this name";
				i.Build = [](Node& n) { n.Outputs = { PoseOut() }; if (!n.Properties.count("Name")) n.Properties["Name"] = "Cached"; };
				add(i);
			}

			// ================================================================ Blends
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::Blend; i.Title = "Blend"; i.Category = "Blends"; i.Width = 150.0f;
				i.Description = "Mixes two poses: Alpha 0 = A, 1 = B";
				i.Build = [](Node& n) {
					n.Inputs = { PoseIn("A"), PoseIn("B"), In("Alpha", PinType::Float, 0.5f, { 0.0f, 1.0f }) };
					n.Outputs = { PoseOut() };
				};
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::BlendBool; i.Title = "Blend by Bool"; i.Category = "Blends"; i.Width = 170.0f;
				i.Description = "Switches between two poses, blending over Blend Time";
				i.Enums = { { "Blend", kBlendModes } };
				i.Toggles = { "Reset Child" };
				i.Numbers = { { "Blend Time", 0.0f, 2.0f } };
				i.Build = [](Node& n) {
					n.Inputs = { In("Active", PinType::Bool), PoseIn("True"), PoseIn("False") };
					n.Outputs = { PoseOut() };
					if (!n.Properties.count("Blend Time")) n.Properties["Blend Time"] = "0.2";
				};
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::BlendInt; i.Title = "Blend by Int"; i.Category = "Blends"; i.Width = 170.0f;
				i.Description = "Picks one of several poses by index, blending over Blend Time";
				i.Enums = { { "Blend", kBlendModes } };
				i.Toggles = { "Reset Child" };
				i.Numbers = { { "Count", 2.0f, 8.0f, true }, { "Blend Time", 0.0f, 2.0f } };
				i.Build = [](Node& n) {
					n.Inputs = { In("Index", PinType::Int) };
					for (int k = 0; k < 8; k++) n.Inputs.push_back(PoseIn(("Pose " + std::to_string(k)).c_str()));
					n.Outputs = { PoseOut() };
					if (!n.Properties.count("Count")) n.Properties["Count"] = "3";
					if (!n.Properties.count("Blend Time")) n.Properties["Blend Time"] = "0.2";
				};
				i.PinVisible = [](const Node& n, const Pin& p) {
					if (p.Name.rfind("Pose ", 0) != 0) return true;
					return std::atoi(p.Name.c_str() + 5) < std::clamp(std::atoi(Prop(n, "Count", "3").c_str()), 2, 8);
				};
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::LayeredBlend; i.Title = "Layered Blend per Bone"; i.Category = "Blends"; i.Width = 210.0f;
				i.Description = "Blend's pose on the named bones and everything under them (e.g. upper body from Spine1). "
					"Blend Depth fades it in over that many bones. Mesh Space Rotation keeps the branch's facing";
				i.Toggles = { "Mesh Space Rotation" };
				i.Numbers = { { "Blend Depth", 0.0f, 10.0f, true } };
				i.Build = [](Node& n) {
					n.Inputs = { PoseIn("Base"), PoseIn("Blend"), In("Weight", PinType::Float, 1.0f, { 0.0f, 1.0f }) };
					n.Outputs = { PoseOut() };
				};
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::ApplyAdditive; i.Title = "Apply Additive"; i.Category = "Blends"; i.Width = 180.0f;
				i.Description = "Adds Additive's difference from Reference (the bind pose when unlinked) on top of Base. "
					"Bones limits it to branches";
				i.Build = [](Node& n) {
					n.Inputs = { PoseIn("Base"), PoseIn("Additive"), PoseIn("Reference"), In("Alpha", PinType::Float, 1.0f, { 0.0f, 1.0f }) };
					n.Outputs = { PoseOut() };
				};
				add(i);
			}

			{
				NodeTypeInfo i;
				i.TypeName = Nodes::Mirror; i.Title = "Mirror Pose"; i.Category = "Blends"; i.Width = 170.0f;
				i.Description = "The pose of the other side: each bone takes its partner's (Left/Right, .L/.R, _l/_r...), "
					"reflected across a plane normal to Axis. Plane Character: through the hips of the pose (the character "
					"stays where it is); Model: through the middle of the rest pose (sideways motion mirrors too). "
					"Pairs adds partners the names do not tell";
				i.Enums = { { "Axis", { "X", "Y", "Z" } }, { "Plane", { "Character", "Model" } } };
				i.Build = [](Node& n) {
					n.Inputs = { PoseIn("Pose"), In("Alpha", PinType::Float, 1.0f, { 0.0f, 1.0f }) };
					n.Outputs = { PoseOut() };
					if (!n.Properties.count("Axis")) n.Properties["Axis"] = "X";
					if (!n.Properties.count("Plane")) n.Properties["Plane"] = "Character";
				};
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::AimOffset; i.Title = "Aim Offset"; i.Category = "Blends"; i.Width = 200.0f;
				i.Description = "Poses placed by Yaw and Pitch (aim up, down, left, right...) added on top of Pose, relative "
					"to Reference (the pose at 0, 0 when empty): aiming, looking around while the body animates";
				i.Numbers = { { "Frame", 0.0f, 10.0f } };
				i.Build = [](Node& n) {
					n.Inputs = { PoseIn("Pose"), In("Yaw", PinType::Float), In("Pitch", PinType::Float), In("Alpha", PinType::Float, 1.0f, { 0.0f, 1.0f }) };
					n.Outputs = { PoseOut() };
				};
				add(i);
			}

			// ================================================================ Bones
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::TwoBoneIK; i.Title = "Two Bone IK"; i.Category = "Bones"; i.Width = 190.0f;
				i.Description = "Bends the two bones above Bone so it reaches Target (hands on objects, feet on the ground). "
					"Pole sets where the middle joint points";
				i.Enums = { { "Space", kSpaces } };
				i.Toggles = { "Use Pole" };
				i.Build = [](Node& n) {
					n.Inputs = { PoseIn("Pose"), InVec("Target", glm::vec3(0.0f)), InVec("Pole", glm::vec3(0.0f, 0.0f, 1.0f)), In("Alpha", PinType::Float, 1.0f, { 0.0f, 1.0f }) };
					n.Outputs = { PoseOut() };
				};
				i.PinVisible = [](const Node& n, const Pin& p) { return p.Name != "Pole" || IsSet(n, "Use Pole"); };
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::LookAt; i.Title = "Look At"; i.Category = "Bones"; i.Width = 180.0f;
				i.Description = "Turns a bone so its Axis points at Target (heads, eyes, turrets). Clamp limits the angle (degrees, 0 = none)";
				i.Enums = { { "Axis", { "+Y", "-Y", "+X", "-X", "+Z", "-Z" } }, { "Space", kSpaces } };
				i.Numbers = { { "Clamp", 0.0f, 180.0f } };
				i.Build = [](Node& n) {
					n.Inputs = { PoseIn("Pose"), InVec("Target", glm::vec3(0.0f, 0.0f, 1.0f)), In("Alpha", PinType::Float, 1.0f, { 0.0f, 1.0f }) };
					n.Outputs = { PoseOut() };
				};
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::TransformBone; i.Title = "Transform Bone"; i.Category = "Bones"; i.Width = 190.0f;
				i.Description = "Moves, turns (degrees) or scales a bone, on top of its pose (Add) or instead of it (Replace)";
				i.Enums = { { "Mode", { "Add", "Replace" } }, { "Space", { "Local", "Model" } } };
				i.Build = [](Node& n) {
					n.Inputs = { PoseIn("Pose"), InVec("Translation", glm::vec3(0.0f)), InVec("Rotation", glm::vec3(0.0f)),
						InVec("Scale", glm::vec3(1.0f)), In("Alpha", PinType::Float, 1.0f, { 0.0f, 1.0f }) };
					n.Outputs = { PoseOut() };
				};
				add(i);
			}

			{
				NodeTypeInfo i;
				i.TypeName = Nodes::CopyBone; i.Title = "Copy Bone"; i.Category = "Bones"; i.Width = 190.0f;
				i.Description = "Bone takes the rotation and/or the position (in model space) of Source: props, weapons, twist bones";
				i.Toggles = { "Copy Rotation", "Copy Translation" };
				i.Build = [](Node& n) {
					n.Inputs = { PoseIn("Pose"), In("Alpha", PinType::Float, 1.0f, { 0.0f, 1.0f }) };
					n.Outputs = { PoseOut() };
					if (!n.Properties.count("Copy Rotation")) n.Properties["Copy Rotation"] = "1";
				};
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::Fabrik; i.Title = "FABRIK (Chain IK)"; i.Category = "Bones"; i.Width = 200.0f;
				i.Description = "Bends a chain of Chain Length bones ending at Bone so its end reaches Target (spines, tails, "
					"tentacles, arms with more joints)";
				i.Enums = { { "Space", kSpaces } };
				i.Numbers = { { "Chain Length", 2.0f, 30.0f, true }, { "Iterations", 1.0f, 40.0f, true } };
				i.Build = [](Node& n) {
					n.Inputs = { PoseIn("Pose"), InVec("Target", glm::vec3(0.0f)), In("Alpha", PinType::Float, 1.0f, { 0.0f, 1.0f }) };
					n.Outputs = { PoseOut() };
					if (!n.Properties.count("Chain Length")) n.Properties["Chain Length"] = "3";
					if (!n.Properties.count("Iterations")) n.Properties["Iterations"] = "12";
				};
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::SpringBone; i.Title = "Spring Bone"; i.Category = "Bones"; i.Width = 190.0f;
				i.Description = "Bone lags behind and sways with the motion of the character (hair, tails, ears, antennas, "
					"bags). Stiffness pulls it back to the animation, Damping calms it, Gravity pulls it down";
				i.Numbers = { { "Stiffness", 0.0f, 200.0f }, { "Damping", 0.0f, 1.0f }, { "Gravity", 0.0f, 20.0f } };
				i.Build = [](Node& n) {
					n.Inputs = { PoseIn("Pose"), In("Alpha", PinType::Float, 1.0f, { 0.0f, 1.0f }) };
					n.Outputs = { PoseOut() };
					if (!n.Properties.count("Stiffness")) n.Properties["Stiffness"] = "40";
					if (!n.Properties.count("Damping")) n.Properties["Damping"] = "0.25";
					if (!n.Properties.count("Gravity")) n.Properties["Gravity"] = "0";
				};
				add(i);
			}

			// ================================================================ Procedural (values)
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::Time; i.Title = "Time"; i.Category = "Procedural"; i.Width = 150.0f;
				i.Description = "Seconds since the graph started, times Speed: the clock of procedural motion";
				i.Build = [](Node& n) { n.Inputs = { In("Speed", PinType::Float, 1.0f) }; n.Outputs = { Out("Seconds", PinType::Float) }; };
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::Oscillator; i.Title = "Oscillator"; i.Category = "Procedural"; i.Width = 180.0f;
				i.Description = "A wave over time: Offset + Amplitude x wave(Frequency (Hz) x time + Phase (turns)). Breathing, bobbing, idle sway";
				i.Enums = { { "Wave", { "Sine", "Triangle", "Square", "Saw", "Pulse" } } };
				i.Build = [](Node& n) {
					n.Inputs = { In("Frequency", PinType::Float, 1.0f), In("Amplitude", PinType::Float, 1.0f), In("Phase", PinType::Float, 0.0f), In("Offset", PinType::Float, 0.0f) };
					n.Outputs = { Out("Value", PinType::Float) };
				};
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::Noise; i.Title = "Noise"; i.Category = "Procedural"; i.Width = 180.0f;
				i.Description = "Smooth random motion over time (-Amplitude..Amplitude): Frequency (changes per second), Octaves adds detail. "
					"Per Character: each character with this graph moves differently";
				i.Numbers = { { "Octaves", 1.0f, 6.0f, true } };
				i.Toggles = { "Per Character" };
				i.Build = [](Node& n) {
					n.Inputs = { In("Frequency", PinType::Float, 1.0f), In("Amplitude", PinType::Float, 1.0f), In("Seed", PinType::Float, 0.0f) };
					n.Outputs = { Out("Value", PinType::Float) };
					if (!n.Properties.count("Octaves")) n.Properties["Octaves"] = "2";
					if (!n.Properties.count("Per Character")) n.Properties["Per Character"] = "1";
				};
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::Smooth; i.Title = "Smooth"; i.Category = "Procedural"; i.Width = 160.0f;
				i.Description = "Follows Value without jumps: Speed is how fast it catches up (per second)";
				i.Build = [](Node& n) { n.Inputs = { In("Value", PinType::Float, 0.0f), In("Speed", PinType::Float, 5.0f) }; n.Outputs = { Out("Value", PinType::Float) }; };
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::SpringValue; i.Title = "Spring Value"; i.Category = "Procedural"; i.Width = 170.0f;
				i.Description = "Follows Target like a spring: it overshoots and settles. Frequency (Hz) is how quick, Damping 1 stops "
					"without overshoot, lower bounces";
				i.Build = [](Node& n) {
					n.Inputs = { In("Target", PinType::Float, 0.0f), In("Frequency", PinType::Float, 2.0f), In("Damping", PinType::Float, 0.4f, { 0.0f, 2.0f }) };
					n.Outputs = { Out("Value", PinType::Float) };
				};
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::Random; i.Title = "Random"; i.Category = "Procedural"; i.Width = 160.0f;
				i.Description = "A random number between Min and Max, its own for each character; a new one every Interval seconds (0: once)";
				i.Build = [](Node& n) {
					n.Inputs = { In("Min", PinType::Float, 0.0f), In("Max", PinType::Float, 1.0f), In("Interval", PinType::Float, 0.0f), In("Seed", PinType::Float, 0.0f) };
					n.Outputs = { Out("Value", PinType::Float) };
				};
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::Motion; i.Title = "Character Motion"; i.Category = "Procedural"; i.Width = 170.0f;
				i.Description = "How the character moves in the world: Speed (m/s), Forward and Side speed (its own axes), "
					"Turn Rate (degrees/s, left +) and Vertical speed. Drives leaning, blend spaces and procedural steps";
				i.Build = [](Node& n) {
					n.Inputs = {};
					n.Outputs = { Out("Speed", PinType::Float), Out("Forward", PinType::Float), Out("Side", PinType::Float),
						Out("Turn Rate", PinType::Float), Out("Vertical", PinType::Float) };
				};
				add(i);
			}

			// ================================================================ Procedural (bones)
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::WiggleBone; i.Title = "Wiggle Bone"; i.Category = "Procedural"; i.Width = 190.0f;
				i.Description = "Turns a bone by smooth noise (degrees around X, Y, Z): antennas, ears, a nervous tail, idle life";
				i.Numbers = { { "Seed", 0.0f, 100.0f, true } };
				i.Build = [](Node& n) {
					n.Inputs = { PoseIn("Pose"), InVec("Amount", glm::vec3(10.0f)), In("Frequency", PinType::Float, 1.5f), In("Alpha", PinType::Float, 1.0f, { 0.0f, 1.0f }) };
					n.Outputs = { PoseOut() };
				};
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::OscillateBone; i.Title = "Oscillate Bone"; i.Category = "Procedural"; i.Width = 200.0f;
				i.Description = "Moves a bone back and forth on a sine wave: Rotation (degrees), Translation and Scale (+ of 1) at "
					"Frequency (Hz). Breathing, a beating heart, swimming fins";
				i.Build = [](Node& n) {
					n.Inputs = { PoseIn("Pose"), InVec("Rotation", glm::vec3(0.0f)), InVec("Translation", glm::vec3(0.0f)), InVec("Scale", glm::vec3(0.03f, 0.03f, 0.03f)),
						In("Frequency", PinType::Float, 0.25f), In("Phase", PinType::Float, 0.0f), In("Alpha", PinType::Float, 1.0f, { 0.0f, 1.0f }) };
					n.Outputs = { PoseOut() };
				};
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::JiggleChain; i.Title = "Jiggle Chain"; i.Category = "Procedural"; i.Width = 200.0f;
				i.Description = "A chain of bones (Bone and Chain Length below it) hangs and swings like a rope: tails, ponytails, "
					"tentacles, cables, cloth strips. Stiffness pulls it back to the animation, Damping calms it, Gravity pulls it down";
				i.Numbers = { { "Chain Length", 1.0f, 30.0f, true }, { "Stiffness", 0.0f, 50.0f }, { "Damping", 0.0f, 1.0f }, { "Gravity", 0.0f, 20.0f } };
				i.Build = [](Node& n) {
					n.Inputs = { PoseIn("Pose"), In("Alpha", PinType::Float, 1.0f, { 0.0f, 1.0f }) };
					n.Outputs = { PoseOut() };
					if (!n.Properties.count("Chain Length")) n.Properties["Chain Length"] = "4";
					if (!n.Properties.count("Stiffness")) n.Properties["Stiffness"] = "6";
					if (!n.Properties.count("Damping")) n.Properties["Damping"] = "0.15";
					if (!n.Properties.count("Gravity")) n.Properties["Gravity"] = "4";
				};
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::Lean; i.Title = "Lean"; i.Category = "Procedural"; i.Width = 180.0f;
				i.Description = "Leans a bone (hips, spine) into turns and against acceleration, from how the character moves. "
					"Amount: degrees per unit of turning, Max: the limit";
				i.Numbers = { { "Amount", 0.0f, 20.0f }, { "Max", 0.0f, 60.0f }, { "Smoothing", 0.0f, 20.0f } };
				i.Build = [](Node& n) {
					n.Inputs = { PoseIn("Pose"), In("Alpha", PinType::Float, 1.0f, { 0.0f, 1.0f }) };
					n.Outputs = { PoseOut() };
					if (!n.Properties.count("Amount")) n.Properties["Amount"] = "4";
					if (!n.Properties.count("Max")) n.Properties["Max"] = "20";
					if (!n.Properties.count("Smoothing")) n.Properties["Smoothing"] = "6";
				};
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::FootPlacement; i.Title = "Foot Placement"; i.Category = "Procedural"; i.Width = 210.0f;
				i.Description = "Feet on uneven ground: each foot is put where the ground is under it (physics colliders), the "
					"pelvis comes down so the lower foot reaches, the legs bend with two-bone IK and the feet tilt with slopes";
				i.Numbers = { { "Max Step", 0.05f, 2.0f }, { "Smoothing", 0.0f, 30.0f } };
				i.Toggles = { "Align to Slope" };
				i.Build = [](Node& n) {
					n.Inputs = { PoseIn("Pose"), In("Alpha", PinType::Float, 1.0f, { 0.0f, 1.0f }) };
					n.Outputs = { PoseOut() };
					if (!n.Properties.count("Max Step")) n.Properties["Max Step"] = "0.5";
					if (!n.Properties.count("Smoothing")) n.Properties["Smoothing"] = "12";
					if (!n.Properties.count("Align to Slope")) n.Properties["Align to Slope"] = "1";
				};
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::ProceduralLegs; i.Title = "Procedural Legs"; i.Category = "Procedural"; i.Width = 220.0f;
				i.Description = "Legs that walk on their own (spiders, robots, creatures): each foot stays planted on the ground "
					"until the body moves too far from it, then steps ahead on an arc. Legs step in two alternating groups";
				i.Numbers = { { "Step Distance", 0.02f, 3.0f }, { "Step Time", 0.05f, 2.0f }, { "Step Height", 0.0f, 2.0f }, { "Lead", 0.0f, 2.0f } };
				i.Build = [](Node& n) {
					n.Inputs = { PoseIn("Pose"), In("Alpha", PinType::Float, 1.0f, { 0.0f, 1.0f }) };
					n.Outputs = { PoseOut() };
					if (!n.Properties.count("Step Distance")) n.Properties["Step Distance"] = "0.35";
					if (!n.Properties.count("Step Time")) n.Properties["Step Time"] = "0.22";
					if (!n.Properties.count("Step Height")) n.Properties["Step Height"] = "0.12";
					if (!n.Properties.count("Lead")) n.Properties["Lead"] = "0.6";
				};
				add(i);
			}

			// ================================================================ State machines
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::Entry; i.Title = "Entry"; i.Category = "State Machine"; i.Unique = true; i.Width = 110.0f;
				i.Description = "The state the machine starts in";
				i.Build = [](Node& n) { n.Outputs = { Out("Start", PinType::Transition) }; };
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::State; i.Title = "State"; i.Category = "State Machine"; i.Width = 150.0f; i.Renameable = true;
				i.Description = "A pose graph that plays while the machine is in it. Tab or double-click to open it. "
					"Its Out goes through Transition nodes to other states";
				i.Build = [](Node& n) {
					Pin in = In("In", PinType::Transition);
					in.MultiInput = true;
					in.HideValue = true;
					n.Inputs = { in };
					n.Outputs = { Out("Out", PinType::Transition) };
				};
				i.BuildSubgraph = [](NodeGraph& g) { g.AddNode(Nodes::Output, { 260.0f, 0.0f }); };
				add(i);
				i.TypeName = Nodes::Conduit; i.Title = "Conduit";
				i.Description = "A branching point: a transition into it is taken only when one of its own transitions is ready too";
				i.BuildSubgraph = nullptr;
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::AnyState; i.Title = "Any State"; i.Category = "State Machine"; i.Width = 120.0f;
				i.Description = "Its transitions are tested from every state, before the state's own";
				i.Build = [](Node& n) { n.Outputs = { Out("Out", PinType::Transition) }; };
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::Transition; i.Title = "Transition"; i.Category = "State Machine"; i.Width = 150.0f; i.PropertiesInDetails = true;
				i.Description = "From a state's Out to another state's In. Taken when Condition (and the expression, if any) is true "
					"and the exit time is reached; then blends over Duration";
				i.Enums = { { "Blend", kBlendModes }, { "Curve", kCurves } };
				i.Toggles = { "Has Exit Time", "Interruptible", "Can Enter Self" };
				i.Numbers = { { "Duration", 0.0f, 3.0f }, { "Exit Time", 0.0f, 1.0f }, { "Priority", -10.0f, 10.0f, true } };
				i.Build = [](Node& n) {
					Pin from = In("From", PinType::Transition);
					from.HideValue = true;
					n.Inputs = { from, In("Condition", PinType::Bool, 1.0f) };
					n.Outputs = { Out("To", PinType::Transition) };
					if (!n.Properties.count("Duration")) n.Properties["Duration"] = "0.2";
					if (!n.Properties.count("Exit Time")) n.Properties["Exit Time"] = "1";
					if (!n.Properties.count("Interruptible")) n.Properties["Interruptible"] = "1";
				};
				add(i);
			}

			// ================================================================ Values
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::Parameter; i.Title = "Get Parameter"; i.Category = "Values"; i.Width = 170.0f;
				i.Description = "A parameter of the graph: what scripts and blueprints set";
				i.Build = [](Node& n) { n.Outputs = { Out("Value", PinType::Float), Out("Is Set", PinType::Bool), Out("Vector", PinType::Vec3) }; };
				i.PinVisible = [](const Node& n, const Pin& p) {
					const std::string t = Prop(n, "Type", "Float");
					if (p.Name == "Is Set") return t == "Bool" || t == "Trigger";
					if (p.Name == "Vector") return t == "Vector";
					return t == "Float" || t == "Int";
				};
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::Float; i.Title = "Float"; i.Category = "Values"; i.Width = 130.0f;
				i.Build = [](Node& n) { n.Inputs = { In("Value", PinType::Float) }; n.Outputs = { Out("Value", PinType::Float) }; };
				add(i);
				i.TypeName = Nodes::Bool; i.Title = "Bool";
				i.Build = [](Node& n) { n.Inputs = { In("Value", PinType::Bool) }; n.Outputs = { Out("Value", PinType::Bool) }; };
				add(i);
				i.TypeName = Nodes::Vector; i.Title = "Vector"; i.Width = 140.0f;
				i.Build = [](Node& n) { n.Inputs = { In("X", PinType::Float), In("Y", PinType::Float), In("Z", PinType::Float) }; n.Outputs = { Out("Vector", PinType::Vec3) }; };
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::Math; i.Title = "Math"; i.Category = "Values"; i.Width = 150.0f;
				i.Enums = { { "Operation", { "Add", "Subtract", "Multiply", "Divide", "Min", "Max", "Power", "Modulo",
					"Abs", "Negate", "Sign", "Floor", "Round", "Sqrt", "Sin", "Cos" } } };
				i.Build = [](Node& n) { n.Inputs = { In("A", PinType::Float), In("B", PinType::Float) }; n.Outputs = { Out("Result", PinType::Float) }; };
				i.PinVisible = [](const Node& n, const Pin& p) {
					if (p.Name != "B") return true;
					static const std::vector<std::string> unary = { "Abs", "Negate", "Sign", "Floor", "Round", "Sqrt", "Sin", "Cos" };
					return std::find(unary.begin(), unary.end(), Prop(n, "Operation", "Add")) == unary.end();
				};
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::Compare; i.Title = "Compare"; i.Category = "Values"; i.Width = 150.0f;
				i.Enums = { { "Operation", { "Greater", "Greater Equal", "Less", "Less Equal", "Equal", "Not Equal" } } };
				i.Build = [](Node& n) { n.Inputs = { In("A", PinType::Float), In("B", PinType::Float) }; n.Outputs = { Out("Result", PinType::Bool) }; };
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::Logic; i.Title = "Logic"; i.Category = "Values"; i.Width = 140.0f;
				i.Enums = { { "Operation", { "And", "Or", "Xor", "Not" } } };
				i.Build = [](Node& n) { n.Inputs = { In("A", PinType::Bool), In("B", PinType::Bool) }; n.Outputs = { Out("Result", PinType::Bool) }; };
				i.PinVisible = [](const Node& n, const Pin& p) { return p.Name != "B" || Prop(n, "Operation", "And") != "Not"; };
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::Clamp; i.Title = "Clamp"; i.Category = "Values"; i.Width = 140.0f;
				i.Build = [](Node& n) { n.Inputs = { In("Value", PinType::Float), In("Min", PinType::Float, 0.0f), In("Max", PinType::Float, 1.0f) }; n.Outputs = { Out("Result", PinType::Float) }; };
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::MapRange; i.Title = "Map Range"; i.Category = "Values"; i.Width = 150.0f;
				i.Toggles = { "Clamp" };
				i.Build = [](Node& n) {
					n.Inputs = { In("Value", PinType::Float), In("From Min", PinType::Float, 0.0f), In("From Max", PinType::Float, 1.0f),
						In("To Min", PinType::Float, 0.0f), In("To Max", PinType::Float, 1.0f) };
					n.Outputs = { Out("Result", PinType::Float) };
					if (!n.Properties.count("Clamp")) n.Properties["Clamp"] = "1";
				};
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::Select; i.Title = "Select"; i.Category = "Values"; i.Width = 140.0f;
				i.Description = "True or False by Condition";
				i.Build = [](Node& n) { n.Inputs = { In("Condition", PinType::Bool), In("True", PinType::Float, 1.0f), In("False", PinType::Float, 0.0f) }; n.Outputs = { Out("Result", PinType::Float) }; };
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::Expression; i.Title = "Expression"; i.Category = "Values"; i.Width = 220.0f;
				i.Description = "A Python-like expression over the parameters and state_time, normalized_time, remaining "
					"(e.g. speed > 0.1 and not crouch)";
				i.Build = [](Node& n) { n.Outputs = { Out("Value", PinType::Float) }; };
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::StateInfo; i.Title = "State Info"; i.Category = "Values"; i.Width = 170.0f;
				i.Description = "Of the state a transition leaves (or the state it is in): seconds in it, normalized time "
					"(loops add up), seconds / ratio left of its clip, its blend weight";
				i.Enums = { { "Value", { "Time In State", "Normalized Time", "Time Remaining", "Time Remaining Ratio", "Blend Weight" } } };
				i.Build = [](Node& n) { n.Outputs = { Out("Value", PinType::Float) }; };
				add(i);
			}
			{
				NodeTypeInfo i;
				i.TypeName = Nodes::Curve; i.Title = "Get Curve"; i.Category = "Values"; i.Width = 160.0f;
				i.Description = "A curve of the playing clips (an action's custom property [\"name\"]), blended by their weights";
				i.Build = [](Node& n) { n.Outputs = { Out("Value", PinType::Float) }; };
				add(i);
			}
			return r;
		}

		const std::vector<std::string> kStateMachineTypes = { Nodes::Entry, Nodes::State, Nodes::Conduit, Nodes::AnyState, Nodes::Transition };
		const std::vector<std::string> kValueTypes = { Nodes::Parameter, Nodes::Float, Nodes::Bool, Nodes::Vector, Nodes::Math, Nodes::Compare,
			Nodes::Logic, Nodes::Clamp, Nodes::MapRange, Nodes::Select, Nodes::Expression, Nodes::StateInfo, Nodes::Curve,
			Nodes::Time, Nodes::Oscillator, Nodes::Noise, Nodes::Smooth, Nodes::SpringValue, Nodes::Random, Nodes::Motion };
	}

	bool IsStateMachineNode(const std::string& type) { return std::find(kStateMachineTypes.begin(), kStateMachineTypes.end(), type) != kStateMachineTypes.end(); }
	bool IsValueNode(const std::string& type) { return std::find(kValueTypes.begin(), kValueTypes.end(), type) != kValueTypes.end(); }
	bool IsPoseNode(const std::string& type) { return type.rfind("Anim.", 0) == 0 && !IsStateMachineNode(type) && !IsValueNode(type); }

	const NodeRegistry& AnimNodeRegistry() {
		static const NodeRegistry registry = BuildRegistry();
		return registry;
	}

	// ------------------------------------------------------------------ document

	AnimGraphDocument::AnimGraphDocument() : Root(std::make_shared<NodeGraph>(&AnimNodeRegistry())) {}
	AnimGraphDocument::AnimGraphDocument(const AnimGraphDocument& o)
		: Parameters(o.Parameters), Root(o.Root ? std::make_shared<NodeGraph>(*o.Root) : std::make_shared<NodeGraph>(&AnimNodeRegistry())) {}
	AnimGraphDocument& AnimGraphDocument::operator=(const AnimGraphDocument& o) {
		if (this == &o) return *this;
		Parameters = o.Parameters;
		Root = o.Root ? std::make_shared<NodeGraph>(*o.Root) : std::make_shared<NodeGraph>(&AnimNodeRegistry());
		return *this;
	}
	int AnimGraphDocument::FindParameter(const std::string& name) const {
		for (size_t i = 0; i < Parameters.size(); i++) if (Parameters[i].Name == name) return int(i);
		return -1;
	}

	// ------------------------------------------------------------------ text properties

	namespace {
		std::vector<std::string> Split(const std::string& s, char sep) {
			std::vector<std::string> out;
			std::string cur;
			for (char c : s) {
				if (c == sep) { out.push_back(cur); cur.clear(); }
				else cur += c;
			}
			out.push_back(cur);
			return out;
		}
		std::string Trim(const std::string& s) {
			size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
			return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
		}
		std::string Num(float v) {
			char buf[32];
			snprintf(buf, sizeof(buf), "%g", v);
			return buf;
		}
	}

	std::vector<Notify> ParseNotifies(const std::string& text) {
		std::vector<Notify> out;
		for (const auto& part : Split(text, ';')) {
			const std::string p = Trim(part);
			if (p.empty()) continue;
			const size_t at = p.rfind('@');
			Notify n;
			n.Name = Trim(at == std::string::npos ? p : p.substr(0, at));
			n.Time = at == std::string::npos ? 0.0f : static_cast<float>(std::atof(p.c_str() + at + 1));
			if (!n.Name.empty()) out.push_back(n);
		}
		return out;
	}
	std::string FormatNotifies(const std::vector<Notify>& notifies) {
		std::string s;
		for (const auto& n : notifies) s += (s.empty() ? "" : ";") + n.Name + "@" + Num(n.Time);
		return s;
	}

	std::vector<MotionSample> ParseSamples(const std::string& text) {
		std::vector<MotionSample> out;
		for (const auto& part : Split(text, ';')) {
			if (Trim(part).empty()) continue;
			const auto f = Split(part, '|');
			MotionSample s;
			s.Clip = Trim(f[0]);
			if (f.size() > 1) s.Position.x = static_cast<float>(std::atof(f[1].c_str()));
			if (f.size() > 2) s.Position.y = static_cast<float>(std::atof(f[2].c_str()));
			if (f.size() > 3) s.Speed = static_cast<float>(std::atof(f[3].c_str()));
			out.push_back(s);
		}
		return out;
	}
	std::string FormatSamples(const std::vector<MotionSample>& samples) {
		std::string s;
		for (const auto& m : samples) s += (s.empty() ? "" : ";") + m.Clip + "|" + Num(m.Position.x) + "|" + Num(m.Position.y) + "|" + Num(m.Speed);
		return s;
	}

	std::vector<std::string> ParseNames(const std::string& text) {
		std::vector<std::string> out;
		for (const auto& part : Split(text, ',')) if (std::string t = Trim(part); !t.empty()) out.push_back(t);
		return out;
	}

	std::string FormatCurvePoints(const FCurve& curve) {
		std::string s;
		for (const auto& k : curve.Keys) s += (s.empty() ? "" : ";") + Num(k.Co.x) + "," + Num(k.Co.y);
		return s;
	}
	void ParseCurvePoints(const std::string& text, FCurve& curve) {
		curve.Keys.clear();
		for (const auto& part : Split(text, ';')) {
			const auto xy = Split(part, ',');
			if (xy.size() < 2 || Trim(xy[0]).empty()) continue;
			Keyframe k;
			k.Co = { static_cast<float>(std::atof(xy[0].c_str())), static_cast<float>(std::atof(xy[1].c_str())) };
			k.Interp = Interpolation::Linear;
			curve.Keys.push_back(k);
		}
		std::sort(curve.Keys.begin(), curve.Keys.end(), [](const Keyframe& a, const Keyframe& b) { return a.Co.x < b.Co.x; });
	}

	BlendCurve BlendCurveFromName(const std::string& name) {
		if (name == "Linear") return BlendCurve::Linear;
		if (name == "Ease In") return BlendCurve::EaseIn;
		if (name == "Ease Out") return BlendCurve::EaseOut;
		if (name == "Ease In Out") return BlendCurve::EaseInOut;
		if (name == "Custom") return BlendCurve::Custom;
		return BlendCurve::SmoothStep;
	}
	const char* BlendCurveName(BlendCurve c) {
		switch (c) {
			case BlendCurve::Linear: return "Linear";
			case BlendCurve::EaseIn: return "Ease In";
			case BlendCurve::EaseOut: return "Ease Out";
			case BlendCurve::EaseInOut: return "Ease In Out";
			case BlendCurve::Custom: return "Custom";
			default: return "Smooth Step";
		}
	}

	// ------------------------------------------------------------------ building

	namespace {
		// Node pointers move when nodes are added: everything goes through IDs
		ID AddAt(NodeGraph& g, const char* type, glm::vec2 at) { Node* n = g.AddNode(type, at); return n ? n->NodeID : 0; }
		Node& N(NodeGraph& g, ID id) { return *g.FindNode(id); }
		void Connect(NodeGraph& g, ID from, const char* out, ID to, const char* in) {
			const Pin* a = N(g, from).FindOutput(out);
			const Pin* b = N(g, to).FindInput(in);
			if (a && b) g.Connect(a->PinID, b->PinID);
		}
		void SetFloat(NodeGraph& g, ID node, const char* in, float v) { if (Pin* p = N(g, node).FindInput(in)) p->DefaultValue = glm::vec4(v); }
		ID Param(NodeGraph& g, const AnimGraphDocument& doc, const std::string& name, glm::vec2 at) {
			const ID id = AddAt(g, Nodes::Parameter, at);
			N(g, id).Properties["Parameter"] = name;
			const int i = doc.FindParameter(name);
			N(g, id).Properties["Type"] = i >= 0 ? ParamTypeName(doc.Parameters[i].Type) : "Float";
			return id;
		}
		// A float input fed by `value * parameter` (or the constant when there is no parameter)
		void FeedScaled(NodeGraph& g, const AnimGraphDocument& doc, ID node, const char* in, float value, const std::string& param, glm::vec2 at) {
			if (param.empty()) { SetFloat(g, node, in, value); return; }
			const ID p = Param(g, doc, param, at);
			const char* out = doc.FindParameter(param) >= 0 && (doc.Parameters[doc.FindParameter(param)].Type == ParamType::Bool
				|| doc.Parameters[doc.FindParameter(param)].Type == ParamType::Trigger) ? "Is Set" : "Value";
			if (value == 1.0f) { Connect(g, p, out, node, in); return; }
			const ID m = AddAt(g, Nodes::Math, at + glm::vec2(190.0f, 0.0f));
			N(g, m).Properties["Operation"] = "Multiply";
			SetFloat(g, m, "B", value);
			Connect(g, p, out, m, "A");
			Connect(g, m, "Result", node, in);
		}

		ID BuildMotion(NodeGraph& g, const AnimGraphDocument& doc, const GraphState& s) {
			const glm::vec2 at(-60.0f, 0.0f);
			ID player = 0;
			switch (s.M.Type) {
				case MotionType::BindPose:
					return AddAt(g, Nodes::BindPose, at);
				case MotionType::Clip:
					player = AddAt(g, Nodes::Clip, at);
					N(g, player).Properties["Clip"] = s.M.Clip;
					break;
				case MotionType::BlendSpace1D:
				case MotionType::BlendSpace2D: {
					const bool two = s.M.Type == MotionType::BlendSpace2D;
					player = AddAt(g, two ? Nodes::BlendSpace2D : Nodes::BlendSpace1D, at);
					N(g, player).Properties["Samples"] = FormatSamples(s.M.Samples);
					if (!s.M.ParamX.empty()) Connect(g, Param(g, doc, s.M.ParamX, { -360.0f, -60.0f }), "Value", player, "X");
					if (two && !s.M.ParamY.empty()) Connect(g, Param(g, doc, s.M.ParamY, { -360.0f, 40.0f }), "Value", player, "Y");
					break;
				}
			}
			N(g, player).Properties["Loop"] = s.M.Loop ? "1" : "0";
			if (!s.Notifies.empty()) N(g, player).Properties["Notifies"] = FormatNotifies(s.Notifies);
			FeedScaled(g, doc, player, "Play Rate", s.Speed, s.SpeedParam, { -420.0f, 140.0f });
			return player;
		}

		ID BuildLayer(NodeGraph& root, const AnimGraphDocument& doc, const GraphLayer& layer, glm::vec2 at) {
			const ID sm = AddAt(root, Nodes::StateMachine, at);
			N(root, sm).Title = layer.Name;
			NodeGraph& g = *N(root, sm).Subgraph;
			const ID entry = g.FindNodeByType(Nodes::Entry)->NodeID;

			// States where they were in the old editor (a grid when they were never placed)
			bool placed = false;
			for (const auto& s : layer.States) placed |= s.EditorPosition != glm::vec2(0.0f);
			std::vector<ID> states;
			for (size_t i = 0; i < layer.States.size(); i++) {
				const GraphState& s = layer.States[i];
				const glm::vec2 p = placed ? s.EditorPosition * 1.4f : glm::vec2(320.0f * float(i % 4), 220.0f * float(i / 4));
				const ID st = AddAt(g, Nodes::State, p);
				N(g, st).Title = s.Name;
				NodeGraph& inner = *N(g, st).Subgraph;
				const ID out = inner.FindNodeByType(Nodes::Output)->NodeID;
				const ID motion = BuildMotion(inner, doc, s);
				Connect(inner, motion, "Pose", out, "Pose");
				states.push_back(st);
			}
			if (!states.empty()) {
				const int e = std::clamp(layer.Entry, 0, int(states.size()) - 1);
				N(g, entry).Position = N(g, states[e]).Position + glm::vec2(-300.0f, 0.0f);
				Connect(g, entry, "Start", states[e], "In");
			}

			ID any = 0;
			for (size_t t = 0; t < layer.Transitions.size(); t++) {
				const Transition& tr = layer.Transitions[t];
				if (tr.To < 0 || tr.To >= int(states.size()) || tr.From >= int(states.size())) continue;
				if (tr.From < 0 && !any) any = AddAt(g, Nodes::AnyState, N(g, entry).Position + glm::vec2(0.0f, 180.0f));
				const ID from = tr.From < 0 ? any : states[tr.From];
				const glm::vec2 mid = (N(g, from).Position + N(g, states[tr.To]).Position) * 0.5f + glm::vec2(0.0f, 60.0f * float(t % 3));
				const ID tn = AddAt(g, Nodes::Transition, mid);
				Node& n = N(g, tn);
				if (!tr.Condition.empty()) n.Properties["Expression"] = tr.Condition;
				n.Properties["Has Exit Time"] = tr.HasExitTime ? "1" : "0";
				n.Properties["Exit Time"] = Num(tr.ExitTime);
				n.Properties["Duration"] = Num(tr.Duration);
				n.Properties["Curve"] = BlendCurveName(tr.Curve);
				if (tr.Curve == BlendCurve::Custom) n.Properties["Custom Curve"] = FormatCurvePoints(tr.CustomCurve);
				n.Properties["Interruptible"] = tr.CanInterrupt ? "1" : "0";
				n.Properties["Can Enter Self"] = tr.ToSelf ? "1" : "0";
				Connect(g, from, "Out", tn, "From");
				Connect(g, tn, "To", states[tr.To], "In");
			}
			return sm;
		}
	}

	AnimGraphDocument NewDocument() {
		AnimGraphDocument doc;
		NodeGraph& root = *doc.Root;
		const ID out = AddAt(root, Nodes::Output, { 300.0f, 0.0f });
		const ID sm = AddAt(root, Nodes::StateMachine, { 0.0f, 0.0f });
		N(root, sm).Title = "Locomotion";
		NodeGraph& g = *N(root, sm).Subgraph;
		const ID idle = AddAt(g, Nodes::State, { 0.0f, 0.0f });
		N(g, idle).Title = "Idle";
		Connect(g, g.FindNodeByType(Nodes::Entry)->NodeID, "Start", idle, "In");
		Connect(root, sm, "Pose", out, "Pose");
		return doc;
	}

	AnimGraphDocument ConvertLegacy(const AnimGraph& legacy) {
		AnimGraphDocument doc;
		doc.Parameters = legacy.Parameters;
		NodeGraph& root = *doc.Root;
		const float step = 260.0f;
		const float x0 = -step * float(legacy.Layers.size() + 1);
		const ID out = AddAt(root, Nodes::Output, { step, 0.0f });
		ID current = 0;   // what the layers so far give

		for (size_t l = 0; l < legacy.Layers.size(); l++) {
			const GraphLayer& layer = legacy.Layers[l];
			const glm::vec2 at(x0, 200.0f * float(l));
			const ID sm = BuildLayer(root, doc, layer, at);
			const bool fullWeight = layer.Weight == 1.0f && layer.WeightParam.empty();
			const glm::vec2 blendAt(x0 + step * float(l + 1), 200.0f * float(l) - 40.0f);
			const bool additive = layer.Additive && l > 0;
			if (l == 0 && fullWeight && layer.MaskBone.empty()) { current = sm; continue; }
			if (!current) current = AddAt(root, Nodes::BindPose, { x0, -200.0f });
			ID blend = 0;
			const char* weightPin = "Alpha";
			if (additive) {
				blend = AddAt(root, Nodes::ApplyAdditive, blendAt);
				Connect(root, current, "Pose", blend, "Base");
				Connect(root, sm, "Pose", blend, "Additive");
				if (!layer.MaskBone.empty()) N(root, blend).Properties["Bones"] = layer.MaskBone;
			}
			else if (!layer.MaskBone.empty()) {
				blend = AddAt(root, Nodes::LayeredBlend, blendAt);
				Connect(root, current, "Pose", blend, "Base");
				Connect(root, sm, "Pose", blend, "Blend");
				N(root, blend).Properties["Bones"] = layer.MaskBone;
				weightPin = "Weight";
			}
			else {
				blend = AddAt(root, Nodes::Blend, blendAt);
				Connect(root, current, "Pose", blend, "A");
				Connect(root, sm, "Pose", blend, "B");
			}
			FeedScaled(root, doc, blend, weightPin, layer.Weight, layer.WeightParam, blendAt + glm::vec2(-380.0f, 160.0f));
			current = blend;
		}
		if (current) Connect(root, current, "Pose", out, "Pose");
		return doc;
	}

	AnimGraphDocument FromClips(const std::vector<std::string>& clips) {
		AnimGraph legacy;
		legacy.Parameters.push_back({ "clip", ParamType::Int, 0.0f });
		GraphLayer l;
		l.Name = "Clips";
		for (size_t i = 0; i < clips.size(); i++) {
			GraphState s;
			s.Name = clips[i];
			s.M.Clip = clips[i];
			s.EditorPosition = { 250.0f * float(i % 4), 150.0f * float(i / 4) };
			l.States.push_back(s);
			Transition t;
			t.From = -1;
			t.To = int(i);
			t.Condition = "clip == " + std::to_string(i);
			t.Duration = 0.25f;
			l.Transitions.push_back(t);
		}
		legacy.Layers.push_back(std::move(l));
		return ConvertLegacy(legacy);
	}
}
