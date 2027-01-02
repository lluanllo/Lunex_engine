#include "stpch.h"
#include "ComponentSerializerEntries.h"
#include "HairYaml.h"
#include "YamlFields.h"

#include "Scene/Components.h"
#include "Terrain/HeightfieldCodec.h"
#include "Project/Project.h"

#include <filesystem>
#include <map>

namespace Lunex::ComponentSerializers::Entries {

	using YamlFields::Read;
	using YamlFields::ReadInto;

	ComponentSerializer Camera() {
		return ComponentSerializer::For<CameraComponent>("CameraComponent",
			[](YAML::Emitter& out, CameraComponent& c) {
				auto& camera = c.Camera;
				out << YAML::Key << "Camera" << YAML::Value << YAML::BeginMap;
				out << YAML::Key << "ProjectionType" << YAML::Value << static_cast<int>(camera.GetProjectionType());
				out << YAML::Key << "PerspectiveFOV" << YAML::Value << camera.GetPerspectiveVerticalFOV();
				out << YAML::Key << "PerspectiveNear" << YAML::Value << camera.GetPerspectiveNearClip();
				out << YAML::Key << "PerspectiveFar" << YAML::Value << camera.GetPerspectiveFarClip();
				out << YAML::Key << "OrthographicSize" << YAML::Value << camera.GetOrthographicSize();
				out << YAML::Key << "OrthographicNear" << YAML::Value << camera.GetOrthographicNearClip();
				out << YAML::Key << "OrthographicFar" << YAML::Value << camera.GetOrthographicFarClip();
				out << YAML::EndMap;
				out << YAML::Key << "Primary" << YAML::Value << c.Primary;
				out << YAML::Key << "FixedAspectRatio" << YAML::Value << c.FixedAspectRatio;
				out << YAML::Key << "DepthOfField" << YAML::Value << c.DepthOfField;
				out << YAML::Key << "FocusDistance" << YAML::Value << c.FocusDistance;
				out << YAML::Key << "FStop" << YAML::Value << c.FStop;
				out << YAML::Key << "ApertureBlades" << YAML::Value << c.ApertureBlades;
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "CameraComponent";
				auto& c = entity.AddComponent<CameraComponent>();
				if (auto camera = node["Camera"]) {
					auto& sc = c.Camera;
					ReadInto<int>(camera, "ProjectionType", [&](int v) { sc.SetProjectionType(static_cast<SceneCamera::ProjectionType>(v)); });
					ReadInto<float>(camera, "PerspectiveFOV", [&](float v) { sc.SetPerspectiveVerticalFOV(v); });
					ReadInto<float>(camera, "PerspectiveNear", [&](float v) { sc.SetPerspectiveNearClip(v); });
					ReadInto<float>(camera, "PerspectiveFar", [&](float v) { sc.SetPerspectiveFarClip(v); });
					ReadInto<float>(camera, "OrthographicSize", [&](float v) { sc.SetOrthographicSize(v); });
					ReadInto<float>(camera, "OrthographicNear", [&](float v) { sc.SetOrthographicNearClip(v); });
					ReadInto<float>(camera, "OrthographicFar", [&](float v) { sc.SetOrthographicFarClip(v); });
				}
				Read(node, "Primary", c.Primary, kName);
				Read(node, "FixedAspectRatio", c.FixedAspectRatio, kName);
				Read(node, "DepthOfField", c.DepthOfField, kName);
				Read(node, "FocusDistance", c.FocusDistance, kName);
				Read(node, "FStop", c.FStop, kName);
				Read(node, "ApertureBlades", c.ApertureBlades, kName);
			});
	}

	ComponentSerializer SpriteRenderer() {
		return ComponentSerializer::For<SpriteRendererComponent>("SpriteRendererComponent",
			[](YAML::Emitter& out, SpriteRendererComponent& c) {
				out << YAML::Key << "Color" << YAML::Value << c.Color;
				if (c.Texture) out << YAML::Key << "TexturePath" << YAML::Value << Project::StoredAssetPath(c.Texture->GetPath());
				out << YAML::Key << "TilingFactor" << YAML::Value << c.TilingFactor;
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "SpriteRendererComponent";
				auto& c = entity.AddComponent<SpriteRendererComponent>();
				Read(node, "Color", c.Color, kName);
				ReadInto<std::string>(node, "TexturePath", [&](const std::string& path) { c.Texture = Texture2D::Create(Project::ResolveAssetPath(path).string()); });
				Read(node, "TilingFactor", c.TilingFactor, kName);
			});
	}

	ComponentSerializer CircleRenderer() {
		return ComponentSerializer::For<CircleRendererComponent>("CircleRendererComponent",
			[](YAML::Emitter& out, CircleRendererComponent& c) {
				out << YAML::Key << "Color" << YAML::Value << c.Color;
				out << YAML::Key << "Thickness" << YAML::Value << c.Thickness;
				out << YAML::Key << "Fade" << YAML::Value << c.Fade;
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "CircleRendererComponent";
				auto& c = entity.AddComponent<CircleRendererComponent>();
				Read(node, "Color", c.Color, kName);
				Read(node, "Thickness", c.Thickness, kName);
				Read(node, "Fade", c.Fade, kName);
			});
	}

	ComponentSerializer Text() {
		return ComponentSerializer::For<TextComponent>("TextComponent",
			[](YAML::Emitter& out, TextComponent& c) {
				out << YAML::Key << "Text" << YAML::Value << c.Text;
				out << YAML::Key << "FontPath" << YAML::Value << Project::StoredAssetPath(c.FontPath);
				out << YAML::Key << "Color" << YAML::Value << c.Color;
				out << YAML::Key << "Size" << YAML::Value << c.Size;
				out << YAML::Key << "LineSpacing" << YAML::Value << c.LineSpacing;
				out << YAML::Key << "MaxWidth" << YAML::Value << c.MaxWidth;
				YamlFields::WriteEnum(out, "Align", c.Align);
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "TextComponent";
				auto& c = entity.AddComponent<TextComponent>();
				Read(node, "Text", c.Text, kName);
				Read(node, "FontPath", c.FontPath, kName);
				Read(node, "Color", c.Color, kName);
				Read(node, "Size", c.Size, kName);
				Read(node, "LineSpacing", c.LineSpacing, kName);
				Read(node, "MaxWidth", c.MaxWidth, kName);
				YamlFields::ReadEnum(node, "Align", c.Align);
			});
	}

	namespace {
		// Materials the model import produced (avoids importing them again); missing ones are
		// imported again from the model
		void ReadImportedMaterials(const YAML::Node& paths, MeshComponent& c) {
			c.ImportedMaterials.clear();
			bool allLoaded = true;
			for (auto pathNode : paths) {
				const std::filesystem::path path = Project::ResolveAssetPath(pathNode.as<std::string>());
				Ref<MaterialAsset> material = path.empty() ? nullptr : MaterialRegistry::Get().LoadCurrent(path);
				if (!material) allLoaded = false;
				c.ImportedMaterials.push_back(material);
			}
			if (!allLoaded && c.MeshModel && c.MeshModel->HasMaterialData()) {
				LNX_LOG_INFO("Some imported materials missing, re-importing from model");
				c.AutoImportMaterials();
			}
		}
	}

	ComponentSerializer Mesh() {
		return ComponentSerializer::For<MeshComponent>("MeshComponent",
			[](YAML::Emitter& out, MeshComponent& c) {
				out << YAML::Key << "Type" << YAML::Value << static_cast<int>(c.Type);
				out << YAML::Key << "Color" << YAML::Value << c.Color;
				if (!c.MaterialOutputDir.empty()) out << YAML::Key << "MaterialOutputDir" << YAML::Value << Project::StoredAssetPath(c.MaterialOutputDir);
				if (c.HasMeshAsset()) {
					out << YAML::Key << "MeshAssetID" << YAML::Value << static_cast<uint64_t>(c.MeshAssetID);
					out << YAML::Key << "MeshAssetPath" << YAML::Value << Project::StoredAssetPath(c.MeshAssetPath);
				}
				out << YAML::Key << "FilePath" << YAML::Value << Project::StoredAssetPath(c.FilePath);   // older files load the model directly
				if (!c.ImportedMaterials.empty()) {
					out << YAML::Key << "ImportedMaterialPaths" << YAML::Value << YAML::BeginSeq;
					for (const auto& material : c.ImportedMaterials)
						out << ((material && !material->GetPath().empty()) ? Project::StoredAssetPath(material->GetPath()) : std::string());
					out << YAML::EndSeq;
				}
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "MeshComponent";
				auto& c = entity.AddOrReplaceComponent<MeshComponent>();   // a cloth already added one
				YamlFields::ReadEnum(node, "Type", c.Type);
				Read(node, "Color", c.Color, kName);
				ReadInto<std::string>(node, "MaterialOutputDir", [&](const std::string& dir) { c.MaterialOutputDir = dir; });

				if (node["MeshAssetID"] && node["MeshAssetPath"]) {
					const uint64_t id = node["MeshAssetID"].as<uint64_t>();
					const std::string path = node["MeshAssetPath"].as<std::string>();
					if (!path.empty()) {
						const auto materials = node["ImportedMaterialPaths"];      // (they come with the scene, below)
						if (Ref<MeshAsset> mesh = MeshAsset::LoadShared(Project::ResolveAssetPath(path))) c.SetMeshAsset(mesh, !(materials && materials.IsSequence()));
						else {
							// Kept so it can be loaded later
							LNX_LOG_WARN("MeshAsset with UUID {0} at path '{1}' not found", id, path);
							c.MeshAssetID = UUID(id);
							c.MeshAssetPath = path;
						}
					}
				}
				else if (node["FilePath"]) {
					c.FilePath = node["FilePath"].as<std::string>();
					if (!c.FilePath.empty() && c.Type == ModelType::FromFile) c.LoadFromFile(c.FilePath);
				}

				if (auto paths = node["ImportedMaterialPaths"]; paths && paths.IsSequence()) ReadImportedMaterials(paths, c);
				if (c.Type != ModelType::FromFile) c.CreatePrimitive(c.Type);
			});
	}

	ComponentSerializer GeometryNodes() {
		return ComponentSerializer::For<GeometryNodesComponent>("GeometryNodesComponent",
			[](YAML::Emitter& out, GeometryNodesComponent& c) {
				out << YAML::Key << "Graph" << YAML::Value << Project::StoredAssetPath(c.GraphPath);
				if (!c.PlayParticles) out << YAML::Key << "PlayParticles" << YAML::Value << false;
				if (!c.Values.empty()) {
					out << YAML::Key << "Values" << YAML::Value << YAML::BeginMap;
					for (const auto& [name, value] : c.Values) out << YAML::Key << name << YAML::Value << value;
					out << YAML::EndMap;
				}
				if (!c.Texts.empty()) {
					out << YAML::Key << "Texts" << YAML::Value << YAML::BeginMap;
					for (const auto& [name, text] : c.Texts) out << YAML::Key << name << YAML::Value << text;
					out << YAML::EndMap;
				}
			},
			[](const YAML::Node& node, Entity entity) {
				auto& c = entity.AddOrReplaceComponent<GeometryNodesComponent>();
				Read(node, "Graph", c.GraphPath, "GeometryNodesComponent");
				c.PlayParticles = node["PlayParticles"].as<bool>(true);
				for (const auto& value : node["Values"]) c.Values[value.first.as<std::string>()] = value.second.as<glm::vec4>(glm::vec4(0.0f));
				for (const auto& text : node["Texts"]) c.Texts[text.first.as<std::string>()] = text.second.as<std::string>("");
			});
	}

	ComponentSerializer Nature() {
		return ComponentSerializer::For<NatureComponent>("NatureComponent",
			[](YAML::Emitter& out, NatureComponent& c) {
				out << YAML::Key << "Recipe" << YAML::Value << Project::StoredAssetPath(c.Recipe);
				if (c.Variation) out << YAML::Key << "Variation" << YAML::Value << c.Variation;
				if (c.Wind != 1.0f) out << YAML::Key << "Wind" << YAML::Value << c.Wind;
			},
			[](const YAML::Node& node, Entity entity) {
				auto& c = entity.AddOrReplaceComponent<NatureComponent>();
				Read(node, "Recipe", c.Recipe, "NatureComponent");
				c.Variation = node["Variation"].as<int>(0);
				c.Wind = node["Wind"].as<float>(1.0f);
			});
	}

	ComponentSerializer Hair() {
		return ComponentSerializer::For<HairComponent>("HairComponent",
			[](YAML::Emitter& out, HairComponent& component) {
				if (!component.Asset.empty()) {
					out << YAML::Key << "Asset" << YAML::Value << Project::StoredAssetPath(component.Asset);
					if (const Nature::HairPlacement& at = component.Placed; !(at == Nature::HairPlacement())) {
						out << YAML::Key << "Placed" << YAML::Value << YAML::BeginMap;
						out << YAML::Key << "Move" << YAML::Value << at.Move << YAML::Key << "Turn" << YAML::Value << at.Turn << YAML::Key << "Size" << YAML::Value << at.Size;
						out << YAML::EndMap;
					}
					// (the vertex groups are of this mesh, not of the file)
					const Nature::HairStyle& c = component.Style;
					if (!c.DensityGroup.empty()) out << YAML::Key << "DensityGroup" << YAML::Value << c.DensityGroup << YAML::Key << "DensityInvert" << YAML::Value << c.DensityInvert;
					if (!c.LengthGroup.empty()) out << YAML::Key << "LengthGroup" << YAML::Value << c.LengthGroup << YAML::Key << "LengthInvert" << YAML::Value << c.LengthInvert;
					if (const Nature::HairPhysics& p = component.Physics; !p.HoldGroup.empty())
						out << YAML::Key << "Physics" << YAML::Value << YAML::BeginMap << YAML::Key << "HoldGroup" << YAML::Value << p.HoldGroup << YAML::Key << "HoldInvert" << YAML::Value << p.HoldInvert << YAML::EndMap;
				}
				else {
					HairYaml::WriteStyle(out, component.Style);
					if (!component.Material.empty()) out << YAML::Key << "Material" << YAML::Value << Project::StoredAssetPath(component.Material);
					if (component.Physics != Nature::HairPhysics()) {
						out << YAML::Key << "Physics" << YAML::Value;
						HairYaml::WritePhysics(out, component.Physics);
					}
				}
				if (component.Wind != 1.0f) out << YAML::Key << "Wind" << YAML::Value << component.Wind;
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "HairComponent";
				auto& component = entity.AddOrReplaceComponent<HairComponent>();
				YamlFields::Read(node, "Asset", component.Asset, kName);
				if (const YAML::Node placed = node["Placed"]; placed && placed.IsMap()) {
					YamlFields::Read(placed, "Move", component.Placed.Move, kName);
					YamlFields::Read(placed, "Turn", component.Placed.Turn, kName);
					YamlFields::Read(placed, "Size", component.Placed.Size, kName);
				}
				HairYaml::ReadStyle(node, component.Style, kName);
				YamlFields::Read(node, "Material", component.Material, kName);
				YamlFields::Read(node, "Wind", component.Wind, kName);
				HairYaml::ReadPhysics(node["Physics"], component.Physics, kName);
			});
	}

	ComponentSerializer Terrain() {
		namespace Codec = ::Lunex::Terrain::HeightfieldCodec;
		return ComponentSerializer::For<TerrainComponent>("TerrainComponent",
			[](YAML::Emitter& out, TerrainComponent& c) {
				out << YAML::Key << "Resolution" << YAML::Value << c.Heights.GetResolution();
				out << YAML::Key << "Size" << YAML::Value << c.Heights.GetSize();
				out << YAML::Key << "Heights" << YAML::Value << Codec::Encode(c.Heights.GetHeights());
				if (c.Craters > 0.0f) out << YAML::Key << "Craters" << YAML::Value << c.Craters;
				if (!c.Mask.IsEmpty()) out << YAML::Key << "Mask" << YAML::Value << Codec::Encode(c.Mask.Values());
				if (c.Layers.List.empty()) return;
				out << YAML::Key << "ActiveLayer" << YAML::Value << c.Layers.Active;
				out << YAML::Key << "Layers" << YAML::Value << YAML::BeginSeq;
				for (const ::Lunex::Terrain::SculptLayer& layer : c.Layers.List) {
					out << YAML::BeginMap;
					out << YAML::Key << "Name" << YAML::Value << layer.Name;
					out << YAML::Key << "Visible" << YAML::Value << layer.Visible;
					out << YAML::Key << "Locked" << YAML::Value << layer.Locked;
					out << YAML::Key << "Strength" << YAML::Value << layer.Strength;
					out << YAML::Key << "Offsets" << YAML::Value << Codec::Encode(layer.Offsets);
					out << YAML::EndMap;
				}
				out << YAML::EndSeq;
			},
			[](const YAML::Node& node, Entity entity) {
				auto& c = entity.AddOrReplaceComponent<TerrainComponent>();
				const uint32_t resolution = ::Lunex::Terrain::Heightfield::ClampResolution(node["Resolution"].as<uint32_t>(257));
				const float size = node["Size"].as<float>(100.0f);
				std::vector<float> heights;
				const std::string text = node["Heights"].as<std::string>("");
				if (!text.empty() && !Codec::Decode(text, static_cast<size_t>(resolution) * resolution, heights)) {
					LNX_LOG_WARN("TerrainComponent: the heights could not be read, the terrain starts flat");
					heights.clear();
				}
				c.Heights.Assign(resolution, size, std::move(heights));
				c.Craters = node["Craters"].as<float>(0.0f);
				const size_t count = static_cast<size_t>(resolution) * resolution;
				std::vector<float> values;
				if (const YAML::Node mask = node["Mask"]; mask && Codec::Decode(mask.as<std::string>(""), count, values)) c.Mask.Assign(c.Heights, std::move(values));
				for (const YAML::Node& entry : node["Layers"]) {
					::Lunex::Terrain::SculptLayer layer;
					layer.Name = entry["Name"].as<std::string>("Layer");
					layer.Visible = entry["Visible"].as<bool>(true);
					layer.Locked = entry["Locked"].as<bool>(false);
					layer.Strength = entry["Strength"].as<float>(1.0f);
					if (!Codec::Decode(entry["Offsets"].as<std::string>(""), count, layer.Offsets)) {
						LNX_LOG_WARN("TerrainComponent: the layer {0} could not be read, what it did stays in the ground", layer.Name);
						continue;
					}
					c.Layers.List.push_back(std::move(layer));
				}
				const int active = node["ActiveLayer"].as<int>(-1);
				c.Layers.Active = active < static_cast<int>(c.Layers.List.size()) ? active : -1;
			});
	}

	ComponentSerializer Volume() {
		return ComponentSerializer::For<VolumeComponent>("VolumeComponent",
			[](YAML::Emitter& out, VolumeComponent& c) {
				LNX_VOLUME_FIELDS(LNX_YAML_WRITE_FIELD)
				YamlFields::WriteEnum(out, "Shape", c.Shape);
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "VolumeComponent";
				auto& c = entity.AddOrReplaceComponent<VolumeComponent>();
				LNX_VOLUME_FIELDS(LNX_YAML_READ_FIELD)
				YamlFields::ReadEnum(node, "Shape", c.Shape);
			});
	}

	ComponentSerializer Decal() {
		return ComponentSerializer::For<DecalComponent>("DecalComponent",
			[](YAML::Emitter& out, const DecalComponent& c) {
				YamlFields::WriteEnum(out, "On", c.On);
				LNX_DECAL_FIELDS(LNX_YAML_WRITE_FIELD)
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "DecalComponent";
				auto& c = entity.AddOrReplaceComponent<DecalComponent>();
				YamlFields::ReadEnum(node, "On", c.On);
				LNX_DECAL_FIELDS(LNX_YAML_READ_FIELD)
			});
	}

	ComponentSerializer GasDomain() {
		return ComponentSerializer::For<GasDomainComponent>("GasDomainComponent",
			[](YAML::Emitter& out, GasDomainComponent& c) {
				LNX_GAS_DOMAIN_FIELDS(LNX_YAML_WRITE_FIELD)
				if (c.Asset.empty()) return;
				out << YAML::Key << "Asset" << YAML::Value << Project::StoredAssetPath(c.Asset);
				if (!c.Feeds) out << YAML::Key << "Feeds" << YAML::Value << false;
				if (c.Sound != 1.0f) out << YAML::Key << "Sound" << YAML::Value << c.Sound;
				if (c.Values.empty()) return;
				out << YAML::Key << "Values" << YAML::Value << YAML::BeginMap;
				for (const auto& [name, value] : c.Values) out << YAML::Key << name << YAML::Value << value;
				out << YAML::EndMap;
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "GasDomainComponent";
				auto& c = entity.AddOrReplaceComponent<GasDomainComponent>();
				LNX_GAS_DOMAIN_FIELDS(LNX_YAML_READ_FIELD)
				if (!node["Asset"]) return;
				Read(node, "Asset", c.Asset, kName);
				c.Feeds = node["Feeds"].as<bool>(true);
				c.Sound = node["Sound"].as<float>(1.0f);
				for (const auto& value : node["Values"]) c.Values[value.first.as<std::string>()] = value.second.as<glm::vec4>(glm::vec4(0.0f));
			});
	}

	ComponentSerializer GasSource() {
		return ComponentSerializer::For<GasSourceComponent>("GasSourceComponent",
			[](YAML::Emitter& out, GasSourceComponent& c) {
				LNX_GAS_SOURCE_FIELDS(LNX_YAML_WRITE_FIELD)
				YamlFields::WriteEnum(out, "Shape", c.Shape);
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "GasSourceComponent";
				auto& c = entity.AddOrReplaceComponent<GasSourceComponent>();
				c.Sound = 0.0f;   // (scenes from before it had one sound as they did)
				LNX_GAS_SOURCE_FIELDS(LNX_YAML_READ_FIELD)
				YamlFields::ReadEnum(node, "Shape", c.Shape);
			});
	}

	ComponentSerializer Material() {
		return ComponentSerializer::For<MaterialComponent>("MaterialComponent",
			[](YAML::Emitter& out, MaterialComponent& c) {
				out << YAML::Key << "MaterialAssetID" << YAML::Value << static_cast<uint64_t>(c.GetAssetID());
				out << YAML::Key << "MaterialAssetPath" << YAML::Value << Project::StoredAssetPath(c.GetAssetPath());
				out << YAML::Key << "HasLocalOverrides" << YAML::Value << c.HasLocalOverrides();
				// Only the overridden values: the file stays small
				if (!c.HasLocalOverrides()) return;
				const MaterialInstance::Values& own = c.Instance->GetOverrides();
				const auto write = [&out](const char* key, const auto& value) { if (value) out << YAML::Key << key << YAML::Value << *value; };
				write("Color", own.Albedo);
				write("Metallic", own.Metallic);
				write("Roughness", own.Roughness);
				write("Specular", own.Specular);
				write("EmissionColor", own.EmissionColor);
				write("EmissionIntensity", own.EmissionIntensity);
				write("NormalIntensity", own.NormalIntensity);
				write("MetallicMultiplier", own.MetallicMultiplier);
				write("RoughnessMultiplier", own.RoughnessMultiplier);
				write("SpecularMultiplier", own.SpecularMultiplier);
				write("AOMultiplier", own.AOMultiplier);
				if (own.Parameters.empty()) return;
				// In order: the same scene gives the same file
				out << YAML::Key << "Parameters" << YAML::Value << YAML::BeginMap;
				for (const auto& [name, value] : std::map<std::string, glm::vec4>(own.Parameters.begin(), own.Parameters.end()))
					out << YAML::Key << name << YAML::Value << value;
				out << YAML::EndMap;
			},
			[](const YAML::Node& node, Entity entity) {
				// The mesh component already created it
				auto& c = entity.HasComponent<MaterialComponent>() ? entity.GetComponent<MaterialComponent>() : entity.AddComponent<MaterialComponent>();

				if (node["MaterialAssetID"]) {
					const UUID id(node["MaterialAssetID"].as<uint64_t>());
					auto& registry = MaterialRegistry::Get();
					Ref<MaterialAsset> material = registry.GetMaterial(id);
					if (!material && node["MaterialAssetPath"]) {
						const std::string path = node["MaterialAssetPath"].as<std::string>();
						if (!path.empty() && !std::filesystem::exists(Project::ResolveAssetPath(path))) {
							// Kept, so saving the scene does not lose it
							LNX_LOG_WARN("Material '{0}' not found, using the default one", path);
							c.MaterialAssetID = id;
							c.MaterialAssetPath = path;
						}
						else if (!path.empty()) material = registry.LoadMaterial(path);
					}
					if (material) c.SetMaterialAsset(material);
					else if (c.MaterialAssetID != id) LNX_LOG_WARN("MaterialAsset with UUID {0} not found, using default material", static_cast<uint64_t>(id));
				}

				// Local overrides; files older than material assets (no MaterialAssetID) stored their values the same way
				const bool overrides = (node["HasLocalOverrides"] && node["HasLocalOverrides"].as<bool>()) ||
					(!node["MaterialAssetID"] && node["Color"]);
				if (!overrides) return;
				ReadInto<glm::vec4>(node, "Color", [&](const glm::vec4& v) { c.SetAlbedo(v, true); });
				ReadInto<float>(node, "Metallic", [&](float v) { c.SetMetallic(v, true); });
				ReadInto<float>(node, "Roughness", [&](float v) { c.SetRoughness(v, true); });
				ReadInto<float>(node, "Specular", [&](float v) { c.SetSpecular(v, true); });
				ReadInto<glm::vec3>(node, "EmissionColor", [&](const glm::vec3& v) { c.SetEmissionColor(v, true); });
				ReadInto<float>(node, "EmissionIntensity", [&](float v) { c.SetEmissionIntensity(v, true); });
				if (!c.Instance) return;
				MaterialInstance& own = *c.Instance;
				ReadInto<float>(node, "NormalIntensity", [&](float v) { own.SetNormalIntensity(v, true); });
				ReadInto<float>(node, "MetallicMultiplier", [&](float v) { own.SetMetallicMultiplier(v, true); });
				ReadInto<float>(node, "RoughnessMultiplier", [&](float v) { own.SetRoughnessMultiplier(v, true); });
				ReadInto<float>(node, "SpecularMultiplier", [&](float v) { own.SetSpecularMultiplier(v, true); });
				ReadInto<float>(node, "AOMultiplier", [&](float v) { own.SetAOMultiplier(v, true); });
				if (const YAML::Node parameters = node["Parameters"]; parameters && parameters.IsMap())
					for (const auto& value : parameters) own.SetGraphParameter(value.first.as<std::string>(), value.second.as<glm::vec4>());
			});
	}

	ComponentSerializer Light() {
		return ComponentSerializer::For<LightComponent>("LightComponent",
			[](YAML::Emitter& out, LightComponent& c) {
				out << YAML::Key << "Type" << YAML::Value << static_cast<int>(c.GetType());
				out << YAML::Key << "Color" << YAML::Value << c.GetColor();
				out << YAML::Key << "Intensity" << YAML::Value << c.GetIntensity();
				out << YAML::Key << "Range" << YAML::Value << c.GetRange();
				out << YAML::Key << "Attenuation" << YAML::Value << c.GetAttenuation();
				out << YAML::Key << "InnerConeAngle" << YAML::Value << c.GetInnerConeAngle();
				out << YAML::Key << "OuterConeAngle" << YAML::Value << c.GetOuterConeAngle();
				out << YAML::Key << "CastShadows" << YAML::Value << c.GetCastShadows();
				// Sun and sky (directional lights)
				out << YAML::Key << "IsSunLight" << YAML::Value << c.IsSunLight();
				out << YAML::Key << "LinkToSkyboxRotation" << YAML::Value << c.GetLinkToSkyboxRotation();
				out << YAML::Key << "SkyboxIntensityMultiplier" << YAML::Value << c.GetSkyboxIntensityMultiplier();
				out << YAML::Key << "AffectAtmosphere" << YAML::Value << c.GetAffectAtmosphere();
				out << YAML::Key << "AtmosphericDensity" << YAML::Value << c.GetAtmosphericDensity();
				out << YAML::Key << "RenderSunDisk" << YAML::Value << c.GetRenderSunDisk();
				out << YAML::Key << "SunDiskSize" << YAML::Value << c.GetSunDiskSize();
				out << YAML::Key << "SunDiskIntensity" << YAML::Value << c.GetSunDiskIntensity();
				out << YAML::Key << "ContributeToAmbient" << YAML::Value << c.GetContributeToAmbient();
				out << YAML::Key << "AmbientContribution" << YAML::Value << c.GetAmbientContribution();
				out << YAML::Key << "GroundColor" << YAML::Value << c.GetGroundColor();
				out << YAML::Key << "UseTimeOfDay" << YAML::Value << c.GetUseTimeOfDay();
				out << YAML::Key << "TimeOfDay" << YAML::Value << c.GetTimeOfDay();
				out << YAML::Key << "TimeOfDaySpeed" << YAML::Value << c.GetTimeOfDaySpeed();
			},
			[](const YAML::Node& node, Entity entity) {
				auto& c = entity.AddComponent<LightComponent>();
				ReadInto<int>(node, "Type", [&](int v) { c.SetType(static_cast<LightType>(v)); });
				ReadInto<glm::vec3>(node, "Color", [&](const glm::vec3& v) { c.SetColor(v); });
				ReadInto<float>(node, "Intensity", [&](float v) { c.SetIntensity(v); });
				ReadInto<float>(node, "Range", [&](float v) { c.SetRange(v); });
				ReadInto<glm::vec3>(node, "Attenuation", [&](const glm::vec3& v) { c.SetAttenuation(v); });
				ReadInto<float>(node, "InnerConeAngle", [&](float v) { c.SetInnerConeAngle(v); });
				ReadInto<float>(node, "OuterConeAngle", [&](float v) { c.SetOuterConeAngle(v); });
				ReadInto<bool>(node, "CastShadows", [&](bool v) { c.SetCastShadows(v); });
				ReadInto<bool>(node, "IsSunLight", [&](bool v) { c.SetIsSunLight(v); });
				ReadInto<bool>(node, "LinkToSkyboxRotation", [&](bool v) { c.SetLinkToSkyboxRotation(v); });
				ReadInto<float>(node, "SkyboxIntensityMultiplier", [&](float v) { c.SetSkyboxIntensityMultiplier(v); });
				ReadInto<bool>(node, "AffectAtmosphere", [&](bool v) { c.SetAffectAtmosphere(v); });
				ReadInto<float>(node, "AtmosphericDensity", [&](float v) { c.SetAtmosphericDensity(v); });
				ReadInto<bool>(node, "RenderSunDisk", [&](bool v) { c.SetRenderSunDisk(v); });
				ReadInto<float>(node, "SunDiskSize", [&](float v) { c.SetSunDiskSize(v); });
				ReadInto<float>(node, "SunDiskIntensity", [&](float v) { c.SetSunDiskIntensity(v); });
				ReadInto<bool>(node, "ContributeToAmbient", [&](bool v) { c.SetContributeToAmbient(v); });
				ReadInto<float>(node, "AmbientContribution", [&](float v) { c.SetAmbientContribution(v); });
				ReadInto<glm::vec3>(node, "GroundColor", [&](const glm::vec3& v) { c.SetGroundColor(v); });
				ReadInto<bool>(node, "UseTimeOfDay", [&](bool v) { c.SetUseTimeOfDay(v); });
				ReadInto<float>(node, "TimeOfDay", [&](float v) { c.SetTimeOfDay(v); });
				ReadInto<float>(node, "TimeOfDaySpeed", [&](float v) { c.SetTimeOfDaySpeed(v); });
			});
	}

	ComponentSerializer Texture() {
		return ComponentSerializer::For<TextureComponent>("TextureComponent",
			[](YAML::Emitter& out, TextureComponent& c) {
				out << YAML::Key << "AlbedoPath" << YAML::Value << Project::StoredAssetPath(c.AlbedoPath);
				out << YAML::Key << "NormalPath" << YAML::Value << Project::StoredAssetPath(c.NormalPath);
				out << YAML::Key << "MetallicPath" << YAML::Value << Project::StoredAssetPath(c.MetallicPath);
				out << YAML::Key << "RoughnessPath" << YAML::Value << Project::StoredAssetPath(c.RoughnessPath);
				out << YAML::Key << "SpecularPath" << YAML::Value << Project::StoredAssetPath(c.SpecularPath);
				out << YAML::Key << "EmissionPath" << YAML::Value << Project::StoredAssetPath(c.EmissionPath);
				out << YAML::Key << "AOPath" << YAML::Value << Project::StoredAssetPath(c.AOPath);
				out << YAML::Key << "MetallicMultiplier" << YAML::Value << c.MetallicMultiplier;
				out << YAML::Key << "RoughnessMultiplier" << YAML::Value << c.RoughnessMultiplier;
				out << YAML::Key << "SpecularMultiplier" << YAML::Value << c.SpecularMultiplier;
				out << YAML::Key << "AOMultiplier" << YAML::Value << c.AOMultiplier;
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "TextureComponent";
				auto& c = entity.AddComponent<TextureComponent>();
				auto load = [&](const char* key, void (TextureComponent::*loader)(const std::string&)) {
					ReadInto<std::string>(node, key, [&](const std::string& path) { if (!path.empty()) (c.*loader)(path); });
				};
				load("AlbedoPath", &TextureComponent::LoadAlbedo);
				load("NormalPath", &TextureComponent::LoadNormal);
				load("MetallicPath", &TextureComponent::LoadMetallic);
				load("RoughnessPath", &TextureComponent::LoadRoughness);
				load("SpecularPath", &TextureComponent::LoadSpecular);
				load("EmissionPath", &TextureComponent::LoadEmission);
				load("AOPath", &TextureComponent::LoadAO);
				Read(node, "MetallicMultiplier", c.MetallicMultiplier, kName);
				Read(node, "RoughnessMultiplier", c.RoughnessMultiplier, kName);
				Read(node, "SpecularMultiplier", c.SpecularMultiplier, kName);
				Read(node, "AOMultiplier", c.AOMultiplier, kName);
			});
	}

	// Skybox / HDRI / image based lighting of the entity
	// A shader of the user: only the values that are not those of its file
	static void WriteShaderUse(YAML::Emitter& out, const ShaderUse& use) {
		out << YAML::BeginMap;
		out << YAML::Key << "Shader" << YAML::Value << use.Shader;
		out << YAML::Key << "Enabled" << YAML::Value << use.Enabled;
		if (!use.Values.empty()) {
			out << YAML::Key << "Values" << YAML::Value << YAML::BeginMap;
			for (const auto& [name, value] : use.Values) out << YAML::Key << name << YAML::Value << value;
			out << YAML::EndMap;
		}
		if (!use.Textures.empty()) {
			out << YAML::Key << "Textures" << YAML::Value << YAML::BeginMap;
			for (const auto& [name, path] : use.Textures) out << YAML::Key << name << YAML::Value << path;
			out << YAML::EndMap;
		}
		out << YAML::EndMap;
	}
	static ShaderUse ReadShaderUse(const YAML::Node& node) {
		constexpr const char* kName = "RenderStyleComponent";
		ShaderUse use;
		if (!node || !node.IsMap()) return use;
		Read(node, "Shader", use.Shader, kName);
		Read(node, "Enabled", use.Enabled, kName);
		if (const auto values = node["Values"]; values && values.IsMap())
			for (const auto& v : values) Read(values, v.first.as<std::string>().c_str(), use.Values[v.first.as<std::string>()], kName);
		if (const auto textures = node["Textures"]; textures && textures.IsMap())
			for (const auto& t : textures) use.Textures[t.first.as<std::string>()] = t.second.as<std::string>("");
		return use;
	}

	ComponentSerializer PostProcessZone() {
		return ComponentSerializer::For<PostProcessZoneComponent>("PostProcessZoneComponent",
			[](YAML::Emitter& out, const PostProcessZoneComponent& c) {
				YamlFields::WriteEnum(out, "Area", c.Area);
				LNX_POST_ZONE_FIELDS(LNX_YAML_WRITE_FIELD)
				out << YAML::Key << "Values" << YAML::Value << YAML::BeginMap;
				for (const PostProcessOverride& v : c.Values) out << YAML::Key << v.Name << YAML::Value << v.Value;
				out << YAML::EndMap;
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "PostProcessZoneComponent";
				auto& c = entity.AddOrReplaceComponent<PostProcessZoneComponent>();
				YamlFields::ReadEnum(node, "Area", c.Area);
				LNX_POST_ZONE_FIELDS(LNX_YAML_READ_FIELD)
				if (const YAML::Node values = node["Values"]; values && values.IsMap())
					for (const auto& value : values) {
						PostProcessOverride own{ value.first.as<std::string>() };
						YamlFields::Read(values, own.Name.c_str(), own.Value, kName);
						c.Values.push_back(std::move(own));   // (one this version does not know is kept)
					}
			});
	}

	ComponentSerializer RenderStyle() {
		return ComponentSerializer::For<RenderStyleComponent>("RenderStyleComponent",
			[](YAML::Emitter& out, const RenderStyleComponent& c) {
				out << YAML::Key << "Enabled" << YAML::Value << c.Enabled;
				out << YAML::Key << "Lighting" << YAML::Value;
				WriteShaderUse(out, c.Lighting);
				out << YAML::Key << "Effects" << YAML::Value << YAML::BeginSeq;
				for (const ShaderUse& use : c.Effects) WriteShaderUse(out, use);
				out << YAML::EndSeq;
			},
			[](const YAML::Node& node, Entity entity) {
				auto& c = entity.AddOrReplaceComponent<RenderStyleComponent>();
				Read(node, "Enabled", c.Enabled, "RenderStyleComponent");
				c.Lighting = ReadShaderUse(node["Lighting"]);
				if (const auto effects = node["Effects"]; effects && effects.IsSequence())
					for (const auto& use : effects) c.Effects.push_back(ReadShaderUse(use));
			});
	}

	ComponentSerializer Environment() {
		return ComponentSerializer::For<EnvironmentComponent>("EnvironmentComponent",
			[](YAML::Emitter& out, EnvironmentComponent& c) {
				out << YAML::Key << "HDRIPath" << YAML::Value << c.HDRIPath;
				out << YAML::Key << "IsActive" << YAML::Value << c.IsActive;
				out << YAML::Key << "RenderSkybox" << YAML::Value << c.RenderSkybox;
				out << YAML::Key << "UseForLighting" << YAML::Value << c.UseForLighting;
				out << YAML::Key << "CubemapResolution" << YAML::Value << c.CubemapResolution;
				out << YAML::Key << "Intensity" << YAML::Value << c.GetIntensity();
				out << YAML::Key << "Rotation" << YAML::Value << c.GetRotation();
				out << YAML::Key << "Tint" << YAML::Value << c.GetTint();
				out << YAML::Key << "Blur" << YAML::Value << c.GetBlur();
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "EnvironmentComponent";
				auto& c = entity.AddComponent<EnvironmentComponent>();
				// Settings first: the resolution applies to the HDRI loaded next
				Read(node, "CubemapResolution", c.CubemapResolution, kName);
				Read(node, "IsActive", c.IsActive, kName);
				Read(node, "RenderSkybox", c.RenderSkybox, kName);
				Read(node, "UseForLighting", c.UseForLighting, kName);
				ReadInto<std::string>(node, "HDRIPath", [&](const std::string& path) { if (!path.empty()) c.LoadHDRI(path); });
				ReadInto<float>(node, "Intensity", [&](float v) { c.SetIntensity(v); });
				ReadInto<float>(node, "Rotation", [&](float v) { c.SetRotation(v); });
				ReadInto<glm::vec3>(node, "Tint", [&](const glm::vec3& v) { c.SetTint(v); });
				ReadInto<float>(node, "Blur", [&](float v) { c.SetBlur(v); });
			});
	}

	ComponentSerializer ParticleSystem() {
		return ComponentSerializer::For<ParticleSystemComponent>("ParticleSystemComponent",
			[](YAML::Emitter& out, ParticleSystemComponent& c) {
				LNX_PARTICLE_FIELDS(LNX_YAML_WRITE_FIELD)
				YamlFields::WriteEnum(out, "Shape", c.Shape);
				YamlFields::WriteEnum(out, "Mode", c.Mode);
				YamlFields::WriteEnum(out, "Simulation", c.Simulation);
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "ParticleSystemComponent";
				auto& c = entity.AddComponent<ParticleSystemComponent>();
				LNX_PARTICLE_FIELDS(LNX_YAML_READ_FIELD)
				YamlFields::ReadEnum(node, "Shape", c.Shape);
				YamlFields::ReadEnum(node, "Mode", c.Mode);
				YamlFields::ReadEnum(node, "Simulation", c.Simulation);
			});
	}

}
