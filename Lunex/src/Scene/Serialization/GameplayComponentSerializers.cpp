#include "stpch.h"
#include "ComponentSerializerEntries.h"
#include "YamlFields.h"

#include "Scene/Components.h"
#include "Animation/Serialization/AnimYaml.h"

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
				if (!c.AnimationAssets.empty()) {
					out << YAML::Key << "AnimationAssets" << YAML::Value << YAML::BeginSeq;
					for (const auto& asset : c.AnimationAssets) out << asset;
					out << YAML::EndSeq;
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
				auto& c = entity.AddComponent<AnimatorComponent>();
				Read(node, "ClipIndex", c.ClipIndex, kName);
				Read(node, "Speed", c.Speed, kName);
				Read(node, "Loop", c.Loop, kName);
				Read(node, "PlayOnStart", c.PlayOnStart, kName);
				Read(node, "PreviewInEditor", c.PreviewInEditor, kName);
				Read(node, "BlendDuration", c.BlendDuration, kName);
				if (auto assets = node["AnimationAssets"]; assets && assets.IsSequence())
					for (auto asset : assets) c.AnimationAssets.push_back(asset.as<std::string>());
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

	ComponentSerializer Rig() {
		return ComponentSerializer::For<RigComponent>("RigComponent",
			[](YAML::Emitter& out, const RigComponent& c) {
				out << YAML::Key << "Enabled" << YAML::Value << c.Enabled;
				out << YAML::Key << "FrameRate" << YAML::Value << c.FrameRate;
				if (!c.Bones.empty()) {
					out << YAML::Key << "Bones" << YAML::Value << YAML::BeginSeq;
					for (const auto& b : c.Bones) {
						out << YAML::BeginMap;
						out << YAML::Key << "Bone" << YAML::Value << b.Bone;
						out << YAML::Key << "RotationMode" << YAML::Value << static_cast<int>(b.Mode);
						out << YAML::Key << "IK" << YAML::Value; Anim::Yaml::Write(out, b.IK);
						if (!b.Constraints.empty()) {
							out << YAML::Key << "Constraints" << YAML::Value << YAML::BeginSeq;
							for (const auto& con : b.Constraints) Anim::Yaml::Write(out, con);
							out << YAML::EndSeq;
						}
						out << YAML::EndMap;
					}
					out << YAML::EndSeq;
				}
				if (!c.Drivers.empty()) {
					out << YAML::Key << "Drivers" << YAML::Value << YAML::BeginSeq;
					for (const auto& d : c.Drivers) Anim::Yaml::Write(out, d);
					out << YAML::EndSeq;
				}
				if (!c.Properties.empty()) {
					out << YAML::Key << "Properties" << YAML::Value << YAML::BeginSeq;
					for (const auto& p : c.Properties)
						out << YAML::Flow << YAML::BeginMap << YAML::Key << "Bone" << YAML::Value << p.Bone << YAML::Key << "Name" << YAML::Value << p.Name
							<< YAML::Key << "Value" << YAML::Value << p.Value << YAML::Key << "Min" << YAML::Value << p.Min << YAML::Key << "Max" << YAML::Value << p.Max << YAML::EndMap;
					out << YAML::EndSeq;
				}
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "RigComponent";
				auto& c = entity.AddOrReplaceComponent<RigComponent>();
				Read(node, "Enabled", c.Enabled, kName);
				Read(node, "FrameRate", c.FrameRate, kName);
				if (auto bones = node["Bones"]; bones && bones.IsSequence()) {
					for (auto bn : bones) {
						RigComponent::BoneSetup b;
						b.Bone = bn["Bone"].as<std::string>("");
						b.Mode = static_cast<Anim::RotationMode>(bn["RotationMode"].as<int>(0));
						if (auto ik = bn["IK"]) Anim::Yaml::Read(ik, b.IK);
						if (auto cons = bn["Constraints"]; cons && cons.IsSequence())
							for (auto cn : cons) { Anim::Constraint con; Anim::Yaml::Read(cn, con); b.Constraints.push_back(std::move(con)); }
						c.Bones.push_back(std::move(b));
					}
				}
				if (auto drivers = node["Drivers"]; drivers && drivers.IsSequence())
					for (auto dn : drivers) { Anim::DrivenProperty d; Anim::Yaml::Read(dn, d); c.Drivers.push_back(std::move(d)); }
				if (auto props = node["Properties"]; props && props.IsSequence())
					for (auto pn : props)
						c.Properties.push_back({ pn["Bone"].as<std::string>(""), pn["Name"].as<std::string>(""), pn["Value"].as<float>(0.0f), pn["Min"].as<float>(0.0f), pn["Max"].as<float>(1.0f) });
				c.Revision++;
			});
	}

	ComponentSerializer UIElement() {
		return ComponentSerializer::For<UIElementComponent>("UIElementComponent",
			[](YAML::Emitter& out, const UIElementComponent& c) {
				LNX_UI_FIELDS(LNX_YAML_WRITE_FIELD)
				YamlFields::WriteEnum(out, "Type", c.Type);
				YamlFields::WriteEnum(out, "Anchor", c.Anchor);
				YamlFields::WriteEnum(out, "Action", c.Action);
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "UIElementComponent";
				auto& c = entity.AddOrReplaceComponent<UIElementComponent>();
				LNX_UI_FIELDS(LNX_YAML_READ_FIELD)
				YamlFields::ReadEnum(node, "Type", c.Type);
				YamlFields::ReadEnum(node, "Anchor", c.Anchor);
				YamlFields::ReadEnum(node, "Action", c.Action);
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

}
