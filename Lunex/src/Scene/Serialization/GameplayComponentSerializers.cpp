#include "stpch.h"
#include "ComponentSerializerEntries.h"
#include "YamlFields.h"

#include "Scene/Components.h"
#include "Animation/Serialization/AnimYaml.h"
#include "Assets/Animation/RigAsset.h"
#include "Project/Project.h"

namespace Lunex::ComponentSerializers::Entries {

	using YamlFields::Read;

	ComponentSerializer Blueprint() {
		return ComponentSerializer::For<BlueprintComponent>("BlueprintComponent",
			[](YAML::Emitter& out, const BlueprintComponent& c) {
				out << YAML::Key << "Blueprint" << YAML::Value << c.BlueprintPath;
				if (c.Values.empty()) return;
				out << YAML::Key << "Values" << YAML::BeginMap;
				for (const auto& [name, value] : c.Values) out << YAML::Key << name << YAML::Value << value;
				out << YAML::EndMap;
			},
			[](const YAML::Node& node, Entity entity) {
				auto& c = entity.AddOrReplaceComponent<BlueprintComponent>();
				Read(node, "Blueprint", c.BlueprintPath, "BlueprintComponent");
				for (const auto& value : node["Values"]) c.Values[value.first.as<std::string>()] = value.second.as<std::string>("");
			});
	}

	namespace {
		// Public variables edited in the inspector, per script
		void WriteFieldOverrides(YAML::Emitter& out, const ScriptComponent& c, size_t script) {
			if (script >= c.FieldOverrides.size() || c.FieldOverrides[script].empty()) return;
			out << YAML::Key << "Fields" << YAML::Value << YAML::BeginSeq;
			for (const auto& [name, value] : c.FieldOverrides[script]) {
				out << YAML::BeginMap;
				out << YAML::Key << "Name" << YAML::Value << name;
				out << YAML::Key << "Type" << YAML::Value << ScriptFieldTypeToString(value.Type);
				if (value.Type == ScriptFieldType::String) out << YAML::Key << "Value" << YAML::Value << value.String;
				else out << YAML::Key << "Value" << YAML::Value << value.Number;
				out << YAML::EndMap;
			}
			out << YAML::EndSeq;
		}

		void ReadFieldOverrides(const YAML::Node& fields, std::unordered_map<std::string, ScriptFieldValue>& overrides) {
			for (auto field : fields) {
				ScriptFieldValue value;
				if (!field["Name"] || !field["Type"] || !field["Value"]) continue;
				if (!ScriptFieldTypeFromString(field["Type"].as<std::string>(), value.Type)) continue;
				if (value.Type == ScriptFieldType::String) value.String = field["Value"].as<std::string>();
				else value.Number = field["Value"].as<glm::vec4>();
				overrides[field["Name"].as<std::string>()] = value;
			}
		}
	}

	ComponentSerializer Script() {
		return ComponentSerializer::For<ScriptComponent>("ScriptComponent",
			[](YAML::Emitter& out, ScriptComponent& c) {
				out << YAML::Key << "Scripts" << YAML::Value << YAML::BeginSeq;
				for (size_t i = 0; i < c.GetScriptCount(); i++) {
					out << YAML::BeginMap;
					out << YAML::Key << "ScriptPath" << YAML::Value << c.GetScriptPath(i);
					WriteFieldOverrides(out, c, i);
					out << YAML::EndMap;
				}
				out << YAML::EndSeq;
				out << YAML::Key << "AutoCompile" << YAML::Value << c.AutoCompile;
			},
			[](const YAML::Node& node, Entity entity) {
				auto& c = entity.AddComponent<ScriptComponent>();
				// Older files kept the blueprint inside the script component
				if (node["Blueprint"] && !entity.HasComponent<BlueprintComponent>())
					entity.AddComponent<BlueprintComponent>().BlueprintPath = node["Blueprint"].as<std::string>();

				if (auto scripts = node["Scripts"]; scripts && scripts.IsSequence()) {
					for (auto script : scripts) {
						const std::string path = script["ScriptPath"] ? script["ScriptPath"].as<std::string>() : std::string();
						if (path.empty()) continue;
						c.AddScript(path);
						if (auto fields = script["Fields"]; fields && fields.IsSequence()) ReadFieldOverrides(fields, c.FieldOverrides.back());
					}
				}
				else if (node["ScriptPath"]) {
					// Older files: a single script
					const std::string path = node["ScriptPath"].as<std::string>();
					if (!path.empty()) c.AddScript(path);
				}
				Read(node, "AutoCompile", c.AutoCompile, "ScriptComponent");
			});
	}

	ComponentSerializer Animator() {
		return ComponentSerializer::For<AnimatorComponent>("AnimatorComponent",
			[](YAML::Emitter& out, const AnimatorComponent& c) {
				out << YAML::Key << "ClipIndex" << YAML::Value << c.ClipIndex;
				out << YAML::Key << "Speed" << YAML::Value << c.Speed;
				out << YAML::Key << "Loop" << YAML::Value << c.Loop;
				out << YAML::Key << "PlayOnStart" << YAML::Value << c.PlayOnStart;
				out << YAML::Key << "PreviewInEditor" << YAML::Value << c.PreviewInEditor;
				out << YAML::Key << "BlendDuration" << YAML::Value << c.BlendDuration;
				if (c.PreserveVolume) out << YAML::Key << "PreserveVolume" << YAML::Value << true;
				if (!c.Graph.empty()) out << YAML::Key << "Graph" << YAML::Value << c.Graph;
				if (c.RootMotion != Anim::RootMotionMode::Off) {
					out << YAML::Key << "RootMotion" << YAML::Value << int(c.RootMotion);
					if (!c.RootMotionBone.empty()) out << YAML::Key << "RootMotionBone" << YAML::Value << c.RootMotionBone;
					out << YAML::Key << "RootMotionRotation" << YAML::Value << c.RootMotionRotation;
				}
				if (!c.AnimationAssets.empty()) {
					out << YAML::Key << "AnimationAssets" << YAML::Value << YAML::BeginSeq;
					for (const auto& asset : c.AnimationAssets) out << asset;
					out << YAML::EndSeq;
				}
				if (!c.NlaTracks.empty() || !c.NlaPlayActive || c.ActiveBlend != Anim::NlaBlend::Replace || c.ActiveInfluence != 1.0f) {
					out << YAML::Key << "Nla" << YAML::Value << YAML::BeginMap;
					out << YAML::Key << "PlayActive" << YAML::Value << c.NlaPlayActive;
					out << YAML::Key << "ActiveBlend" << YAML::Value << int(c.ActiveBlend);
					out << YAML::Key << "ActiveInfluence" << YAML::Value << c.ActiveInfluence;
					out << YAML::Key << "Tracks" << YAML::Value << YAML::BeginSeq;
					for (const auto& track : c.NlaTracks) {
						out << YAML::BeginMap;
						out << YAML::Key << "Name" << YAML::Value << track.Name;
						if (track.Muted) out << YAML::Key << "Muted" << YAML::Value << true;
						if (track.Solo) out << YAML::Key << "Solo" << YAML::Value << true;
						if (track.Locked) out << YAML::Key << "Locked" << YAML::Value << true;
						out << YAML::Key << "Strips" << YAML::Value << YAML::BeginSeq;
						for (const auto& strip : track.Strips) {
							out << YAML::BeginMap;
							out << YAML::Key << "Name" << YAML::Value << strip.Name;
							out << YAML::Key << "Clip" << YAML::Value << strip.Clip;
							out << YAML::Key << "Start" << YAML::Value << strip.Start;
							out << YAML::Key << "ClipStart" << YAML::Value << strip.ClipStart;
							out << YAML::Key << "ClipEnd" << YAML::Value << strip.ClipEnd;
							out << YAML::Key << "Scale" << YAML::Value << strip.Scale;
							out << YAML::Key << "Repeat" << YAML::Value << strip.Repeat;
							out << YAML::Key << "BlendIn" << YAML::Value << strip.BlendIn;
							out << YAML::Key << "BlendOut" << YAML::Value << strip.BlendOut;
							out << YAML::Key << "Blend" << YAML::Value << int(strip.Blend);
							out << YAML::Key << "Extend" << YAML::Value << int(strip.Extend);
							if (strip.UseInfluence) out << YAML::Key << "Influence" << YAML::Value << strip.Influence;
							if (strip.Reversed) out << YAML::Key << "Reversed" << YAML::Value << true;
							if (strip.Muted) out << YAML::Key << "Muted" << YAML::Value << true;
							out << YAML::EndMap;
						}
						out << YAML::EndSeq;
						out << YAML::EndMap;
					}
					out << YAML::EndSeq;
					out << YAML::EndMap;
				}
				if (!c.IKChains.empty()) {
					out << YAML::Key << "IKChains" << YAML::Value << YAML::BeginSeq;
					for (const auto& chain : c.IKChains) {
						out << YAML::BeginMap;
						out << YAML::Key << "EndBone" << YAML::Value << chain.EndBone;
						out << YAML::Key << "ChainLength" << YAML::Value << chain.ChainLength;
						out << YAML::Key << "Target" << YAML::Value << chain.TargetEntity;
						out << YAML::Key << "Weight" << YAML::Value << chain.Weight;
						out << YAML::Key << "Enabled" << YAML::Value << chain.Enabled;
						out << YAML::EndMap;
					}
					out << YAML::EndSeq;
				}
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "AnimatorComponent";
				auto& c = entity.AddOrReplaceComponent<AnimatorComponent>();   // a ragdoll already added one
				Read(node, "ClipIndex", c.ClipIndex, kName);
				Read(node, "Speed", c.Speed, kName);
				Read(node, "Loop", c.Loop, kName);
				Read(node, "PlayOnStart", c.PlayOnStart, kName);
				Read(node, "PreviewInEditor", c.PreviewInEditor, kName);
				Read(node, "BlendDuration", c.BlendDuration, kName);
				Read(node, "PreserveVolume", c.PreserveVolume, kName);
				Read(node, "Graph", c.Graph, kName);
				int rootMotion = 0;
				Read(node, "RootMotion", rootMotion, kName);
				c.RootMotion = static_cast<Anim::RootMotionMode>(std::clamp(rootMotion, 0, 2));
				Read(node, "RootMotionBone", c.RootMotionBone, kName);
				Read(node, "RootMotionRotation", c.RootMotionRotation, kName);
				if (auto assets = node["AnimationAssets"]; assets && assets.IsSequence())
					for (auto asset : assets) c.AnimationAssets.push_back(asset.as<std::string>());
				if (auto nla = node["Nla"]; nla && nla.IsMap()) {
					c.NlaPlayActive = nla["PlayActive"].as<bool>(true);
					c.ActiveBlend = static_cast<Anim::NlaBlend>(std::clamp(nla["ActiveBlend"].as<int>(0), 0, 4));
					c.ActiveInfluence = nla["ActiveInfluence"].as<float>(1.0f);
					if (auto tracks = nla["Tracks"]; tracks && tracks.IsSequence()) {
						for (auto t : tracks) {
							Anim::NlaTrack track;
							track.Name = t["Name"].as<std::string>("NlaTrack");
							track.Muted = t["Muted"].as<bool>(false);
							track.Solo = t["Solo"].as<bool>(false);
							track.Locked = t["Locked"].as<bool>(false);
							if (auto strips = t["Strips"]; strips && strips.IsSequence()) {
								for (auto st : strips) {
									Anim::NlaStrip strip;
									strip.Name = st["Name"].as<std::string>("");
									strip.Clip = st["Clip"].as<std::string>("");
									strip.Start = st["Start"].as<float>(0.0f);
									strip.ClipStart = st["ClipStart"].as<float>(0.0f);
									strip.ClipEnd = st["ClipEnd"].as<float>(1.0f);
									strip.Scale = st["Scale"].as<float>(1.0f);
									strip.Repeat = st["Repeat"].as<float>(1.0f);
									strip.BlendIn = st["BlendIn"].as<float>(0.0f);
									strip.BlendOut = st["BlendOut"].as<float>(0.0f);
									strip.Blend = static_cast<Anim::NlaBlend>(std::clamp(st["Blend"].as<int>(0), 0, 4));
									strip.Extend = static_cast<Anim::NlaExtend>(std::clamp(st["Extend"].as<int>(2), 0, 2));
									if (st["Influence"]) { strip.UseInfluence = true; strip.Influence = st["Influence"].as<float>(1.0f); }
									strip.Reversed = st["Reversed"].as<bool>(false);
									strip.Muted = st["Muted"].as<bool>(false);
									track.Strips.push_back(strip);
								}
							}
							track.SortStrips();
							c.NlaTracks.push_back(std::move(track));
						}
					}
				}
				if (auto chains = node["IKChains"]; chains && chains.IsSequence()) {
					for (auto item : chains) {
						AnimatorComponent::IKChain chain;
						chain.EndBone = item["EndBone"].as<std::string>("");
						chain.ChainLength = item["ChainLength"].as<int>(2);
						chain.TargetEntity = item["Target"].as<uint64_t>(0);
						chain.Weight = item["Weight"].as<float>(1.0f);
						chain.Enabled = item["Enabled"].as<bool>(true);
						c.IKChains.push_back(chain);
					}
				}
			});
	}

	ComponentSerializer BoneAttachment() {
		return ComponentSerializer::For<BoneAttachmentComponent>("BoneAttachmentComponent",
			[](YAML::Emitter& out, const BoneAttachmentComponent& c) { LNX_BONE_ATTACHMENT_FIELDS(LNX_YAML_WRITE_FIELD) },
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "BoneAttachmentComponent";
				auto& c = entity.AddOrReplaceComponent<BoneAttachmentComponent>();
				LNX_BONE_ATTACHMENT_FIELDS(LNX_YAML_READ_FIELD)
			});
	}

	ComponentSerializer Rig() {
		return ComponentSerializer::For<RigComponent>("RigComponent",
			[](YAML::Emitter& out, const RigComponent& c) {
				out << YAML::Key << "Enabled" << YAML::Value << c.Enabled;
				out << YAML::Key << "FrameRate" << YAML::Value << c.FrameRate;
				if (!c.RigAsset.empty()) out << YAML::Key << "RigAsset" << YAML::Value << c.RigAsset;
				Anim::Yaml::WriteFields(out, c);
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "RigComponent";
				auto& c = entity.AddOrReplaceComponent<RigComponent>();
				Read(node, "Enabled", c.Enabled, kName);
				Read(node, "FrameRate", c.FrameRate, kName);
				Read(node, "RigAsset", c.RigAsset, kName);
				Anim::Yaml::Read(node, static_cast<Anim::RigSetup&>(c));
				// A linked .lurig replaces the inline copy (as the AnimationSystem would on its first
				// update); done here, the loaded scene already is what the editor shows (no undo step)
				if (!c.RigAsset.empty())
					if (const auto asset = RigAsset::GetOrLoad(Project::ResolveAssetPath(c.RigAsset))) {
						c.CopySetup(asset->Setup);
						c.LinkedVersion = asset->GetVersion();
					}
				c.Revision++;
			});
	}

	ComponentSerializer SkinWeights() {
		return ComponentSerializer::For<SkinWeightsComponent>("SkinWeightsComponent",
			[](YAML::Emitter& out, const SkinWeightsComponent& c) {
				out << YAML::Key << "Groups" << YAML::Value << YAML::Flow << c.Weights.Groups;
				std::vector<int> locked;
				for (size_t g = 0; g < c.Locked.size() && g < c.Weights.Groups.size(); g++) if (c.Locked[g]) locked.push_back(static_cast<int>(g));
				if (!locked.empty()) out << YAML::Key << "Locked" << YAML::Value << YAML::Flow << locked;
				// Vertex count of each submesh: the weights fit only a model with the same ones
				std::vector<size_t> vertices;
				for (const auto& mesh : c.Weights.Meshes) vertices.push_back(mesh.size());
				out << YAML::Key << "Vertices" << YAML::Value << YAML::Flow << vertices;
				out << YAML::Key << "Weights" << YAML::Value << c.Encoded();
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "SkinWeightsComponent";
				auto& c = entity.AddOrReplaceComponent<SkinWeightsComponent>();
				c.Weights = {};
				c.Locked.clear();
				if (node["Groups"] && node["Groups"].IsSequence())
					for (const auto& g : node["Groups"]) c.Weights.Groups.push_back(g.as<std::string>(""));
				c.Locked.assign(c.Weights.Groups.size(), 0);
				if (node["Locked"] && node["Locked"].IsSequence())
					for (const auto& g : node["Locked"]) {
						const int index = g.as<int>(-1);
						if (index >= 0 && index < static_cast<int>(c.Locked.size())) c.Locked[static_cast<size_t>(index)] = 1;
					}
				std::string text;
				Read(node, "Weights", text, kName);
				if (!text.empty() && !c.Weights.DecodeWeights(text)) {
					LNX_LOG_WARN("SkinWeightsComponent of '{0}': the weights could not be read; the model's own are used", entity.GetName());
					c.Weights = {};
					c.Locked.clear();
				}
				c.Changed();
			});
	}

	ComponentSerializer ShapeKeys() {
		return ComponentSerializer::For<ShapeKeysComponent>("ShapeKeysComponent",
			[](YAML::Emitter& out, const ShapeKeysComponent& c) {
				out << YAML::Key << "Keys" << YAML::Value << YAML::BeginSeq;
				for (const auto& k : c.Keys) {
					out << YAML::BeginMap;
					out << YAML::Key << "Name" << YAML::Value << k.Name;
					out << YAML::Key << "Value" << YAML::Value << k.Value;
					if (k.SliderMin != 0.0f) out << YAML::Key << "SliderMin" << YAML::Value << k.SliderMin;
					if (k.SliderMax != 1.0f) out << YAML::Key << "SliderMax" << YAML::Value << k.SliderMax;
					if (k.Mute) out << YAML::Key << "Mute" << YAML::Value << true;
					if (!k.VertexGroup.empty()) out << YAML::Key << "VertexGroup" << YAML::Value << k.VertexGroup;
					if (!k.RelativeTo.empty()) out << YAML::Key << "RelativeTo" << YAML::Value << k.RelativeTo;
					out << YAML::Key << "Imported" << YAML::Value << k.Imported;
					if (!k.Imported) {
						out << YAML::Key << "Shapes" << YAML::Value << YAML::BeginSeq;
						for (const auto& g : k.Geometry) out << Anim::EncodeShape(g);
						out << YAML::EndSeq;
					}
					if (k.UseDriver) {
						out << YAML::Key << "Driver" << YAML::Value;
						Anim::Yaml::Write(out, k.Driver);
					}
					out << YAML::EndMap;
				}
				out << YAML::EndSeq;
			},
			[](const YAML::Node& node, Entity entity) {
				auto& c = entity.AddOrReplaceComponent<ShapeKeysComponent>();
				c.Keys.clear();
				c.Filled = true;   // the list is the saved one (keys removed in the editor stay removed)
				if (node["Keys"] && node["Keys"].IsSequence())
					for (const auto& item : node["Keys"]) {
						Anim::ShapeKey k;
						k.Name = item["Name"].as<std::string>("");
						k.Value = item["Value"].as<float>(0.0f);
						k.SliderMin = item["SliderMin"].as<float>(0.0f);
						k.SliderMax = item["SliderMax"].as<float>(1.0f);
						k.Mute = item["Mute"].as<bool>(false);
						k.VertexGroup = item["VertexGroup"].as<std::string>("");
						k.RelativeTo = item["RelativeTo"].as<std::string>("");
						k.Imported = item["Imported"].as<bool>(true);
						if (item["Shapes"] && item["Shapes"].IsSequence())
							for (const auto& shape : item["Shapes"]) {
								Anim::ShapeGeometry g;
								if (!Anim::DecodeShape(shape.as<std::string>(""), g)) LNX_LOG_WARN("Shape key '{0}': a shape could not be read", k.Name);
								k.Geometry.push_back(std::move(g));
							}
						if (item["Driver"]) { Anim::Yaml::Read(item["Driver"], k.Driver); k.UseDriver = true; }
						c.Keys.push_back(std::move(k));
					}
				c.Changed();
			});
	}

	ComponentSerializer Armature() {
		return ComponentSerializer::For<ArmatureComponent>("ArmatureComponent",
			[](YAML::Emitter& out, const ArmatureComponent& c) {
				if (!c.Source.empty()) out << YAML::Key << "Source" << YAML::Value << c.Source;
				out << YAML::Key << "Bones" << YAML::Value << YAML::BeginSeq;
				for (const auto& b : c.Bones) {
					out << YAML::Flow << YAML::BeginMap;
					out << YAML::Key << "Name" << YAML::Value << b.Name;
					if (!b.Parent.empty()) out << YAML::Key << "Parent" << YAML::Value << b.Parent;
					out << YAML::Key << "Head" << YAML::Value << YAML::Flow << std::vector<float>{ b.Head.x, b.Head.y, b.Head.z };
					out << YAML::Key << "Tail" << YAML::Value << YAML::Flow << std::vector<float>{ b.Tail.x, b.Tail.y, b.Tail.z };
					if (b.Roll != 0.0f) out << YAML::Key << "Roll" << YAML::Value << b.Roll;
					if (!b.Deform) out << YAML::Key << "Deform" << YAML::Value << false;
					out << YAML::EndMap;
				}
				out << YAML::EndSeq;
			},
			[](const YAML::Node& node, Entity entity) {
				auto& c = entity.AddOrReplaceComponent<ArmatureComponent>();
				c.Source = node["Source"].as<std::string>("");
				c.Bones.clear();
				auto vec = [](const YAML::Node& n, glm::vec3 fallback) {
					if (!n || !n.IsSequence() || n.size() != 3) return fallback;
					return glm::vec3(n[0].as<float>(), n[1].as<float>(), n[2].as<float>());
				};
				if (node["Bones"] && node["Bones"].IsSequence())
					for (const auto& item : node["Bones"]) {
						Anim::ArmatureBone b;
						b.Name = item["Name"].as<std::string>("");
						b.Parent = item["Parent"].as<std::string>("");
						b.Head = vec(item["Head"], glm::vec3(0.0f));
						b.Tail = vec(item["Tail"], b.Head + glm::vec3(0.0f, 0.1f, 0.0f));
						b.Roll = item["Roll"].as<float>(0.0f);
						b.Deform = item["Deform"].as<bool>(true);
						c.Bones.push_back(std::move(b));
					}
				c.Changed();
			});
	}

	ComponentSerializer UIElement() {
		return ComponentSerializer::For<UIElementComponent>("UIElementComponent",
			[](YAML::Emitter& out, const UIElementComponent& c) {
				// Only what is not the default: an element has many options and uses a few
				static const UIElementComponent kDefault;
#define LNX_UI_WRITE(name) if (c.name != kDefault.name) out << YAML::Key << #name << YAML::Value << c.name;
				LNX_UI_FIELDS(LNX_UI_WRITE)
#undef LNX_UI_WRITE
				YamlFields::WriteEnum(out, "Type", c.Type);
				YamlFields::WriteEnum(out, "Anchor", c.Anchor);
				YamlFields::WriteEnum(out, "Action", c.Action);
				if (c.Effect != UIElementComponent::ShowEffect::None) YamlFields::WriteEnum(out, "Effect", c.Effect);
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "UIElementComponent";
				auto& c = entity.AddOrReplaceComponent<UIElementComponent>();
				LNX_UI_FIELDS(LNX_YAML_READ_FIELD)
				YamlFields::ReadEnum(node, "Type", c.Type);
				YamlFields::ReadEnum(node, "Anchor", c.Anchor);
				YamlFields::ReadEnum(node, "Action", c.Action);
				YamlFields::ReadEnum(node, "Effect", c.Effect);
			});
	}

	ComponentSerializer UICanvas() {
		return ComponentSerializer::For<UICanvasComponent>("UICanvasComponent",
			[](YAML::Emitter& out, const UICanvasComponent& c) {
				LNX_UI_CANVAS_FIELDS(LNX_YAML_WRITE_FIELD)
				YamlFields::WriteEnum(out, "Space", c.Space);
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "UICanvasComponent";
				auto& c = entity.AddOrReplaceComponent<UICanvasComponent>();
				LNX_UI_CANVAS_FIELDS(LNX_YAML_READ_FIELD)
				YamlFields::ReadEnum(node, "Space", c.Space);
			});
	}

	ComponentSerializer BehaviorTree() {
		return ComponentSerializer::For<BehaviorTreeComponent>("BehaviorTreeComponent",
			[](YAML::Emitter& out, const BehaviorTreeComponent& c) {
				LNX_YAML_WRITE_FIELD(Tree) LNX_YAML_WRITE_FIELD(Enabled) LNX_YAML_WRITE_FIELD(ShowState)
				if (c.Values.empty()) return;
				out << YAML::Key << "Values" << YAML::BeginMap;
				for (const auto& [name, value] : c.Values) out << YAML::Key << name << YAML::Value << value;
				out << YAML::EndMap;
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "BehaviorTreeComponent";
				auto& c = entity.AddOrReplaceComponent<BehaviorTreeComponent>();
				LNX_YAML_READ_FIELD(Tree) LNX_YAML_READ_FIELD(Enabled) LNX_YAML_READ_FIELD(ShowState)
				for (const auto& value : node["Values"]) c.Values[value.first.as<std::string>()] = value.second.as<std::string>("");
			});
	}

	ComponentSerializer Sequence() {
		return ComponentSerializer::For<SequenceComponent>("SequenceComponent",
			[](YAML::Emitter& out, const SequenceComponent& c) {
				LNX_SEQUENCE_FIELDS(LNX_YAML_WRITE_FIELD)
				if (c.Bindings.empty()) return;
				out << YAML::Key << "Bindings" << YAML::BeginMap;
				for (const auto& [name, entity] : c.Bindings) out << YAML::Key << name << YAML::Value << entity;
				out << YAML::EndMap;
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "SequenceComponent";
				auto& c = entity.AddOrReplaceComponent<SequenceComponent>();
				LNX_SEQUENCE_FIELDS(LNX_YAML_READ_FIELD)
				for (const auto& bound : node["Bindings"]) c.Bindings[bound.first.as<std::string>()] = bound.second.as<uint64_t>(0);
			});
	}

	ComponentSerializer NavMeshVolume() {
		return ComponentSerializer::For<NavMeshVolumeComponent>("NavMeshVolumeComponent",
			[](YAML::Emitter& out, const NavMeshVolumeComponent& c) { LNX_NAV_VOLUME_FIELDS(LNX_YAML_WRITE_FIELD) },
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "NavMeshVolumeComponent";
				auto& c = entity.AddOrReplaceComponent<NavMeshVolumeComponent>();
				LNX_NAV_VOLUME_FIELDS(LNX_YAML_READ_FIELD)
			});
	}

	ComponentSerializer NavModifier() {
		return ComponentSerializer::For<NavModifierComponent>("NavModifierComponent",
			[](YAML::Emitter& out, const NavModifierComponent& c) { LNX_NAV_MODIFIER_FIELDS(LNX_YAML_WRITE_FIELD) },
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "NavModifierComponent";
				auto& c = entity.AddOrReplaceComponent<NavModifierComponent>();
				LNX_NAV_MODIFIER_FIELDS(LNX_YAML_READ_FIELD)
			});
	}

	ComponentSerializer NavLink() {
		return ComponentSerializer::For<NavLinkComponent>("NavLinkComponent",
			[](YAML::Emitter& out, const NavLinkComponent& c) { LNX_NAV_LINK_FIELDS(LNX_YAML_WRITE_FIELD) },
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "NavLinkComponent";
				auto& c = entity.AddOrReplaceComponent<NavLinkComponent>();
				LNX_NAV_LINK_FIELDS(LNX_YAML_READ_FIELD)
			});
	}

	ComponentSerializer NavObstacle() {
		return ComponentSerializer::For<NavObstacleComponent>("NavObstacleComponent",
			[](YAML::Emitter& out, const NavObstacleComponent& c) { LNX_NAV_OBSTACLE_FIELDS(LNX_YAML_WRITE_FIELD) },
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "NavObstacleComponent";
				auto& c = entity.AddOrReplaceComponent<NavObstacleComponent>();
				LNX_NAV_OBSTACLE_FIELDS(LNX_YAML_READ_FIELD)
			});
	}

	ComponentSerializer NavAgent() {
		return ComponentSerializer::For<NavAgentComponent>("NavAgentComponent",
			[](YAML::Emitter& out, const NavAgentComponent& c) { LNX_NAV_AGENT_FIELDS(LNX_YAML_WRITE_FIELD) },
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "NavAgentComponent";
				auto& c = entity.AddOrReplaceComponent<NavAgentComponent>();
				LNX_NAV_AGENT_FIELDS(LNX_YAML_READ_FIELD)
			});
	}

	ComponentSerializer Curve() {
		return ComponentSerializer::For<CurveComponent>("CurveComponent",
			[](YAML::Emitter& out, const CurveComponent& c) {
				YamlFields::WriteEnum(out, "Kind", c.Kind);
				LNX_YAML_WRITE_FIELD(Closed)
				out << YAML::Key << "Points" << YAML::Value << YAML::BeginSeq;
				for (const auto& p : c.Points) {
					out << YAML::Flow << YAML::BeginMap;
					out << YAML::Key << "Position" << YAML::Value << p.Position;
					out << YAML::Key << "TangentIn" << YAML::Value << p.TangentIn;
					out << YAML::Key << "TangentOut" << YAML::Value << p.TangentOut;
					out << YAML::EndMap;
				}
				out << YAML::EndSeq;
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "CurveComponent";
				auto& c = entity.AddOrReplaceComponent<CurveComponent>();
				YamlFields::ReadEnum(node, "Kind", c.Kind);
				LNX_YAML_READ_FIELD(Closed)
				if (!node["Points"] || !node["Points"].IsSequence()) return;
				c.Points.clear();
				for (const auto& item : node["Points"]) {
					Math::SplinePoint p;
					YamlFields::Read(item, "Position", p.Position, kName);
					YamlFields::Read(item, "TangentIn", p.TangentIn, kName);
					YamlFields::Read(item, "TangentOut", p.TangentOut, kName);
					c.Points.push_back(p);
				}
			});
	}

	ComponentSerializer Route() {
		return ComponentSerializer::For<RouteComponent>("RouteComponent",
			[](YAML::Emitter& out, const RouteComponent& c) {
				LNX_ROUTE_FIELDS(LNX_YAML_WRITE_FIELD)
				YamlFields::WriteEnum(out, "Mode", c.Mode);
				out << YAML::Key << "Stops" << YAML::Value << YAML::BeginSeq;
				for (const auto& s : c.Stops) {
					out << YAML::BeginMap;
					out << YAML::Key << "At" << YAML::Value << s.At;
					out << YAML::Key << "Wait" << YAML::Value << s.Wait;
					out << YAML::Key << "Animation" << YAML::Value << s.Animation;
					out << YAML::Key << "Event" << YAML::Value << s.Event;
					out << YAML::Key << "Speed" << YAML::Value << s.Speed;
					out << YAML::EndMap;
				}
				out << YAML::EndSeq;
				// Only in a saved game: how far it got
				if (const auto& run = c.Run; run.Started) {
					const bool paused = run.Now == Lunex::Route::Status::Paused || run.Held;
					out << YAML::Key << "Run" << YAML::Value << YAML::Flow << YAML::BeginMap << YAML::Key << "Distance" << YAML::Value << run.Distance << YAML::Key << "Direction" << YAML::Value << run.Direction
						<< YAML::Key << "Left" << YAML::Value << run.Left << YAML::Key << "StopSpeed" << YAML::Value << run.StopSpeed << YAML::Key << "SpeedOverride" << YAML::Value << run.SpeedOverride
						<< YAML::Key << "Reached" << YAML::Value << run.Reached << YAML::Key << "Paused" << YAML::Value << paused << YAML::Key << "Finished" << YAML::Value << (run.Now == Lunex::Route::Status::Finished) << YAML::EndMap;
				}
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "RouteComponent";
				auto& c = entity.AddOrReplaceComponent<RouteComponent>();
				LNX_ROUTE_FIELDS(LNX_YAML_READ_FIELD)
				YamlFields::ReadEnum(node, "Mode", c.Mode);
				if (const auto saved = node["Run"]; saved && saved.IsMap()) {
					using Status = Lunex::Route::Status;
					auto& run = c.Saved.emplace();
					run.Started = true;
					YamlFields::Read(saved, "Distance", run.Distance, kName);
					YamlFields::Read(saved, "Direction", run.Direction, kName);
					YamlFields::Read(saved, "Left", run.Left, kName);
					YamlFields::Read(saved, "StopSpeed", run.StopSpeed, kName);
					YamlFields::Read(saved, "SpeedOverride", run.SpeedOverride, kName);
					YamlFields::Read(saved, "Reached", run.Reached, kName);
					run.Direction = run.Direction < 0 ? -1 : 1;
					bool paused = false, finished = false;
					YamlFields::Read(saved, "Paused", paused, kName);
					YamlFields::Read(saved, "Finished", finished, kName);
					run.Now = finished ? Status::Finished : paused ? Status::Paused : run.Left > 0.0f ? Status::Waiting : Status::Walking;
				}
				c.Stops.clear();
				if (!node["Stops"] || !node["Stops"].IsSequence()) return;
				for (const auto& item : node["Stops"]) {
					Lunex::Route::Stop s;
					YamlFields::Read(item, "At", s.At, kName);
					YamlFields::Read(item, "Wait", s.Wait, kName);
					YamlFields::Read(item, "Animation", s.Animation, kName);
					YamlFields::Read(item, "Event", s.Event, kName);
					YamlFields::Read(item, "Speed", s.Speed, kName);
					c.Stops.push_back(s);
				}
			});
	}

	ComponentSerializer Footsteps() {
		return ComponentSerializer::For<FootstepsComponent>("FootstepsComponent",
			[](YAML::Emitter& out, const FootstepsComponent& c) {
				LNX_FOOTSTEPS_FIELDS(LNX_YAML_WRITE_FIELD)
				YamlFields::WriteEnum(out, "From", c.From);
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "FootstepsComponent";
				auto& c = entity.AddOrReplaceComponent<FootstepsComponent>();
				LNX_FOOTSTEPS_FIELDS(LNX_YAML_READ_FIELD)
				YamlFields::ReadEnum(node, "From", c.From);
			});
	}

	ComponentSerializer Perception() {
		return ComponentSerializer::For<PerceptionComponent>("PerceptionComponent",
			[](YAML::Emitter& out, const PerceptionComponent& c) { LNX_PERCEPTION_FIELDS(LNX_YAML_WRITE_FIELD) },
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "PerceptionComponent";
				auto& c = entity.AddOrReplaceComponent<PerceptionComponent>();
				LNX_PERCEPTION_FIELDS(LNX_YAML_READ_FIELD)
			});
	}

	ComponentSerializer GameplayTags() {
		return ComponentSerializer::For<GameplayTagsComponent>("GameplayTagsComponent",
			[](YAML::Emitter& out, const GameplayTagsComponent& c) { LNX_YAML_WRITE_FIELD(Tags) },
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "GameplayTagsComponent";
				auto& c = entity.AddOrReplaceComponent<GameplayTagsComponent>();
				LNX_YAML_READ_FIELD(Tags)
			});
	}

	ComponentSerializer Interactable() {
		return ComponentSerializer::For<InteractableComponent>("InteractableComponent",
			[](YAML::Emitter& out, const InteractableComponent& c) { LNX_INTERACTABLE_FIELDS(LNX_YAML_WRITE_FIELD) },
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "InteractableComponent";
				auto& c = entity.AddOrReplaceComponent<InteractableComponent>();
				LNX_INTERACTABLE_FIELDS(LNX_YAML_READ_FIELD)
			});
	}

	ComponentSerializer Interactor() {
		return ComponentSerializer::For<InteractorComponent>("InteractorComponent",
			[](YAML::Emitter& out, const InteractorComponent& c) { LNX_INTERACTOR_FIELDS(LNX_YAML_WRITE_FIELD) },
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "InteractorComponent";
				auto& c = entity.AddOrReplaceComponent<InteractorComponent>();
				LNX_INTERACTOR_FIELDS(LNX_YAML_READ_FIELD)
			});
	}

	ComponentSerializer AudioSource() {
		return ComponentSerializer::For<AudioSourceComponent>("AudioSourceComponent",
			[](YAML::Emitter& out, const AudioSourceComponent& c) { LNX_AUDIO_SOURCE_FIELDS(LNX_YAML_WRITE_FIELD) },
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "AudioSourceComponent";
				auto& c = entity.AddOrReplaceComponent<AudioSourceComponent>();
				LNX_AUDIO_SOURCE_FIELDS(LNX_YAML_READ_FIELD)
			});
	}

	ComponentSerializer AudioListener() {
		return ComponentSerializer::For<AudioListenerComponent>("AudioListenerComponent",
			[](YAML::Emitter& out, const AudioListenerComponent& c) { LNX_AUDIO_LISTENER_FIELDS(LNX_YAML_WRITE_FIELD) },
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "AudioListenerComponent";
				auto& c = entity.AddOrReplaceComponent<AudioListenerComponent>();
				LNX_AUDIO_LISTENER_FIELDS(LNX_YAML_READ_FIELD)
			});
	}

	ComponentSerializer AudioReverbZone() {
		return ComponentSerializer::For<AudioReverbZoneComponent>("AudioReverbZoneComponent",
			[](YAML::Emitter& out, const AudioReverbZoneComponent& c) { LNX_AUDIO_ZONE_FIELDS(LNX_YAML_WRITE_FIELD) },
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "AudioReverbZoneComponent";
				auto& c = entity.AddOrReplaceComponent<AudioReverbZoneComponent>();
				LNX_AUDIO_ZONE_FIELDS(LNX_YAML_READ_FIELD)
			});
	}

	ComponentSerializer AudioParameter() {
		return ComponentSerializer::For<AudioParameterComponent>("AudioParameterComponent",
			[](YAML::Emitter& out, const AudioParameterComponent& c) {
				LNX_AUDIO_PARAMETER_FIELDS(LNX_YAML_WRITE_FIELD)
				out << YAML::Key << "From" << YAML::Value << static_cast<int>(c.From);
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "AudioParameterComponent";
				auto& c = entity.AddOrReplaceComponent<AudioParameterComponent>();
				LNX_AUDIO_PARAMETER_FIELDS(LNX_YAML_READ_FIELD)
				int from = 0;
				YamlFields::Read(node, "From", from, kName);
				c.From = static_cast<AudioParameterComponent::Source>(std::clamp(from, 0, 3));
			});
	}

	ComponentSerializer NetworkObject() {
		return ComponentSerializer::For<NetworkObjectComponent>("NetworkObjectComponent",
			[](YAML::Emitter& out, const NetworkObjectComponent& c) { LNX_NETWORK_OBJECT_FIELDS(LNX_YAML_WRITE_FIELD) },
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "NetworkObjectComponent";
				auto& c = entity.AddOrReplaceComponent<NetworkObjectComponent>();
				LNX_NETWORK_OBJECT_FIELDS(LNX_YAML_READ_FIELD)
			});
	}

	ComponentSerializer Music() {
		return ComponentSerializer::For<MusicComponent>("MusicComponent",
			[](YAML::Emitter& out, const MusicComponent& c) { LNX_MUSIC_FIELDS(LNX_YAML_WRITE_FIELD) },
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "MusicComponent";
				auto& c = entity.AddOrReplaceComponent<MusicComponent>();
				LNX_MUSIC_FIELDS(LNX_YAML_READ_FIELD)
			});
	}

}
