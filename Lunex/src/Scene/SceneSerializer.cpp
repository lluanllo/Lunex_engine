#include "stpch.h"
#include "SceneSerializer.h"

#include "Entity.h"
#include "Components.h"
#include "Core/JobSystem/JobSystem.h"
#include "Renderer/SkyboxRenderer.h"  // For global skybox serialization
#include "Renderer/Shadows/ShadowSystem.h"  // For global shadow serialization

#include <fstream>
#include <sstream>
#include <unordered_map>
#include <yaml-cpp/yaml.h>

namespace YAML {
	template<>
	struct convert<glm::vec2> {
		static Node encode(const glm::vec2& rhs) {
			Node node;
			node.push_back(rhs.x);
			node.push_back(rhs.y);
			node.SetStyle(EmitterStyle::Flow);
			return node;
		}
		
		static bool decode(const Node& node, glm::vec2& rhs) {
			if (!node.IsSequence() || node.size() != 2)
				return false;
			
			rhs.x = node[0].as<float>();
			rhs.y = node[1].as<float>();
			return true;
		}
	};
	
	template<>
	struct convert<glm::vec3> {
		static Node encode(const glm::vec3& rhs) {
			Node node;
			node.push_back(rhs.x);
			node.push_back(rhs.y);
			node.push_back(rhs.z);
			node.SetStyle(EmitterStyle::Flow);
			return node;
		}
		
		static bool decode(const Node& node, glm::vec3& rhs) {
			if (!node.IsSequence() || node.size() != 3)
				return false;
			
			rhs.x = node[0].as<float>();
			rhs.y = node[1].as<float>();
			rhs.z = node[2].as<float>();
			return true;
		}
	};
	
	template<>
	struct convert<glm::vec4> {
		static Node encode(const glm::vec4& rhs) {
			Node node;
			node.push_back(rhs.x);
			node.push_back(rhs.y);
			node.push_back(rhs.z);
			node.push_back(rhs.w);
			node.SetStyle(EmitterStyle::Flow);
			return node;
		}
		
		static bool decode(const Node& node, glm::vec4& rhs) {
			if (!node.IsSequence() || node.size() != 4)
				return false;
			
			rhs.x = node[0].as<float>();
			rhs.y = node[1].as<float>();
			rhs.z = node[2].as<float>();
			rhs.w = node[3].as<float>();
			return true;
		}
	};
}

namespace Lunex {
	YAML::Emitter& operator<<(YAML::Emitter& out, const glm::vec2& v) {
		out << YAML::Flow;
		out << YAML::BeginSeq << v.x << v.y << YAML::EndSeq;
		return out;
	}
	
	YAML::Emitter& operator<<(YAML::Emitter& out, const glm::vec3& v) {
		out << YAML::Flow;
		out << YAML::BeginSeq << v.x << v.y << v.z << YAML::EndSeq;
		return out;
	}
	
	YAML::Emitter& operator<<(YAML::Emitter& out, const glm::vec4& v) {
		out << YAML::Flow;
		out << YAML::BeginSeq << v.x << v.y << v.z << v.w << YAML::EndSeq;
		return out;
	}
	
	static std::string RigidBody2DBodyTypeToString(Rigidbody2DComponent::BodyType bodyType) {
		switch (bodyType) {
			case Rigidbody2DComponent::BodyType::Static:    return "Static";
			case Rigidbody2DComponent::BodyType::Dynamic:   return "Dynamic";
			case Rigidbody2DComponent::BodyType::Kinematic: return "Kinematic";
		}
		
		LNX_CORE_ASSERT(false, "Unknown body type");
		return {};
	}
	
	static Rigidbody2DComponent::BodyType RigidBody2DBodyTypeFromString(const std::string& bodyTypeString) {
		if (bodyTypeString == "Static")    return Rigidbody2DComponent::BodyType::Static;
		if (bodyTypeString == "Dynamic")   return Rigidbody2DComponent::BodyType::Dynamic;
		if (bodyTypeString == "Kinematic") return Rigidbody2DComponent::BodyType::Kinematic;
		
		LNX_CORE_ASSERT(false, "Unknown body type");
		return Rigidbody2DComponent::BodyType::Static;
	}
	
	SceneSerializer::SceneSerializer(const Ref<Scene>& scene)
		: m_Scene(scene)
	{
	}
	
	static void ReadEntities(const Ref<Scene>& scene, const YAML::Node& entities);

	static void SerializeEntity(YAML::Emitter& out, Entity entity) {
		LNX_ASSERT(entity.HasComponent<IDComponent>());
		out << YAML::BeginMap; // Entity
		out << YAML::Key << "Entity" << YAML::Value << entity.GetUUID(); // TODO: Entity ID goes here
		
		if (entity.HasComponent<TagComponent>()) {
			out << YAML::Key << "TagComponent";
			out << YAML::BeginMap; // TagComponent
			
			auto& tag = entity.GetComponent<TagComponent>().Tag;
			out << YAML::Key << "Tag" << YAML::Value << tag;
			
			out << YAML::EndMap; // TagComponent
		}
		
		if (entity.HasComponent<TransformComponent>()) {
			out << YAML::Key << "TransformComponent";
			out << YAML::BeginMap; // TransformComponent
			
			auto& tc = entity.GetComponent<TransformComponent>();
			out << YAML::Key << "Translation" << YAML::Value << tc.Translation;
			out << YAML::Key << "Rotation" << YAML::Value << tc.Rotation;
			out << YAML::Key << "Scale" << YAML::Value << tc.Scale;
			
			out << YAML::EndMap; // TransformComponent
		}
		
		if (entity.HasComponent<CameraComponent>()) {
			out << YAML::Key << "CameraComponent";
			out << YAML::BeginMap; // CameraComponent
			
			auto& cameraComponent = entity.GetComponent<CameraComponent>();
			auto& camera = cameraComponent.Camera;
			
			out << YAML::Key << "Camera" << YAML::Value;
			out << YAML::BeginMap; // Camera
			out << YAML::Key << "ProjectionType" << YAML::Value << (int)camera.GetProjectionType();
			out << YAML::Key << "PerspectiveFOV" << YAML::Value << camera.GetPerspectiveVerticalFOV();
			out << YAML::Key << "PerspectiveNear" << YAML::Value << camera.GetPerspectiveNearClip();
			out << YAML::Key << "PerspectiveFar" << YAML::Value << camera.GetPerspectiveFarClip();
			out << YAML::Key << "OrthographicSize" << YAML::Value << camera.GetOrthographicSize();
			out << YAML::Key << "OrthographicNear" << YAML::Value << camera.GetOrthographicNearClip();
			out << YAML::Key << "OrthographicFar" << YAML::Value << camera.GetOrthographicFarClip();
			out << YAML::EndMap; // Camera
			
			out << YAML::Key << "Primary" << YAML::Value << cameraComponent.Primary;
			out << YAML::Key << "FixedAspectRatio" << YAML::Value << cameraComponent.FixedAspectRatio;
			out << YAML::Key << "DepthOfField" << YAML::Value << cameraComponent.DepthOfField;
			out << YAML::Key << "FocusDistance" << YAML::Value << cameraComponent.FocusDistance;
			out << YAML::Key << "FStop" << YAML::Value << cameraComponent.FStop;
			out << YAML::Key << "ApertureBlades" << YAML::Value << cameraComponent.ApertureBlades;
			
			out << YAML::EndMap; // CameraComponent
		}
		
		if (entity.HasComponent<SpriteRendererComponent>()) {
			out << YAML::Key << "SpriteRendererComponent";
			out << YAML::BeginMap; // SpriteRendererComponent
			
			auto& spriteRendererComponent = entity.GetComponent<SpriteRendererComponent>();
			out << YAML::Key << "Color" << YAML::Value << spriteRendererComponent.Color;
			
			if (spriteRendererComponent.Texture)
				out << YAML::Key << "TexturePath" << YAML::Value << spriteRendererComponent.Texture->GetPath();
			
			out << YAML::Key << "TilingFactor" << YAML::Value << spriteRendererComponent.TilingFactor;
			
			out << YAML::EndMap; // SpriteRendererComponent
		}
		
		if (entity.HasComponent<GroupComponent>()) {
			out << YAML::Key << "GroupComponent";
			out << YAML::BeginMap;
			out << YAML::Key << "Expanded" << YAML::Value << entity.GetComponent<GroupComponent>().Expanded;
			out << YAML::EndMap;
		}

		if (entity.HasComponent<BlueprintComponent>()) {
			out << YAML::Key << "BlueprintComponent" << YAML::BeginMap;
			out << YAML::Key << "Blueprint" << YAML::Value << entity.GetComponent<BlueprintComponent>().BlueprintPath;
			if (const auto& values = entity.GetComponent<BlueprintComponent>().Values; !values.empty()) {
				out << YAML::Key << "Values" << YAML::BeginMap;
				for (const auto& [name, value] : values) out << YAML::Key << name << YAML::Value << value;
				out << YAML::EndMap;
			}
			out << YAML::EndMap;
		}

		if (entity.HasComponent<ClothComponent>()) {
			auto& c = entity.GetComponent<ClothComponent>();
			out << YAML::Key << "ClothComponent" << YAML::BeginMap;
#define LNX_EMIT_FIELD(name) out << YAML::Key << #name << YAML::Value << c.name;
			LNX_CLOTH_FIELDS(LNX_EMIT_FIELD)
#undef LNX_EMIT_FIELD
			out << YAML::Key << "Pins" << YAML::Value << static_cast<int>(c.Pins);
			out << YAML::EndMap;
		}

		if (entity.HasComponent<JointComponent>()) {
			auto& c = entity.GetComponent<JointComponent>();
			out << YAML::Key << "JointComponent" << YAML::BeginMap;
#define LNX_EMIT_FIELD(name) out << YAML::Key << #name << YAML::Value << c.name;
			LNX_JOINT_FIELDS(LNX_EMIT_FIELD)
#undef LNX_EMIT_FIELD
			out << YAML::Key << "Type" << YAML::Value << static_cast<int>(c.Type);
			out << YAML::EndMap;
		}

		if (entity.HasComponent<UIElementComponent>()) {
			auto& c = entity.GetComponent<UIElementComponent>();
			out << YAML::Key << "UIElementComponent" << YAML::BeginMap;
#define LNX_EMIT_FIELD(name) out << YAML::Key << #name << YAML::Value << c.name;
			LNX_UI_FIELDS(LNX_EMIT_FIELD)
#undef LNX_EMIT_FIELD
			out << YAML::Key << "Type" << YAML::Value << static_cast<int>(c.Type);
			out << YAML::Key << "Anchor" << YAML::Value << static_cast<int>(c.Anchor);
			out << YAML::Key << "Action" << YAML::Value << static_cast<int>(c.Action);
			out << YAML::EndMap;
		}

		if (entity.HasComponent<AudioSourceComponent>()) {
			auto& c = entity.GetComponent<AudioSourceComponent>();
			out << YAML::Key << "AudioSourceComponent" << YAML::BeginMap;
#define LNX_EMIT_FIELD(name) out << YAML::Key << #name << YAML::Value << c.name;
			LNX_AUDIO_SOURCE_FIELDS(LNX_EMIT_FIELD)
#undef LNX_EMIT_FIELD
			out << YAML::EndMap;
		}

		if (entity.HasComponent<AudioListenerComponent>()) {
			auto& c = entity.GetComponent<AudioListenerComponent>();
			out << YAML::Key << "AudioListenerComponent" << YAML::BeginMap;
#define LNX_EMIT_FIELD(name) out << YAML::Key << #name << YAML::Value << c.name;
			LNX_AUDIO_LISTENER_FIELDS(LNX_EMIT_FIELD)
#undef LNX_EMIT_FIELD
			out << YAML::EndMap;
		}

		if (entity.HasComponent<AudioReverbZoneComponent>()) {
			auto& c = entity.GetComponent<AudioReverbZoneComponent>();
			out << YAML::Key << "AudioReverbZoneComponent" << YAML::BeginMap;
#define LNX_EMIT_FIELD(name) out << YAML::Key << #name << YAML::Value << c.name;
			LNX_AUDIO_ZONE_FIELDS(LNX_EMIT_FIELD)
#undef LNX_EMIT_FIELD
			out << YAML::EndMap;
		}

		if (entity.HasComponent<ParticleSystemComponent>()) {
			auto& ps = entity.GetComponent<ParticleSystemComponent>();
			out << YAML::Key << "ParticleSystemComponent" << YAML::BeginMap;
#define LNX_EMIT_FIELD(name) out << YAML::Key << #name << YAML::Value << ps.name;
			LNX_PARTICLE_FIELDS(LNX_EMIT_FIELD)
#undef LNX_EMIT_FIELD
			out << YAML::Key << "Shape" << YAML::Value << static_cast<int>(ps.Shape);
			out << YAML::Key << "Mode" << YAML::Value << static_cast<int>(ps.Mode);
			out << YAML::Key << "Simulation" << YAML::Value << static_cast<int>(ps.Simulation);
			out << YAML::EndMap;
		}

		if (entity.HasComponent<AnimatorComponent>()) {
			out << YAML::Key << "AnimatorComponent";
			out << YAML::BeginMap;
			auto& animator = entity.GetComponent<AnimatorComponent>();
			out << YAML::Key << "ClipIndex" << YAML::Value << animator.ClipIndex;
			out << YAML::Key << "Speed" << YAML::Value << animator.Speed;
			out << YAML::Key << "Loop" << YAML::Value << animator.Loop;
			out << YAML::Key << "PlayOnStart" << YAML::Value << animator.PlayOnStart;
			out << YAML::Key << "PreviewInEditor" << YAML::Value << animator.PreviewInEditor;
			out << YAML::Key << "BlendDuration" << YAML::Value << animator.BlendDuration;
			if (!animator.AnimationAssets.empty()) {
				out << YAML::Key << "AnimationAssets" << YAML::Value << YAML::BeginSeq;
				for (const auto& a : animator.AnimationAssets) out << a;
				out << YAML::EndSeq;
			}
			if (!animator.IKChains.empty()) {
				out << YAML::Key << "IKChains" << YAML::Value << YAML::BeginSeq;
				for (const auto& c : animator.IKChains) {
					out << YAML::BeginMap;
					out << YAML::Key << "EndBone" << YAML::Value << c.EndBone;
					out << YAML::Key << "ChainLength" << YAML::Value << c.ChainLength;
					out << YAML::Key << "Target" << YAML::Value << c.TargetEntity;
					out << YAML::Key << "Weight" << YAML::Value << c.Weight;
					out << YAML::Key << "Enabled" << YAML::Value << c.Enabled;
					out << YAML::EndMap;
				}
				out << YAML::EndSeq;
			}
			out << YAML::EndMap;
		}

		if (entity.HasComponent<CircleRendererComponent>()) {
			out << YAML::Key << "CircleRendererComponent";
			out << YAML::BeginMap; // CircleRendererComponent
			
			auto& circleRendererComponent = entity.GetComponent<CircleRendererComponent>();
			out << YAML::Key << "Color" << YAML::Value << circleRendererComponent.Color;
			out << YAML::Key << "Thickness" << YAML::Value << circleRendererComponent.Thickness;
			out << YAML::Key << "Fade" << YAML::Value << circleRendererComponent.Fade;
			
			out << YAML::EndMap; // CircleRendererComponent
		}
		
		if (entity.HasComponent<Rigidbody2DComponent>()) {
			out << YAML::Key << "Rigidbody2DComponent";
			out << YAML::BeginMap; // Rigidbody2DComponent
			
			auto& rb2dComponent = entity.GetComponent<Rigidbody2DComponent>();
			out << YAML::Key << "BodyType" << YAML::Value << RigidBody2DBodyTypeToString(rb2dComponent.Type);
			out << YAML::Key << "FixedRotation" << YAML::Value << rb2dComponent.FixedRotation;
			
			out << YAML::EndMap; // Rigidbody2DComponent
		}
		
		if (entity.HasComponent<BoxCollider2DComponent>()) {
			out << YAML::Key << "BoxCollider2DComponent";
			out << YAML::BeginMap; // BoxCollider2DComponent
			
			auto& bc2dComponent = entity.GetComponent<BoxCollider2DComponent>();
			out << YAML::Key << "Offset" << YAML::Value << bc2dComponent.Offset;
			out << YAML::Key << "Size" << YAML::Value << bc2dComponent.Size;
			out << YAML::Key << "Density" << YAML::Value << bc2dComponent.Density;
			out << YAML::Key << "Friction" << YAML::Value << bc2dComponent.Friction;
			out << YAML::Key << "Restitution" << YAML::Value << bc2dComponent.Restitution;
			out << YAML::Key << "RestitutionThreshold" << YAML::Value << bc2dComponent.RestitutionThreshold;
			
			out << YAML::EndMap; // BoxCollider2DComponent
		}
		
		if (entity.HasComponent<CircleCollider2DComponent>()) {
			out << YAML::Key << "CircleCollider2DComponent";
			out << YAML::BeginMap; // CircleCollider2DComponent
			
			auto& cc2dComponent = entity.GetComponent<CircleCollider2DComponent>();
			out << YAML::Key << "Offset" << YAML::Value << cc2dComponent.Offset;
			out << YAML::Key << "Radius" << YAML::Value << cc2dComponent.Radius;
			out << YAML::Key << "Density" << YAML::Value << cc2dComponent.Density;
			out << YAML::Key << "Friction" << YAML::Value << cc2dComponent.Friction;
			out << YAML::Key << "Restitution" << YAML::Value << cc2dComponent.Restitution;
			out << YAML::Key << "RestitutionThreshold" << YAML::Value << cc2dComponent.RestitutionThreshold;
			
			out << YAML::EndMap; // CircleCollider2DComponent
		}

		// ========================================
		// 3D PHYSICS COMPONENTS
		// ========================================

		if (entity.HasComponent<Rigidbody3DComponent>()) {
			out << YAML::Key << "Rigidbody3DComponent";
			out << YAML::BeginMap; // Rigidbody3DComponent
			
			auto& rb3d = entity.GetComponent<Rigidbody3DComponent>();
			out << YAML::Key << "BodyType" << YAML::Value << (int)rb3d.Type;
			out << YAML::Key << "Mass" << YAML::Value << rb3d.Mass;
			out << YAML::Key << "Friction" << YAML::Value << rb3d.Friction;
			out << YAML::Key << "Restitution" << YAML::Value << rb3d.Restitution;
			out << YAML::Key << "LinearDamping" << YAML::Value << rb3d.LinearDamping;
			out << YAML::Key << "AngularDamping" << YAML::Value << rb3d.AngularDamping;
			out << YAML::Key << "LinearFactor" << YAML::Value << rb3d.LinearFactor;
			out << YAML::Key << "AngularFactor" << YAML::Value << rb3d.AngularFactor;
			out << YAML::Key << "UseCCD" << YAML::Value << rb3d.UseCCD;
			out << YAML::Key << "CcdMotionThreshold" << YAML::Value << rb3d.CcdMotionThreshold;
			out << YAML::Key << "CcdSweptSphereRadius" << YAML::Value << rb3d.CcdSweptSphereRadius;
			out << YAML::Key << "IsTrigger" << YAML::Value << rb3d.IsTrigger;
			
			out << YAML::EndMap; // Rigidbody3DComponent
		}

		if (entity.HasComponent<BoxCollider3DComponent>()) {
			out << YAML::Key << "BoxCollider3DComponent";
			out << YAML::BeginMap; // BoxCollider3DComponent
			
			auto& bc3d = entity.GetComponent<BoxCollider3DComponent>();
			out << YAML::Key << "HalfExtents" << YAML::Value << bc3d.HalfExtents;
			out << YAML::Key << "Offset" << YAML::Value << bc3d.Offset;
			
			out << YAML::EndMap; // BoxCollider3DComponent
		}

		if (entity.HasComponent<SphereCollider3DComponent>()) {
			out << YAML::Key << "SphereCollider3DComponent";
			out << YAML::BeginMap; // SphereCollider3DComponent
			
			auto& sc3d = entity.GetComponent<SphereCollider3DComponent>();
			out << YAML::Key << "Radius" << YAML::Value << sc3d.Radius;
			out << YAML::Key << "Offset" << YAML::Value << sc3d.Offset;
			
			out << YAML::EndMap; // SphereCollider3DComponent
		}

		if (entity.HasComponent<CapsuleCollider3DComponent>()) {
			out << YAML::Key << "CapsuleCollider3DComponent";
			out << YAML::BeginMap; // CapsuleCollider3DComponent
			
			auto& cc3d = entity.GetComponent<CapsuleCollider3DComponent>();
			out << YAML::Key << "Radius" << YAML::Value << cc3d.Radius;
			out << YAML::Key << "Height" << YAML::Value << cc3d.Height;
			out << YAML::Key << "Offset" << YAML::Value << cc3d.Offset;
			
			out << YAML::EndMap; // CapsuleCollider3DComponent
		}

		if (entity.HasComponent<MeshCollider3DComponent>()) {
			out << YAML::Key << "MeshCollider3DComponent";
			out << YAML::BeginMap; // MeshCollider3DComponent
			
			auto& mc3d = entity.GetComponent<MeshCollider3DComponent>();
			out << YAML::Key << "Type" << YAML::Value << (int)mc3d.Type;
			out << YAML::Key << "UseEntityMesh" << YAML::Value << mc3d.UseEntityMesh;
			
			out << YAML::EndMap; // MeshCollider3DComponent
		}

		if (entity.HasComponent<CylinderCollider3DComponent>()) {
			out << YAML::Key << "CylinderCollider3DComponent";
			out << YAML::BeginMap;
			
			auto& cy3d = entity.GetComponent<CylinderCollider3DComponent>();
			out << YAML::Key << "HalfExtents" << YAML::Value << cy3d.HalfExtents;
			out << YAML::Key << "Offset" << YAML::Value << cy3d.Offset;
			
			out << YAML::EndMap;
		}

		if (entity.HasComponent<ConeCollider3DComponent>()) {
			out << YAML::Key << "ConeCollider3DComponent";
			out << YAML::BeginMap;
			
			auto& cn3d = entity.GetComponent<ConeCollider3DComponent>();
			out << YAML::Key << "Radius" << YAML::Value << cn3d.Radius;
			out << YAML::Key << "Height" << YAML::Value << cn3d.Height;
			out << YAML::Key << "Offset" << YAML::Value << cn3d.Offset;
			
			out << YAML::EndMap;
		}

		if (entity.HasComponent<CharacterController3DComponent>()) {
			out << YAML::Key << "CharacterController3DComponent";
			out << YAML::BeginMap;
			
			auto& cc3d = entity.GetComponent<CharacterController3DComponent>();
			out << YAML::Key << "Radius" << YAML::Value << cc3d.Radius;
			out << YAML::Key << "Height" << YAML::Value << cc3d.Height;
			out << YAML::Key << "StepHeight" << YAML::Value << cc3d.StepHeight;
			out << YAML::Key << "MaxSlopeAngle" << YAML::Value << cc3d.MaxSlopeAngle;
			out << YAML::Key << "MoveSpeed" << YAML::Value << cc3d.MoveSpeed;
			out << YAML::Key << "JumpForce" << YAML::Value << cc3d.JumpForce;
			out << YAML::Key << "GravityScale" << YAML::Value << cc3d.GravityScale;
			out << YAML::Key << "SkinWidth" << YAML::Value << cc3d.SkinWidth;
			out << YAML::Key << "GroundAcceleration" << YAML::Value << cc3d.GroundAcceleration;
			out << YAML::Key << "AirAcceleration" << YAML::Value << cc3d.AirAcceleration;
			out << YAML::Key << "PushMass" << YAML::Value << cc3d.PushMass;
			out << YAML::Key << "CoyoteTime" << YAML::Value << cc3d.CoyoteTime;
			
			out << YAML::EndMap;
		}

		if (entity.HasComponent<MeshComponent>()) {
			out << YAML::Key << "MeshComponent";
			out << YAML::BeginMap; // MeshComponent
			
			auto& meshComponent = entity.GetComponent<MeshComponent>();
			out << YAML::Key << "Type" << YAML::Value << (int)meshComponent.Type;
			out << YAML::Key << "Color" << YAML::Value << meshComponent.Color;
			
			// Material output directory
			if (!meshComponent.MaterialOutputDir.empty()) {
				out << YAML::Key << "MaterialOutputDir" << YAML::Value << meshComponent.MaterialOutputDir;
			}
			
			// ===== NEW: MeshAsset serialization =====
			if (meshComponent.HasMeshAsset()) {
				out << YAML::Key << "MeshAssetID" << YAML::Value << (uint64_t)meshComponent.MeshAssetID;
				out << YAML::Key << "MeshAssetPath" << YAML::Value << meshComponent.MeshAssetPath;
			}
			
			// Legacy: Direct file path (for backwards compatibility)
			out << YAML::Key << "FilePath" << YAML::Value << meshComponent.FilePath;
			
			// Imported material asset paths
			if (!meshComponent.ImportedMaterials.empty()) {
				out << YAML::Key << "ImportedMaterialPaths" << YAML::Value << YAML::BeginSeq;
				for (const auto& mat : meshComponent.ImportedMaterials) {
					if (mat && !mat->GetPath().empty()) {
						out << mat->GetPath().string();
					} else {
						out << "";
					}
				}
				out << YAML::EndSeq;
			}
			
			out << YAML::EndMap; // MeshComponent
		}

		if (entity.HasComponent<MaterialComponent>()) {
			out << YAML::Key << "MaterialComponent";
			out << YAML::BeginMap; // MaterialComponent
			
			auto& materialComponent = entity.GetComponent<MaterialComponent>();
			
			// ===== NEW ARCHITECTURE: Serialize MaterialAsset reference =====
			// Store UUID and path for MaterialAsset lookup
			out << YAML::Key << "MaterialAssetID" << YAML::Value << (uint64_t)materialComponent.GetAssetID();
			out << YAML::Key << "MaterialAssetPath" << YAML::Value << materialComponent.GetAssetPath();
			
			// ===== Serialize local overrides (if any) =====
			// Only save overrides if they exist - this keeps the file clean
			if (materialComponent.HasLocalOverrides()) {
				out << YAML::Key << "HasLocalOverrides" << YAML::Value << true;
				
				// Save current property values (which include overrides)
				out << YAML::Key << "Color" << YAML::Value << materialComponent.GetAlbedo();
				out << YAML::Key << "Metallic" << YAML::Value << materialComponent.GetMetallic();
				out << YAML::Key << "Roughness" << YAML::Value << materialComponent.GetRoughness();
				out << YAML::Key << "Specular" << YAML::Value << materialComponent.GetSpecular();
				out << YAML::Key << "EmissionColor" << YAML::Value << materialComponent.GetEmissionColor();
				out << YAML::Key << "EmissionIntensity" << YAML::Value << materialComponent.GetEmissionIntensity();
			} else {
				out << YAML::Key << "HasLocalOverrides" << YAML::Value << false;
			}
			
			out << YAML::EndMap; // MaterialComponent
		}

		if (entity.HasComponent<LightComponent>()) {
			out << YAML::Key << "LightComponent";
			out << YAML::BeginMap; // LightComponent
			
			auto& lightComponent = entity.GetComponent<LightComponent>();
			out << YAML::Key << "Type" << YAML::Value << (int)lightComponent.GetType();
			out << YAML::Key << "Color" << YAML::Value << lightComponent.GetColor();
			out << YAML::Key << "Intensity" << YAML::Value << lightComponent.GetIntensity();
			out << YAML::Key << "Range" << YAML::Value << lightComponent.GetRange();
			out << YAML::Key << "Attenuation" << YAML::Value << lightComponent.GetAttenuation();
			out << YAML::Key << "InnerConeAngle" << YAML::Value << lightComponent.GetInnerConeAngle();
			out << YAML::Key << "OuterConeAngle" << YAML::Value << lightComponent.GetOuterConeAngle();
			out << YAML::Key << "CastShadows" << YAML::Value << lightComponent.GetCastShadows();
			
			// Sun/Sky settings (for Directional lights)
			out << YAML::Key << "IsSunLight" << YAML::Value << lightComponent.IsSunLight();
			out << YAML::Key << "LinkToSkyboxRotation" << YAML::Value << lightComponent.GetLinkToSkyboxRotation();
			out << YAML::Key << "SkyboxIntensityMultiplier" << YAML::Value << lightComponent.GetSkyboxIntensityMultiplier();
			out << YAML::Key << "AffectAtmosphere" << YAML::Value << lightComponent.GetAffectAtmosphere();
			out << YAML::Key << "AtmosphericDensity" << YAML::Value << lightComponent.GetAtmosphericDensity();
			out << YAML::Key << "RenderSunDisk" << YAML::Value << lightComponent.GetRenderSunDisk();
			out << YAML::Key << "SunDiskSize" << YAML::Value << lightComponent.GetSunDiskSize();
			out << YAML::Key << "SunDiskIntensity" << YAML::Value << lightComponent.GetSunDiskIntensity();
			out << YAML::Key << "ContributeToAmbient" << YAML::Value << lightComponent.GetContributeToAmbient();
			out << YAML::Key << "AmbientContribution" << YAML::Value << lightComponent.GetAmbientContribution();
			out << YAML::Key << "GroundColor" << YAML::Value << lightComponent.GetGroundColor();
			out << YAML::Key << "UseTimeOfDay" << YAML::Value << lightComponent.GetUseTimeOfDay();
			out << YAML::Key << "TimeOfDay" << YAML::Value << lightComponent.GetTimeOfDay();
			out << YAML::Key << "TimeOfDaySpeed" << YAML::Value << lightComponent.GetTimeOfDaySpeed();
			
			out << YAML::EndMap; // LightComponent
		}

		if (entity.HasComponent<TextureComponent>()) {
			out << YAML::Key << "TextureComponent";
			out << YAML::BeginMap; // TextureComponent
			
			auto& textureComponent = entity.GetComponent<TextureComponent>();
			out << YAML::Key << "AlbedoPath" << YAML::Value << textureComponent.AlbedoPath;
			out << YAML::Key << "NormalPath" << YAML::Value << textureComponent.NormalPath;
			out << YAML::Key << "MetallicPath" << YAML::Value << textureComponent.MetallicPath;
			out << YAML::Key << "RoughnessPath" << YAML::Value << textureComponent.RoughnessPath;
			out << YAML::Key << "SpecularPath" << YAML::Value << textureComponent.SpecularPath;
			out << YAML::Key << "EmissionPath" << YAML::Value << textureComponent.EmissionPath;
			out << YAML::Key << "AOPath" << YAML::Value << textureComponent.AOPath;
			out << YAML::Key << "MetallicMultiplier" << YAML::Value << textureComponent.MetallicMultiplier;
			out << YAML::Key << "RoughnessMultiplier" << YAML::Value << textureComponent.RoughnessMultiplier;
			out << YAML::Key << "SpecularMultiplier" << YAML::Value << textureComponent.SpecularMultiplier;
			out << YAML::Key << "AOMultiplier" << YAML::Value << textureComponent.AOMultiplier;
			
			out << YAML::EndMap; // TextureComponent
		}

		if (entity.HasComponent<ScriptComponent>()) {
			out << YAML::Key << "ScriptComponent";
			out << YAML::BeginMap; // ScriptComponent
			
			auto& scriptComponent = entity.GetComponent<ScriptComponent>();
			
			// ===== SERIALIZAR MÚLTIPLES SCRIPTS =====
			out << YAML::Key << "Scripts" << YAML::Value << YAML::BeginSeq;
			for (size_t i = 0; i < scriptComponent.GetScriptCount(); i++) {
				out << YAML::BeginMap;
				out << YAML::Key << "ScriptPath" << YAML::Value << scriptComponent.GetScriptPath(i);

				// Inspector-edited public variables
				if (i < scriptComponent.FieldOverrides.size() && !scriptComponent.FieldOverrides[i].empty()) {
					out << YAML::Key << "Fields" << YAML::Value << YAML::BeginSeq;
					for (const auto& [name, value] : scriptComponent.FieldOverrides[i]) {
						out << YAML::BeginMap;
						out << YAML::Key << "Name" << YAML::Value << name;
						out << YAML::Key << "Type" << YAML::Value << ScriptFieldTypeToString(value.Type);
						if (value.Type == ScriptFieldType::String)
							out << YAML::Key << "Value" << YAML::Value << value.String;
						else
							out << YAML::Key << "Value" << YAML::Value << value.Number;
						out << YAML::EndMap;
					}
					out << YAML::EndSeq;
				}
				out << YAML::EndMap;
			}
			out << YAML::EndSeq;
			
			out << YAML::Key << "AutoCompile" << YAML::Value << scriptComponent.AutoCompile;
			
			out << YAML::EndMap; // ScriptComponent
		}

		// ========================================
		// RELATIONSHIP COMPONENT (Parent-Child Hierarchy)
		// ========================================
		if (entity.HasComponent<RelationshipComponent>()) {
			auto& rel = entity.GetComponent<RelationshipComponent>();
			
			// Only serialize if has parent or children
			if (rel.HasParent() || rel.HasChildren()) {
				out << YAML::Key << "RelationshipComponent";
				out << YAML::BeginMap;
				
				out << YAML::Key << "ParentID" << YAML::Value << (uint64_t)rel.ParentID;
				
				out << YAML::Key << "ChildrenIDs" << YAML::Value << YAML::BeginSeq;
				for (UUID childID : rel.ChildrenIDs) {
					out << (uint64_t)childID;
				}
				out << YAML::EndSeq;
				
				out << YAML::EndMap;
			}
		}
		
		// ========================================
		// ENVIRONMENT COMPONENT (Skybox/HDRI/IBL)
		// ========================================
		if (entity.HasComponent<EnvironmentComponent>()) {
			out << YAML::Key << "EnvironmentComponent";
			out << YAML::BeginMap; // EnvironmentComponent
			
			auto& envComp = entity.GetComponent<EnvironmentComponent>();
			out << YAML::Key << "HDRIPath" << YAML::Value << envComp.HDRIPath;
			out << YAML::Key << "IsActive" << YAML::Value << envComp.IsActive;
			out << YAML::Key << "RenderSkybox" << YAML::Value << envComp.RenderSkybox;
			out << YAML::Key << "UseForLighting" << YAML::Value << envComp.UseForLighting;
			out << YAML::Key << "CubemapResolution" << YAML::Value << envComp.CubemapResolution;
			out << YAML::Key << "Intensity" << YAML::Value << envComp.GetIntensity();
			out << YAML::Key << "Rotation" << YAML::Value << envComp.GetRotation();
			out << YAML::Key << "Tint" << YAML::Value << envComp.GetTint();
			out << YAML::Key << "Blur" << YAML::Value << envComp.GetBlur();
			
			out << YAML::EndMap; // EnvironmentComponent
		}
		
		out << YAML::EndMap; // Entity
	}
	
	void SceneSerializer::Serialize(const std::string& filepath) {
		YAML::Emitter out;
		out << YAML::BeginMap;
		out << YAML::Key << "Scene" << YAML::Value << "Untitled";
		
		// ========================================
		// SERIALIZE GLOBAL SKYBOX/HDRI SETTINGS
		// ========================================
		out << YAML::Key << "GlobalSkybox" << YAML::Value << YAML::BeginMap;
		out << YAML::Key << "Enabled" << YAML::Value << SkyboxRenderer::IsEnabled();
		
		if (SkyboxRenderer::HasEnvironmentLoaded()) {
			std::string hdriPath = SkyboxRenderer::GetHDRIPath();
			if (!hdriPath.empty()) {
				out << YAML::Key << "HDRIPath" << YAML::Value << hdriPath;
				out << YAML::Key << "Intensity" << YAML::Value << SkyboxRenderer::GetIntensity();
				out << YAML::Key << "Rotation" << YAML::Value << SkyboxRenderer::GetRotation();
				out << YAML::Key << "Tint" << YAML::Value << SkyboxRenderer::GetTint();
				out << YAML::Key << "Blur" << YAML::Value << SkyboxRenderer::GetBlur();
			}
		} else {
			// Save background color when no HDRI is loaded
			out << YAML::Key << "HDRIPath" << YAML::Value << "";
			out << YAML::Key << "BackgroundColor" << YAML::Value << SkyboxRenderer::GetBackgroundColor();
		}
		
		out << YAML::EndMap; // GlobalSkybox
		
		// ========================================
		// SERIALIZE GLOBAL SHADOW SETTINGS
		// ========================================
		{
			auto& shadowSystem = ShadowSystem::Get();
			const auto& config = shadowSystem.GetConfig();
			
			out << YAML::Key << "GlobalShadows" << YAML::Value << YAML::BeginMap;
			out << YAML::Key << "Enabled" << YAML::Value << shadowSystem.IsEnabled();
			
			// CSM / Directional
			out << YAML::Key << "DirectionalResolution" << YAML::Value << config.DirectionalResolution;
			out << YAML::Key << "CSMCascadeCount" << YAML::Value << config.CSMCascadeCount;
			out << YAML::Key << "CSMSplitLambda" << YAML::Value << config.CSMSplitLambda;
			out << YAML::Key << "MaxShadowDistance" << YAML::Value << config.MaxShadowDistance;
			out << YAML::Key << "DirectionalBias" << YAML::Value << config.DirectionalBias;
			
			// Spot & Point
			out << YAML::Key << "SpotResolution" << YAML::Value << config.SpotResolution;
			out << YAML::Key << "PointResolution" << YAML::Value << config.PointResolution;
			out << YAML::Key << "SpotBias" << YAML::Value << config.SpotBias;
			out << YAML::Key << "PointBias" << YAML::Value << config.PointBias;
			
			// Filtering
			out << YAML::Key << "EnablePCF" << YAML::Value << config.EnablePCF;
			out << YAML::Key << "PCFRadius" << YAML::Value << config.PCFRadius;
			out << YAML::Key << "FilterMode" << YAML::Value << config.FilterMode;
			out << YAML::Key << "Softness" << YAML::Value << config.Softness;
			out << YAML::Key << "FarCascadeUpdateInterval" << YAML::Value << config.FarCascadeUpdateInterval;
			out << YAML::Key << "DistanceSofteningStart" << YAML::Value << config.DistanceSofteningStart;
			out << YAML::Key << "DistanceSofteningMax" << YAML::Value << config.DistanceSofteningMax;
			
			// Sky color tinting
			out << YAML::Key << "EnableSkyColorTint" << YAML::Value << config.EnableSkyColorTint;
			out << YAML::Key << "SkyTintStrength" << YAML::Value << config.SkyTintStrength;
			
			out << YAML::EndMap; // GlobalShadows
		}
		
		out << YAML::Key << "Entities" << YAML::Value << YAML::BeginSeq;
		
		m_Scene->m_Registry.view<entt::entity>().each([&](auto entityID) {
			Entity entity = { entityID, m_Scene.get() };
			if (!entity)
				return;

			SerializeEntity(out, entity);
		});
		
		out << YAML::EndSeq;
		out << YAML::EndMap;

		std::ofstream fout(filepath);
		fout << out.c_str();
		
		LNX_LOG_INFO("Scene serialized to: {0}", filepath);
		LNX_LOG_INFO("  - Global Skybox: {0}", SkyboxRenderer::IsEnabled() ? "Enabled" : "Disabled");
		if (SkyboxRenderer::HasEnvironmentLoaded()) {
			LNX_LOG_INFO("  - HDRI loaded: Yes");
		}
		LNX_LOG_INFO("  - Global Shadows: {0}", ShadowSystem::Get().IsEnabled() ? "Enabled" : "Disabled");
	}
	
	void SceneSerializer::SerializeRuntime(const std::string& filepath) {
		// Not implemented
		LNX_CORE_ASSERT(false);
	}
	
	bool SceneSerializer::Deserialize(const std::string& filepath) {
		YAML::Node data;
		try {
			data = YAML::LoadFile(filepath);
		}
		catch (YAML::ParserException e) {
			return false;
		}
		
		if (!data["Scene"])
			return false;
		
		std::string sceneName = data["Scene"].as<std::string>();
		LNX_LOG_TRACE("Deserializing scene '{0}'", sceneName);
		
		// ========================================
		// DESERIALIZE GLOBAL SKYBOX/HDRI SETTINGS
		// ========================================
		auto globalSkybox = data["GlobalSkybox"];
		if (globalSkybox) {
			if (globalSkybox["Enabled"]) {
				SkyboxRenderer::SetEnabled(globalSkybox["Enabled"].as<bool>());
			}
			
			if (globalSkybox["HDRIPath"]) {
				std::string hdriPath = globalSkybox["HDRIPath"].as<std::string>();
				
				if (!hdriPath.empty()) {
					// Load HDRI
					bool loaded = SkyboxRenderer::LoadHDRI(hdriPath);
					
					if (loaded) {
						// Apply settings
						if (globalSkybox["Intensity"]) {
							SkyboxRenderer::SetIntensity(globalSkybox["Intensity"].as<float>());
						}
						if (globalSkybox["Rotation"]) {
							SkyboxRenderer::SetRotation(globalSkybox["Rotation"].as<float>());
						}
						if (globalSkybox["Tint"]) {
							SkyboxRenderer::SetTint(globalSkybox["Tint"].as<glm::vec3>());
						}
						if (globalSkybox["Blur"]) {
							SkyboxRenderer::SetBlur(globalSkybox["Blur"].as<float>());
						}
						
						LNX_LOG_INFO("Loaded global HDRI: {0}", hdriPath);
					} else {
						LNX_LOG_WARN("Failed to load HDRI from: {0}", hdriPath);
					}
				} else {
					// No HDRI, use background color
					if (globalSkybox["BackgroundColor"]) {
						SkyboxRenderer::SetBackgroundColor(globalSkybox["BackgroundColor"].as<glm::vec3>());
					}
				}
			}
		} else {
			// No skybox data - use defaults
			SkyboxRenderer::SetEnabled(false);
			LNX_LOG_INFO("No global skybox data found, using defaults");
		}
		
		// ========================================
		// DESERIALIZE GLOBAL SHADOW SETTINGS
		// ========================================
		auto globalShadows = data["GlobalShadows"];
		if (globalShadows) {
			auto& shadowSystem = ShadowSystem::Get();
			ShadowConfig config = shadowSystem.GetConfig();
			
			if (globalShadows["Enabled"]) {
				shadowSystem.SetEnabled(globalShadows["Enabled"].as<bool>());
			}
			
			// CSM / Directional
			if (globalShadows["DirectionalResolution"])
				config.DirectionalResolution = globalShadows["DirectionalResolution"].as<uint32_t>();
			if (globalShadows["CSMCascadeCount"])
				config.CSMCascadeCount = globalShadows["CSMCascadeCount"].as<uint32_t>();
			if (globalShadows["CSMSplitLambda"])
				config.CSMSplitLambda = globalShadows["CSMSplitLambda"].as<float>();
			if (globalShadows["MaxShadowDistance"])
				config.MaxShadowDistance = globalShadows["MaxShadowDistance"].as<float>();
			if (globalShadows["DirectionalBias"])
				config.DirectionalBias = globalShadows["DirectionalBias"].as<float>();
			
			// Spot & Point
			if (globalShadows["SpotResolution"])
				config.SpotResolution = globalShadows["SpotResolution"].as<uint32_t>();
			if (globalShadows["PointResolution"])
				config.PointResolution = globalShadows["PointResolution"].as<uint32_t>();
			if (globalShadows["SpotBias"])
				config.SpotBias = globalShadows["SpotBias"].as<float>();
			if (globalShadows["PointBias"])
				config.PointBias = globalShadows["PointBias"].as<float>();
			
			// Filtering
			if (globalShadows["EnablePCF"])
			 config.EnablePCF = globalShadows["EnablePCF"].as<bool>();
			if (globalShadows["PCFRadius"])
				config.PCFRadius = globalShadows["PCFRadius"].as<float>();
			if (globalShadows["FilterMode"])
				config.FilterMode = globalShadows["FilterMode"].as<int>();
			if (globalShadows["Softness"])
				config.Softness = globalShadows["Softness"].as<float>();
			if (globalShadows["FarCascadeUpdateInterval"])
				config.FarCascadeUpdateInterval = globalShadows["FarCascadeUpdateInterval"].as<uint32_t>();
			if (globalShadows["DistanceSofteningStart"])
				config.DistanceSofteningStart = globalShadows["DistanceSofteningStart"].as<float>();
			if (globalShadows["DistanceSofteningMax"])
				config.DistanceSofteningMax = globalShadows["DistanceSofteningMax"].as<float>();
			
			// Sky color tinting
			if (globalShadows["EnableSkyColorTint"])
				config.EnableSkyColorTint = globalShadows["EnableSkyColorTint"].as<bool>();
			if (globalShadows["SkyTintStrength"])
				config.SkyTintStrength = globalShadows["SkyTintStrength"].as<float>();
			
			shadowSystem.SetConfig(config);
			
			LNX_LOG_INFO("Loaded global shadow settings (Enabled={0}, CSM={1}x{2}, MaxDist={3})",
				shadowSystem.IsEnabled() ? "true" : "false",
				config.CSMCascadeCount, config.DirectionalResolution,
				config.MaxShadowDistance);
		} else {
			LNX_LOG_INFO("No global shadow data found, using defaults");
		}
		
		ReadEntities(m_Scene, data["Entities"]);
		return true;
	}

	std::string SceneSerializer::EntityToText(Entity entity) {
		YAML::Emitter out;
		SerializeEntity(out, entity);
		return out.c_str();
	}

	bool SceneSerializer::DeserializeEntities(const Ref<Scene>& scene, const std::string& yaml) {
		try { ReadEntities(scene, YAML::Load(yaml)["Entities"]); }
		catch (const YAML::Exception& e) { LNX_LOG_ERROR("Entities: {0}", e.what()); return false; }
		return true;
	}

	Entity SceneSerializer::DeserializeEntity(const Ref<Scene>& scene, const std::string& text) {
		try {
			YAML::Node list;
			list.push_back(YAML::Load(text));
			const uint64_t id = list[0]["Entity"].as<uint64_t>();
			ReadEntities(scene, list);
			return scene->GetEntityByUUID(UUID(id));
		}
		catch (const YAML::Exception& e) { LNX_LOG_ERROR("Entity: {0}", e.what()); }
		return {};
	}

	static void ReadEntities(const Ref<Scene>& scene, const YAML::Node& entities) {
		std::unordered_set<uint64_t> seenIds;
		{
			for (auto entity : entities) {
			 uint64_t uuid = entity["Entity"].as<uint64_t>();
				
				std::string name;
				auto tagComponent = entity["TagComponent"];
				if (tagComponent)
					name = tagComponent["Tag"].as<std::string>();
				
				LNX_LOG_TRACE("Deserialized entity with ID = {0}, name = {1}", uuid, name);
				
				// Si el ID ya apareció, generar uno nuevo único
				if (!seenIds.insert(uuid).second) {
					uint64_t newUuid;
					do {
						newUuid = (uint64_t)UUID();
					} while (!seenIds.insert(newUuid).second);
					LNX_LOG_WARN("Duplicate Entity ID {0} ('{1}') detected. Generated new ID {2}.", uuid, name, newUuid);
					uuid = newUuid;
				}
				
				LNX_LOG_TRACE("Deserialized entity with ID = {0}, name = {1}", uuid, name);
				
				Entity deserializedEntity = scene->CreateEntityWithUUID(uuid, name);
				
				auto transformComponent = entity["TransformComponent"];
				if (transformComponent) {
					// Entities always have transforms
					auto& tc = deserializedEntity.GetComponent<TransformComponent>();
					tc.Translation = transformComponent["Translation"].as<glm::vec3>();
					tc.Rotation = transformComponent["Rotation"].as<glm::vec3>();
					tc.Scale = transformComponent["Scale"].as<glm::vec3>();
				}
				
				auto cameraComponent = entity["CameraComponent"];
				if (cameraComponent) {
					auto& cc = deserializedEntity.AddComponent<CameraComponent>();
					
					auto cameraProps = cameraComponent["Camera"];
					cc.Camera.SetProjectionType((SceneCamera::ProjectionType)cameraProps["ProjectionType"].as<int>());
					
					cc.Camera.SetPerspectiveVerticalFOV(cameraProps["PerspectiveFOV"].as<float>());
					cc.Camera.SetPerspectiveNearClip(cameraProps["PerspectiveNear"].as<float>());
					cc.Camera.SetPerspectiveFarClip(cameraProps["PerspectiveFar"].as<float>());
					
					cc.Camera.SetOrthographicSize(cameraProps["OrthographicSize"].as<float>());
					cc.Camera.SetOrthographicNearClip(cameraProps["OrthographicNear"].as<float>());
					cc.Camera.SetOrthographicFarClip(cameraProps["OrthographicFar"].as<float>());
					
					cc.Primary = cameraComponent["Primary"].as<bool>();
					cc.FixedAspectRatio = cameraComponent["FixedAspectRatio"].as<bool>();
					if (cameraComponent["DepthOfField"]) cc.DepthOfField = cameraComponent["DepthOfField"].as<bool>();
					if (cameraComponent["FocusDistance"]) cc.FocusDistance = cameraComponent["FocusDistance"].as<float>();
					if (cameraComponent["FStop"]) cc.FStop = cameraComponent["FStop"].as<float>();
					if (cameraComponent["ApertureBlades"]) cc.ApertureBlades = cameraComponent["ApertureBlades"].as<int>();
				}
				
				auto spriteRendererComponent = entity["SpriteRendererComponent"];
				if (spriteRendererComponent) {
					auto& src = deserializedEntity.AddComponent<SpriteRendererComponent>();
					src.Color = spriteRendererComponent["Color"].as<glm::vec4>();
					if (spriteRendererComponent["TexturePath"])
						src.Texture = Texture2D::Create(spriteRendererComponent["TexturePath"].as<std::string>());
					
					if (spriteRendererComponent["TilingFactor"])
						src.TilingFactor = spriteRendererComponent["TilingFactor"].as<float>();
				}
				
				if (auto groupComponent = entity["GroupComponent"]) {
					auto& group = deserializedEntity.AddComponent<GroupComponent>();
					if (groupComponent["Expanded"]) group.Expanded = groupComponent["Expanded"].as<bool>();
				}

				if (auto blueprint = entity["BlueprintComponent"]) {
					auto& bp = deserializedEntity.AddOrReplaceComponent<BlueprintComponent>();
					if (blueprint["Blueprint"]) bp.BlueprintPath = blueprint["Blueprint"].as<std::string>();
					for (const auto& v : blueprint["Values"]) bp.Values[v.first.as<std::string>()] = v.second.as<std::string>("");
				}

				if (auto node = entity["ClothComponent"]) {
					auto& c = deserializedEntity.AddOrReplaceComponent<ClothComponent>();
#define LNX_READ_FIELD(name) if (node[#name]) { try { c.name = node[#name].as<std::decay_t<decltype(c.name)>>(); } \
	catch (const YAML::Exception&) { LNX_LOG_WARN("ClothComponent: field '{0}' has the wrong type, using the default", #name); } }
					LNX_CLOTH_FIELDS(LNX_READ_FIELD)
#undef LNX_READ_FIELD
					if (node["Pins"]) c.Pins = static_cast<ClothComponent::PinMode>(node["Pins"].as<int>());
				}

				if (auto node = entity["JointComponent"]) {
					auto& c = deserializedEntity.AddOrReplaceComponent<JointComponent>();
#define LNX_READ_FIELD(name) if (node[#name]) { try { c.name = node[#name].as<std::decay_t<decltype(c.name)>>(); } \
	catch (const YAML::Exception&) { LNX_LOG_WARN("JointComponent: field '{0}' has the wrong type, using the default", #name); } }
					LNX_JOINT_FIELDS(LNX_READ_FIELD)
#undef LNX_READ_FIELD
					if (node["Type"]) c.Type = static_cast<JointComponent::JointType>(node["Type"].as<int>());
				}

				if (auto node = entity["UIElementComponent"]) {
					auto& c = deserializedEntity.AddOrReplaceComponent<UIElementComponent>();
#define LNX_READ_FIELD(name) if (node[#name]) { try { c.name = node[#name].as<std::decay_t<decltype(c.name)>>(); } \
	catch (const YAML::Exception&) { LNX_LOG_WARN("UIElementComponent: field '{0}' has the wrong type, using the default", #name); } }
					LNX_UI_FIELDS(LNX_READ_FIELD)
#undef LNX_READ_FIELD
					if (node["Type"]) c.Type = static_cast<UIElementComponent::ElementType>(node["Type"].as<int>());
					if (node["Anchor"]) c.Anchor = static_cast<UIElementComponent::AnchorPreset>(node["Anchor"].as<int>());
					if (node["Action"]) c.Action = static_cast<UIElementComponent::ClickAction>(node["Action"].as<int>());
				}

				if (auto node = entity["AudioSourceComponent"]) {
					auto& c = deserializedEntity.AddOrReplaceComponent<AudioSourceComponent>();
#define LNX_READ_FIELD(name) if (node[#name]) { try { c.name = node[#name].as<std::decay_t<decltype(c.name)>>(); } \
	catch (const YAML::Exception&) { LNX_LOG_WARN("AudioSourceComponent: field '{0}' has the wrong type, using the default", #name); } }
					LNX_AUDIO_SOURCE_FIELDS(LNX_READ_FIELD)
#undef LNX_READ_FIELD
				}

				if (auto node = entity["AudioListenerComponent"]) {
					auto& c = deserializedEntity.AddOrReplaceComponent<AudioListenerComponent>();
#define LNX_READ_FIELD(name) if (node[#name]) { try { c.name = node[#name].as<std::decay_t<decltype(c.name)>>(); } \
	catch (const YAML::Exception&) { LNX_LOG_WARN("AudioListenerComponent: field '{0}' has the wrong type, using the default", #name); } }
					LNX_AUDIO_LISTENER_FIELDS(LNX_READ_FIELD)
#undef LNX_READ_FIELD
				}

				if (auto node = entity["AudioReverbZoneComponent"]) {
					auto& c = deserializedEntity.AddOrReplaceComponent<AudioReverbZoneComponent>();
#define LNX_READ_FIELD(name) if (node[#name]) { try { c.name = node[#name].as<std::decay_t<decltype(c.name)>>(); } \
	catch (const YAML::Exception&) { LNX_LOG_WARN("AudioReverbZoneComponent: field '{0}' has the wrong type, using the default", #name); } }
					LNX_AUDIO_ZONE_FIELDS(LNX_READ_FIELD)
#undef LNX_READ_FIELD
				}

				if (auto particles = entity["ParticleSystemComponent"]) {
					auto& ps = deserializedEntity.AddComponent<ParticleSystemComponent>();
// A malformed field (hand-edited scene, older format) keeps its default instead of aborting the load
#define LNX_READ_FIELD(name) if (particles[#name]) { try { ps.name = particles[#name].as<std::decay_t<decltype(ps.name)>>(); } 	catch (const YAML::Exception&) { LNX_LOG_WARN("Particle system: field '{0}' has the wrong type, using the default", #name); } }
					LNX_PARTICLE_FIELDS(LNX_READ_FIELD)
#undef LNX_READ_FIELD
					if (particles["Shape"]) ps.Shape = static_cast<ParticleSystemComponent::EmitterShape>(particles["Shape"].as<int>());
					if (particles["Mode"]) ps.Mode = static_cast<ParticleSystemComponent::RenderMode>(particles["Mode"].as<int>());
					if (particles["Simulation"]) ps.Simulation = static_cast<ParticleSystemComponent::SimulationMode>(particles["Simulation"].as<int>());
				}

				auto animatorComponent = entity["AnimatorComponent"];
				if (animatorComponent) {
					auto& animator = deserializedEntity.AddComponent<AnimatorComponent>();
					if (animatorComponent["ClipIndex"]) animator.ClipIndex = animatorComponent["ClipIndex"].as<int>();
					if (animatorComponent["Speed"]) animator.Speed = animatorComponent["Speed"].as<float>();
					if (animatorComponent["Loop"]) animator.Loop = animatorComponent["Loop"].as<bool>();
					if (animatorComponent["PlayOnStart"]) animator.PlayOnStart = animatorComponent["PlayOnStart"].as<bool>();
					if (animatorComponent["PreviewInEditor"]) animator.PreviewInEditor = animatorComponent["PreviewInEditor"].as<bool>();
					if (animatorComponent["BlendDuration"]) animator.BlendDuration = animatorComponent["BlendDuration"].as<float>();
					if (auto assets = animatorComponent["AnimationAssets"]; assets && assets.IsSequence())
						for (auto a : assets) animator.AnimationAssets.push_back(a.as<std::string>());
					if (auto chains = animatorComponent["IKChains"]; chains && chains.IsSequence()) {
						for (auto c : chains) {
							AnimatorComponent::IKChain chain;
							chain.EndBone = c["EndBone"].as<std::string>("");
							chain.ChainLength = c["ChainLength"].as<int>(2);
							chain.TargetEntity = c["Target"].as<uint64_t>(0);
							chain.Weight = c["Weight"].as<float>(1.0f);
							chain.Enabled = c["Enabled"].as<bool>(true);
							animator.IKChains.push_back(chain);
						}
					}
				}

				auto circleRendererComponent = entity["CircleRendererComponent"];
				if (circleRendererComponent) {
					auto& crc = deserializedEntity.AddComponent<CircleRendererComponent>();
					crc.Color = circleRendererComponent["Color"].as<glm::vec4>();
					crc.Thickness = circleRendererComponent["Thickness"].as<float>();
					crc.Fade = circleRendererComponent["Fade"].as<float>();
				}
				
				auto rigidbody2DComponent = entity["Rigidbody2DComponent"];
				if (rigidbody2DComponent) {
					auto& rb2d = deserializedEntity.AddComponent<Rigidbody2DComponent>();
					rb2d.Type = RigidBody2DBodyTypeFromString(rigidbody2DComponent["BodyType"].as<std::string>());
					rb2d.FixedRotation = rigidbody2DComponent["FixedRotation"].as<bool>();
				}
				
				auto boxCollider2DComponent = entity["BoxCollider2DComponent"];
				if (boxCollider2DComponent) {
					auto& bc2d = deserializedEntity.AddComponent<BoxCollider2DComponent>();
					bc2d.Offset = boxCollider2DComponent["Offset"].as<glm::vec2>();
					bc2d.Size = boxCollider2DComponent["Size"].as<glm::vec2>();
					bc2d.Density = boxCollider2DComponent["Density"].as<float>();
					bc2d.Friction = boxCollider2DComponent["Friction"].as<float>();
					bc2d.Restitution = boxCollider2DComponent["Restitution"].as<float>();
					bc2d.RestitutionThreshold = boxCollider2DComponent["RestitutionThreshold"].as<float>();
				}
				
				auto circleCollider2DComponent = entity["CircleCollider2DComponent"];
				if (circleCollider2DComponent) {
					auto& cc2d = deserializedEntity.AddComponent<CircleCollider2DComponent>();
					cc2d.Offset = circleCollider2DComponent["Offset"].as<glm::vec2>();
					cc2d.Radius = circleCollider2DComponent["Radius"].as<float>();
					cc2d.Density = circleCollider2DComponent["Density"].as<float>();
					cc2d.Friction = circleCollider2DComponent["Friction"].as<float>();
					cc2d.Restitution = circleCollider2DComponent["Restitution"].as<float>();
					cc2d.RestitutionThreshold = circleCollider2DComponent["RestitutionThreshold"].as<float>();
				}

				// ========================================
				// 3D PHYSICS COMPONENTS
				// ========================================

				auto rigidbody3DComponent = entity["Rigidbody3DComponent"];
				if (rigidbody3DComponent) {
					auto& rb3d = deserializedEntity.AddComponent<Rigidbody3DComponent>();
					rb3d.Type = (Rigidbody3DComponent::BodyType)rigidbody3DComponent["BodyType"].as<int>();
					rb3d.Mass = rigidbody3DComponent["Mass"].as<float>();
					rb3d.Friction = rigidbody3DComponent["Friction"].as<float>();
				 rb3d.Restitution = rigidbody3DComponent["Restitution"].as<float>();
					rb3d.LinearDamping = rigidbody3DComponent["LinearDamping"].as<float>();
					rb3d.AngularDamping = rigidbody3DComponent["AngularDamping"].as<float>();
					rb3d.LinearFactor = rigidbody3DComponent["LinearFactor"].as<glm::vec3>();
					rb3d.AngularFactor = rigidbody3DComponent["AngularFactor"].as<glm::vec3>();
					rb3d.UseCCD = rigidbody3DComponent["UseCCD"].as<bool>();
					rb3d.CcdMotionThreshold = rigidbody3DComponent["CcdMotionThreshold"].as<float>();
					rb3d.CcdSweptSphereRadius = rigidbody3DComponent["CcdSweptSphereRadius"].as<float>();
					rb3d.IsTrigger = rigidbody3DComponent["IsTrigger"].as<bool>();
				}

				auto boxCollider3DComponent = entity["BoxCollider3DComponent"];
				if (boxCollider3DComponent) {
					auto& bc3d = deserializedEntity.AddComponent<BoxCollider3DComponent>();
					bc3d.HalfExtents = boxCollider3DComponent["HalfExtents"].as<glm::vec3>();
					bc3d.Offset = boxCollider3DComponent["Offset"].as<glm::vec3>();
				}

				auto sphereCollider3DComponent = entity["SphereCollider3DComponent"];
				if (sphereCollider3DComponent) {
					auto& sc3d = deserializedEntity.AddComponent<SphereCollider3DComponent>();
					sc3d.Radius = sphereCollider3DComponent["Radius"].as<float>();
					sc3d.Offset = sphereCollider3DComponent["Offset"].as<glm::vec3>();
				}

				auto capsuleCollider3DComponent = entity["CapsuleCollider3DComponent"];
				if (capsuleCollider3DComponent) {
					auto& cc3d = deserializedEntity.AddComponent<CapsuleCollider3DComponent>();
					cc3d.Radius = capsuleCollider3DComponent["Radius"].as<float>();
					cc3d.Height = capsuleCollider3DComponent["Height"].as<float>();
					cc3d.Offset = capsuleCollider3DComponent["Offset"].as<glm::vec3>();
				}

				auto meshCollider3DComponent = entity["MeshCollider3DComponent"];
				if (meshCollider3DComponent) {
					auto& mc3d = deserializedEntity.AddComponent<MeshCollider3DComponent>();
					mc3d.Type = (MeshCollider3DComponent::CollisionType)meshCollider3DComponent["Type"].as<int>();
					mc3d.UseEntityMesh = meshCollider3DComponent["UseEntityMesh"].as<bool>();
				}

				auto cylinderCollider3DComponent = entity["CylinderCollider3DComponent"];
				if (cylinderCollider3DComponent) {
					auto& cy3d = deserializedEntity.AddComponent<CylinderCollider3DComponent>();
					cy3d.HalfExtents = cylinderCollider3DComponent["HalfExtents"].as<glm::vec3>();
					cy3d.Offset = cylinderCollider3DComponent["Offset"].as<glm::vec3>();
				}

				auto coneCollider3DComponent = entity["ConeCollider3DComponent"];
				if (coneCollider3DComponent) {
					auto& cn3d = deserializedEntity.AddComponent<ConeCollider3DComponent>();
					cn3d.Radius = coneCollider3DComponent["Radius"].as<float>();
					cn3d.Height = coneCollider3DComponent["Height"].as<float>();
					cn3d.Offset = coneCollider3DComponent["Offset"].as<glm::vec3>();
				}

				auto characterController3DComponent = entity["CharacterController3DComponent"];
				if (characterController3DComponent) {
					auto& cc3d = deserializedEntity.AddComponent<CharacterController3DComponent>();
					cc3d.Radius = characterController3DComponent["Radius"].as<float>();
					cc3d.Height = characterController3DComponent["Height"].as<float>();
					cc3d.StepHeight = characterController3DComponent["StepHeight"].as<float>();
					cc3d.MaxSlopeAngle = characterController3DComponent["MaxSlopeAngle"].as<float>();
					cc3d.MoveSpeed = characterController3DComponent["MoveSpeed"].as<float>();
					cc3d.JumpForce = characterController3DComponent["JumpForce"].as<float>();
					cc3d.GravityScale = characterController3DComponent["GravityScale"].as<float>();
					cc3d.SkinWidth = characterController3DComponent["SkinWidth"].as<float>();
					cc3d.GroundAcceleration = characterController3DComponent["GroundAcceleration"].as<float>(cc3d.GroundAcceleration);
					cc3d.AirAcceleration = characterController3DComponent["AirAcceleration"].as<float>(cc3d.AirAcceleration);
					cc3d.PushMass = characterController3DComponent["PushMass"].as<float>(cc3d.PushMass);
					cc3d.CoyoteTime = characterController3DComponent["CoyoteTime"].as<float>(cc3d.CoyoteTime);
				}

				auto meshComponent = entity["MeshComponent"];
				if (meshComponent) {
					auto& mc = deserializedEntity.AddOrReplaceComponent<MeshComponent>();   // (a cloth already added it)
					mc.Type = (ModelType)meshComponent["Type"].as<int>();
					mc.Color = meshComponent["Color"].as<glm::vec4>();
					
					// Material output directory
					if (meshComponent["MaterialOutputDir"]) {
						mc.MaterialOutputDir = meshComponent["MaterialOutputDir"].as<std::string>();
					}
					
					// ===== NEW: MeshAsset deserialization =====
					if (meshComponent["MeshAssetID"] && meshComponent["MeshAssetPath"]) {
						uint64_t assetID = meshComponent["MeshAssetID"].as<uint64_t>();
						std::string assetPath = meshComponent["MeshAssetPath"].as<std::string>();
						
						if (!assetPath.empty()) {
							// Try to load MeshAsset from path
							Ref<MeshAsset> meshAsset = MeshAsset::LoadFromFile(assetPath);
							if (meshAsset) {
								mc.SetMeshAsset(meshAsset);
							}
							else {
								LNX_LOG_WARN("MeshAsset with UUID {0} at path '{1}' not found", assetID, assetPath);
								// Store the path for potential later loading
								mc.MeshAssetID = UUID(assetID);
								mc.MeshAssetPath = assetPath;
							}
						}
					}
					// Legacy: Direct file path loading
					else if (meshComponent["FilePath"]) {
						mc.FilePath = meshComponent["FilePath"].as<std::string>();
						if (!mc.FilePath.empty() && mc.Type == ModelType::FromFile) {
							mc.LoadFromFile(mc.FilePath);
						}
					}
					
					// Load pre-existing imported material paths (avoids re-importing)
					if (meshComponent["ImportedMaterialPaths"] && meshComponent["ImportedMaterialPaths"].IsSequence()) {
						mc.ImportedMaterials.clear();
						bool allLoaded = true;
						for (auto pathNode : meshComponent["ImportedMaterialPaths"]) {
							std::string matPath = pathNode.as<std::string>();
							if (!matPath.empty() && std::filesystem::exists(matPath)) {
								auto mat = MaterialAsset::LoadFromFile(matPath);
								if (mat) {
									MaterialRegistry::Get().RegisterMaterial(mat);
									mc.ImportedMaterials.push_back(mat);
								} else {
									allLoaded = false;
									mc.ImportedMaterials.push_back(nullptr);
								}
							} else {
								allLoaded = false;
								mc.ImportedMaterials.push_back(nullptr);
							}
						}
						
						// If some materials failed to load, re-import from model
						if (!allLoaded && mc.MeshModel && mc.MeshModel->HasMaterialData()) {
							LNX_LOG_INFO("Some imported materials missing, re-importing from model");
							mc.AutoImportMaterials();
						}
					}
					
					// If it's a primitive type, create it
					if (mc.Type != ModelType::FromFile) {
						mc.CreatePrimitive(mc.Type);
					}
				}

				auto materialComponent = entity["MaterialComponent"];
				if (materialComponent) {
					// MeshComponent already created MaterialComponent automatically
					// So we need to get it instead of adding a new one
					MaterialComponent* mat = nullptr;
					
					if (deserializedEntity.HasComponent<MaterialComponent>()) {
						mat = &deserializedEntity.GetComponent<MaterialComponent>();
					} else {
						mat = &deserializedEntity.AddComponent<MaterialComponent>();
					}
					
					// ===== NEW ARCHITECTURE: Load MaterialAsset by UUID/Path =====
					if (materialComponent["MaterialAssetID"]) {
						uint64_t assetID = materialComponent["MaterialAssetID"].as<uint64_t>();
						UUID materialUUID(assetID);
						
						// Try to load material from registry by UUID
						auto& registry = MaterialRegistry::Get();
						Ref<MaterialAsset> materialAsset = registry.GetMaterial(materialUUID);
						
						// If not found by UUID, try loading by path
						if (!materialAsset && materialComponent["MaterialAssetPath"]) {
							std::string assetPath = materialComponent["MaterialAssetPath"].as<std::string>();
							if (!assetPath.empty()) {
								materialAsset = registry.LoadMaterial(assetPath);
							}
						}
						
						// If material asset was found, assign it
						if (materialAsset) {
							mat->SetMaterialAsset(materialAsset);
						} else {
							LNX_LOG_WARN("MaterialAsset with UUID {0} not found, using default material", assetID);
							// Component will keep its default material from constructor
						}
					}
					
					// ===== Restore local overrides if present =====
					if (materialComponent["HasLocalOverrides"] && materialComponent["HasLocalOverrides"].as<bool>()) {
						// Apply overrides (asOverride = true to create local overrides)
						if (materialComponent["Color"]) {
							mat->SetAlbedo(materialComponent["Color"].as<glm::vec4>(), true);
						}
						if (materialComponent["Metallic"]) {
							mat->SetMetallic(materialComponent["Metallic"].as<float>(), true);
						}
						if (materialComponent["Roughness"]) {
							mat->SetRoughness(materialComponent["Roughness"].as<float>(), true);
						}
						if (materialComponent["Specular"]) {
							mat->SetSpecular(materialComponent["Specular"].as<float>(), true);
						}
						if (materialComponent["EmissionColor"]) {
							mat->SetEmissionColor(materialComponent["EmissionColor"].as<glm::vec3>(), true);
						}
						if (materialComponent["EmissionIntensity"]) {
							mat->SetEmissionIntensity(materialComponent["EmissionIntensity"].as<float>(), true);
						}
					}
					// ===== LEGACY COMPATIBILITY: Old format (no MaterialAssetID) =====
					else if (!materialComponent["MaterialAssetID"] && materialComponent["Color"]) {
						// Old scene format - apply values as overrides to default material
						mat->SetAlbedo(materialComponent["Color"].as<glm::vec4>(), true);
						mat->SetMetallic(materialComponent["Metallic"].as<float>(), true);
						mat->SetRoughness(materialComponent["Roughness"].as<float>(), true);
						mat->SetSpecular(materialComponent["Specular"].as<float>(), true);
						mat->SetEmissionColor(materialComponent["EmissionColor"].as<glm::vec3>(), true);
						mat->SetEmissionIntensity(materialComponent["EmissionIntensity"].as<float>(), true);
					}
				}

				auto lightComponent = entity["LightComponent"];
				if (lightComponent) {
					auto& light = deserializedEntity.AddComponent<LightComponent>();
					light.SetType((LightType)lightComponent["Type"].as<int>());
					light.SetColor(lightComponent["Color"].as<glm::vec3>());
					light.SetIntensity(lightComponent["Intensity"].as<float>());
					light.SetRange(lightComponent["Range"].as<float>());
					light.SetAttenuation(lightComponent["Attenuation"].as<glm::vec3>());
					light.SetInnerConeAngle(lightComponent["InnerConeAngle"].as<float>());
					light.SetOuterConeAngle(lightComponent["OuterConeAngle"].as<float>());
					light.SetCastShadows(lightComponent["CastShadows"].as<bool>());
					
					// Sun/Sky settings (for Directional lights)
					if (lightComponent["IsSunLight"])
						light.SetIsSunLight(lightComponent["IsSunLight"].as<bool>());
					if (lightComponent["LinkToSkyboxRotation"])
						light.SetLinkToSkyboxRotation(lightComponent["LinkToSkyboxRotation"].as<bool>());
					if (lightComponent["SkyboxIntensityMultiplier"])
						light.SetSkyboxIntensityMultiplier(lightComponent["SkyboxIntensityMultiplier"].as<float>());
					if (lightComponent["AffectAtmosphere"])
						light.SetAffectAtmosphere(lightComponent["AffectAtmosphere"].as<bool>());
					if (lightComponent["AtmosphericDensity"])
						light.SetAtmosphericDensity(lightComponent["AtmosphericDensity"].as<float>());
					if (lightComponent["RenderSunDisk"])
						light.SetRenderSunDisk(lightComponent["RenderSunDisk"].as<bool>());
					if (lightComponent["SunDiskSize"])
						light.SetSunDiskSize(lightComponent["SunDiskSize"].as<float>());
					if (lightComponent["SunDiskIntensity"])
						light.SetSunDiskIntensity(lightComponent["SunDiskIntensity"].as<float>());
					if (lightComponent["ContributeToAmbient"])
						light.SetContributeToAmbient(lightComponent["ContributeToAmbient"].as<bool>());
					if (lightComponent["AmbientContribution"])
						light.SetAmbientContribution(lightComponent["AmbientContribution"].as<float>());
					if (lightComponent["GroundColor"])
						light.SetGroundColor(lightComponent["GroundColor"].as<glm::vec3>());
					if (lightComponent["UseTimeOfDay"])
						light.SetUseTimeOfDay(lightComponent["UseTimeOfDay"].as<bool>());
					if (lightComponent["TimeOfDay"])
						light.SetTimeOfDay(lightComponent["TimeOfDay"].as<float>());
					if (lightComponent["TimeOfDaySpeed"])
						light.SetTimeOfDaySpeed(lightComponent["TimeOfDaySpeed"].as<float>());
				}

				auto textureComponent = entity["TextureComponent"];
				if (textureComponent) {
					auto& texture = deserializedEntity.AddComponent<TextureComponent>();
					
					// Load albedo
					if (textureComponent["AlbedoPath"]) {
						std::string path = textureComponent["AlbedoPath"].as<std::string>();
						if (!path.empty()) {
							texture.LoadAlbedo(path);
						}
					}
					
					// Load normal
					if (textureComponent["NormalPath"]) {
						std::string path = textureComponent["NormalPath"].as<std::string>();
						if (!path.empty()) {
							texture.LoadNormal(path);
						}
					}
					
					// Load metallic
					if (textureComponent["MetallicPath"]) {
						std::string path = textureComponent["MetallicPath"].as<std::string>();
						if (!path.empty()) {
							texture.LoadMetallic(path);
						}
					}
					
					// Load roughness
					if (textureComponent["RoughnessPath"]) {
						std::string path = textureComponent["RoughnessPath"].as<std::string>();
						if (!path.empty()) {
							texture.LoadRoughness(path);
						}
					}
					
					// Load specular
					if (textureComponent["SpecularPath"]) {
						std::string path = textureComponent["SpecularPath"].as<std::string>();
						if (!path.empty()) {
							texture.LoadSpecular(path);
						}
					}
					
					// Load emission
					if (textureComponent["EmissionPath"]) {
						std::string path = textureComponent["EmissionPath"].as<std::string>();
						if (!path.empty()) {
							texture.LoadEmission(path);
						}
					}
					
					// Load AO
					if (textureComponent["AOPath"]) {
						std::string path = textureComponent["AOPath"].as<std::string>();
						if (!path.empty()) {
							texture.LoadAO(path);
						}
					}
					
					// Load multipliers
					if (textureComponent["MetallicMultiplier"])
						texture.MetallicMultiplier = textureComponent["MetallicMultiplier"].as<float>();
					if (textureComponent["RoughnessMultiplier"])
						texture.RoughnessMultiplier = textureComponent["RoughnessMultiplier"].as<float>();
					if (textureComponent["SpecularMultiplier"])
						texture.SpecularMultiplier = textureComponent["SpecularMultiplier"].as<float>();
					if (textureComponent["AOMultiplier"])
						texture.AOMultiplier = textureComponent["AOMultiplier"].as<float>();
				}

				auto scriptComponent = entity["ScriptComponent"];
				if (scriptComponent) {
					auto& script = deserializedEntity.AddComponent<ScriptComponent>();
					// Older files kept the blueprint inside the Script component
					if (scriptComponent["Blueprint"] && !entity["BlueprintComponent"])
						deserializedEntity.AddOrReplaceComponent<BlueprintComponent>().BlueprintPath = scriptComponent["Blueprint"].as<std::string>();
					
					// ===== DESERIALIZAR MÚLTIPLES SCRIPTS =====
					if (scriptComponent["Scripts"] && scriptComponent["Scripts"].IsSequence()) {
						// Nuevo formato (múltiples scripts)
						for (auto scriptNode : scriptComponent["Scripts"]) {
							if (scriptNode["ScriptPath"]) {
								std::string scriptPath = scriptNode["ScriptPath"].as<std::string>();
								if (!scriptPath.empty()) {
									script.AddScript(scriptPath);

									if (scriptNode["Fields"] && scriptNode["Fields"].IsSequence()) {
										auto& overrides = script.FieldOverrides.back();
										for (auto field : scriptNode["Fields"]) {
											ScriptFieldValue value;
											if (!field["Name"] || !field["Type"] || !field["Value"]) continue;
											if (!ScriptFieldTypeFromString(field["Type"].as<std::string>(), value.Type)) continue;
											if (value.Type == ScriptFieldType::String)
												value.String = field["Value"].as<std::string>();
											else
												value.Number = field["Value"].as<glm::vec4>();
											overrides[field["Name"].as<std::string>()] = value;
										}
									}
								}
							}
						}
					}
					else if (scriptComponent["ScriptPath"]) {
						// Formato antiguo (compatibilidad hacia atrás - un solo script)
						std::string scriptPath = scriptComponent["ScriptPath"].as<std::string>();
						if (!scriptPath.empty()) {
							script.AddScript(scriptPath);
						}
					}
					
					if (scriptComponent["AutoCompile"]) {
						script.AutoCompile = scriptComponent["AutoCompile"].as<bool>();
					}
				}

				// ========================================
				// RELATIONSHIP COMPONENT (Parent-Child Hierarchy)
				// ========================================
				auto relationshipComponent = entity["RelationshipComponent"];
				if (relationshipComponent) {
					auto& rel = deserializedEntity.AddComponent<RelationshipComponent>();
					
					if (relationshipComponent["ParentID"]) {
						rel.ParentID = UUID(relationshipComponent["ParentID"].as<uint64_t>());
					}
					
					if (relationshipComponent["ChildrenIDs"] && relationshipComponent["ChildrenIDs"].IsSequence()) {
						for (auto childIDNode : relationshipComponent["ChildrenIDs"]) {
							rel.ChildrenIDs.push_back(UUID(childIDNode.as<uint64_t>()));
						}
					}
				}

				// ========================================
				// ENVIRONMENT COMPONENT (Skybox/HDRI/IBL)
				// ========================================
				auto environmentComponent = entity["EnvironmentComponent"];
				if (environmentComponent) {
					auto& envComp = deserializedEntity.AddComponent<EnvironmentComponent>();
					
					// Load settings first (before loading HDRI to set resolution)
					if (environmentComponent["CubemapResolution"])
						envComp.CubemapResolution = environmentComponent["CubemapResolution"].as<uint32_t>();
					
					if (environmentComponent["IsActive"])
						envComp.IsActive = environmentComponent["IsActive"].as<bool>();
					
					if (environmentComponent["RenderSkybox"])
						envComp.RenderSkybox = environmentComponent["RenderSkybox"].as<bool>();
					
					if (environmentComponent["UseForLighting"])
						envComp.UseForLighting = environmentComponent["UseForLighting"].as<bool>();
					
					// Load HDRI if path is specified
					if (environmentComponent["HDRIPath"]) {
						std::string hdriPath = environmentComponent["HDRIPath"].as<std::string>();
						if (!hdriPath.empty()) {
							envComp.LoadHDRI(hdriPath);
						}
					}
					
					// Apply environment settings (after loading)
					if (environmentComponent["Intensity"])
						envComp.SetIntensity(environmentComponent["Intensity"].as<float>());
					
					if (environmentComponent["Rotation"])
						envComp.SetRotation(environmentComponent["Rotation"].as<float>());
					
					if (environmentComponent["Tint"])
						envComp.SetTint(environmentComponent["Tint"].as<glm::vec3>());
					
					if (environmentComponent["Blur"])
						envComp.SetBlur(environmentComponent["Blur"].as<float>());
				}
			}
		}
	}
}