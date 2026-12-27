#include "stpch.h"
#include "ComponentSerializerEntries.h"
#include "YamlFields.h"

#include "Scene/Components.h"

namespace Lunex::ComponentSerializers::Entries {

	using YamlFields::Read;

	namespace {
		const char* BodyType2DName(Rigidbody2DComponent::BodyType type) {
			switch (type) {
				case Rigidbody2DComponent::BodyType::Dynamic:   return "Dynamic";
				case Rigidbody2DComponent::BodyType::Kinematic: return "Kinematic";
				default:                                        return "Static";
			}
		}

		Rigidbody2DComponent::BodyType BodyType2DFromName(const std::string& name) {
			if (name == "Dynamic") return Rigidbody2DComponent::BodyType::Dynamic;
			if (name == "Kinematic") return Rigidbody2DComponent::BodyType::Kinematic;
			if (name != "Static") LNX_LOG_WARN("Rigidbody2DComponent: unknown body type '{0}', using Static", name);
			return Rigidbody2DComponent::BodyType::Static;
		}

		// Offset / size and the material of a 2D collider (box and circle share them)
		template<typename Collider>
		void WriteCollider2DMaterial(YAML::Emitter& out, const Collider& c) {
			out << YAML::Key << "Density" << YAML::Value << c.Density;
			out << YAML::Key << "Friction" << YAML::Value << c.Friction;
			out << YAML::Key << "Restitution" << YAML::Value << c.Restitution;
			out << YAML::Key << "RestitutionThreshold" << YAML::Value << c.RestitutionThreshold;
		}

		template<typename Collider>
		void ReadCollider2DMaterial(const YAML::Node& node, Collider& c, const char* name) {
			Read(node, "Density", c.Density, name);
			Read(node, "Friction", c.Friction, name);
			Read(node, "Restitution", c.Restitution, name);
			Read(node, "RestitutionThreshold", c.RestitutionThreshold, name);
		}
	}

	// ---- 2D ----

	ComponentSerializer Rigidbody2D() {
		return ComponentSerializer::For<Rigidbody2DComponent>("Rigidbody2DComponent",
			[](YAML::Emitter& out, const Rigidbody2DComponent& c) {
				out << YAML::Key << "BodyType" << YAML::Value << BodyType2DName(c.Type);
				out << YAML::Key << "FixedRotation" << YAML::Value << c.FixedRotation;
			},
			[](const YAML::Node& node, Entity entity) {
				auto& c = entity.AddComponent<Rigidbody2DComponent>();
				if (node["BodyType"]) c.Type = BodyType2DFromName(node["BodyType"].as<std::string>());
				Read(node, "FixedRotation", c.FixedRotation, "Rigidbody2DComponent");
			});
	}

	ComponentSerializer BoxCollider2D() {
		return ComponentSerializer::For<BoxCollider2DComponent>("BoxCollider2DComponent",
			[](YAML::Emitter& out, const BoxCollider2DComponent& c) {
				out << YAML::Key << "Offset" << YAML::Value << c.Offset;
				out << YAML::Key << "Size" << YAML::Value << c.Size;
				WriteCollider2DMaterial(out, c);
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "BoxCollider2DComponent";
				auto& c = entity.AddComponent<BoxCollider2DComponent>();
				Read(node, "Offset", c.Offset, kName);
				Read(node, "Size", c.Size, kName);
				ReadCollider2DMaterial(node, c, kName);
			});
	}

	ComponentSerializer CircleCollider2D() {
		return ComponentSerializer::For<CircleCollider2DComponent>("CircleCollider2DComponent",
			[](YAML::Emitter& out, const CircleCollider2DComponent& c) {
				out << YAML::Key << "Offset" << YAML::Value << c.Offset;
				out << YAML::Key << "Radius" << YAML::Value << c.Radius;
				WriteCollider2DMaterial(out, c);
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "CircleCollider2DComponent";
				auto& c = entity.AddComponent<CircleCollider2DComponent>();
				Read(node, "Offset", c.Offset, kName);
				Read(node, "Radius", c.Radius, kName);
				ReadCollider2DMaterial(node, c, kName);
			});
	}

	// ---- 3D ----

	ComponentSerializer Rigidbody3D() {
		return ComponentSerializer::For<Rigidbody3DComponent>("Rigidbody3DComponent",
			[](YAML::Emitter& out, const Rigidbody3DComponent& c) {
				YamlFields::WriteEnum(out, "BodyType", c.Type);
				out << YAML::Key << "Mass" << YAML::Value << c.Mass;
				out << YAML::Key << "Friction" << YAML::Value << c.Friction;
				out << YAML::Key << "Restitution" << YAML::Value << c.Restitution;
				out << YAML::Key << "LinearDamping" << YAML::Value << c.LinearDamping;
				out << YAML::Key << "AngularDamping" << YAML::Value << c.AngularDamping;
				out << YAML::Key << "LinearFactor" << YAML::Value << c.LinearFactor;
				out << YAML::Key << "AngularFactor" << YAML::Value << c.AngularFactor;
				out << YAML::Key << "StartVelocity" << YAML::Value << c.StartVelocity;
				out << YAML::Key << "StartSpin" << YAML::Value << c.StartSpin;
				out << YAML::Key << "UseCCD" << YAML::Value << c.UseCCD;
				out << YAML::Key << "CcdMotionThreshold" << YAML::Value << c.CcdMotionThreshold;
				out << YAML::Key << "CcdSweptSphereRadius" << YAML::Value << c.CcdSweptSphereRadius;
				out << YAML::Key << "IsTrigger" << YAML::Value << c.IsTrigger;
				out << YAML::Key << "Layer" << YAML::Value << c.Layer;
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "Rigidbody3DComponent";
				auto& c = entity.AddComponent<Rigidbody3DComponent>();
				YamlFields::ReadEnum(node, "BodyType", c.Type);
				Read(node, "Mass", c.Mass, kName);
				Read(node, "Friction", c.Friction, kName);
				Read(node, "Restitution", c.Restitution, kName);
				Read(node, "LinearDamping", c.LinearDamping, kName);
				Read(node, "AngularDamping", c.AngularDamping, kName);
				Read(node, "LinearFactor", c.LinearFactor, kName);
				Read(node, "AngularFactor", c.AngularFactor, kName);
				Read(node, "StartVelocity", c.StartVelocity, kName);
				Read(node, "StartSpin", c.StartSpin, kName);
				Read(node, "UseCCD", c.UseCCD, kName);
				Read(node, "CcdMotionThreshold", c.CcdMotionThreshold, kName);
				Read(node, "CcdSweptSphereRadius", c.CcdSweptSphereRadius, kName);
				Read(node, "IsTrigger", c.IsTrigger, kName);
				Read(node, "Layer", c.Layer, kName);
			});
	}

	ComponentSerializer BoxCollider3D() {
		return ComponentSerializer::For<BoxCollider3DComponent>("BoxCollider3DComponent",
			[](YAML::Emitter& out, const BoxCollider3DComponent& c) {
				out << YAML::Key << "HalfExtents" << YAML::Value << c.HalfExtents;
				out << YAML::Key << "Offset" << YAML::Value << c.Offset;
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "BoxCollider3DComponent";
				auto& c = entity.AddComponent<BoxCollider3DComponent>();
				Read(node, "HalfExtents", c.HalfExtents, kName);
				Read(node, "Offset", c.Offset, kName);
			});
	}

	ComponentSerializer SphereCollider3D() {
		return ComponentSerializer::For<SphereCollider3DComponent>("SphereCollider3DComponent",
			[](YAML::Emitter& out, const SphereCollider3DComponent& c) {
				out << YAML::Key << "Radius" << YAML::Value << c.Radius;
				out << YAML::Key << "Offset" << YAML::Value << c.Offset;
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "SphereCollider3DComponent";
				auto& c = entity.AddComponent<SphereCollider3DComponent>();
				Read(node, "Radius", c.Radius, kName);
				Read(node, "Offset", c.Offset, kName);
			});
	}

	ComponentSerializer CapsuleCollider3D() {
		return ComponentSerializer::For<CapsuleCollider3DComponent>("CapsuleCollider3DComponent",
			[](YAML::Emitter& out, const CapsuleCollider3DComponent& c) {
				out << YAML::Key << "Radius" << YAML::Value << c.Radius;
				out << YAML::Key << "Height" << YAML::Value << c.Height;
				out << YAML::Key << "Offset" << YAML::Value << c.Offset;
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "CapsuleCollider3DComponent";
				auto& c = entity.AddComponent<CapsuleCollider3DComponent>();
				Read(node, "Radius", c.Radius, kName);
				Read(node, "Height", c.Height, kName);
				Read(node, "Offset", c.Offset, kName);
			});
	}

	ComponentSerializer MeshCollider3D() {
		return ComponentSerializer::For<MeshCollider3DComponent>("MeshCollider3DComponent",
			[](YAML::Emitter& out, const MeshCollider3DComponent& c) {
				YamlFields::WriteEnum(out, "Type", c.Type);
				out << YAML::Key << "UseEntityMesh" << YAML::Value << c.UseEntityMesh;
			},
			[](const YAML::Node& node, Entity entity) {
				auto& c = entity.AddComponent<MeshCollider3DComponent>();
				YamlFields::ReadEnum(node, "Type", c.Type);
				Read(node, "UseEntityMesh", c.UseEntityMesh, "MeshCollider3DComponent");
			});
	}

	ComponentSerializer CylinderCollider3D() {
		return ComponentSerializer::For<CylinderCollider3DComponent>("CylinderCollider3DComponent",
			[](YAML::Emitter& out, const CylinderCollider3DComponent& c) {
				out << YAML::Key << "HalfExtents" << YAML::Value << c.HalfExtents;
				out << YAML::Key << "Offset" << YAML::Value << c.Offset;
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "CylinderCollider3DComponent";
				auto& c = entity.AddComponent<CylinderCollider3DComponent>();
				Read(node, "HalfExtents", c.HalfExtents, kName);
				Read(node, "Offset", c.Offset, kName);
			});
	}

	ComponentSerializer ConeCollider3D() {
		return ComponentSerializer::For<ConeCollider3DComponent>("ConeCollider3DComponent",
			[](YAML::Emitter& out, const ConeCollider3DComponent& c) {
				out << YAML::Key << "Radius" << YAML::Value << c.Radius;
				out << YAML::Key << "Height" << YAML::Value << c.Height;
				out << YAML::Key << "Offset" << YAML::Value << c.Offset;
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "ConeCollider3DComponent";
				auto& c = entity.AddComponent<ConeCollider3DComponent>();
				Read(node, "Radius", c.Radius, kName);
				Read(node, "Height", c.Height, kName);
				Read(node, "Offset", c.Offset, kName);
			});
	}

	ComponentSerializer CharacterController3D() {
		return ComponentSerializer::For<CharacterController3DComponent>("CharacterController3DComponent",
			[](YAML::Emitter& out, const CharacterController3DComponent& c) {
				out << YAML::Key << "Radius" << YAML::Value << c.Radius;
				out << YAML::Key << "Height" << YAML::Value << c.Height;
				out << YAML::Key << "StepHeight" << YAML::Value << c.StepHeight;
				out << YAML::Key << "MaxSlopeAngle" << YAML::Value << c.MaxSlopeAngle;
				out << YAML::Key << "MoveSpeed" << YAML::Value << c.MoveSpeed;
				out << YAML::Key << "JumpForce" << YAML::Value << c.JumpForce;
				out << YAML::Key << "GravityScale" << YAML::Value << c.GravityScale;
				out << YAML::Key << "SkinWidth" << YAML::Value << c.SkinWidth;
				out << YAML::Key << "GroundAcceleration" << YAML::Value << c.GroundAcceleration;
				out << YAML::Key << "AirAcceleration" << YAML::Value << c.AirAcceleration;
				out << YAML::Key << "PushMass" << YAML::Value << c.PushMass;
				out << YAML::Key << "CoyoteTime" << YAML::Value << c.CoyoteTime;
				out << YAML::Key << "Floats" << YAML::Value << c.Floats;
				out << YAML::Key << "SwimSpeed" << YAML::Value << c.SwimSpeed;
				out << YAML::Key << "Layer" << YAML::Value << c.Layer;
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "CharacterController3DComponent";
				auto& c = entity.AddComponent<CharacterController3DComponent>();
				Read(node, "Radius", c.Radius, kName);
				Read(node, "Height", c.Height, kName);
				Read(node, "StepHeight", c.StepHeight, kName);
				Read(node, "MaxSlopeAngle", c.MaxSlopeAngle, kName);
				Read(node, "MoveSpeed", c.MoveSpeed, kName);
				Read(node, "JumpForce", c.JumpForce, kName);
				Read(node, "GravityScale", c.GravityScale, kName);
				Read(node, "SkinWidth", c.SkinWidth, kName);
				Read(node, "GroundAcceleration", c.GroundAcceleration, kName);
				Read(node, "AirAcceleration", c.AirAcceleration, kName);
				Read(node, "PushMass", c.PushMass, kName);
				Read(node, "CoyoteTime", c.CoyoteTime, kName);
				Read(node, "Floats", c.Floats, kName);
				Read(node, "SwimSpeed", c.SwimSpeed, kName);
				Read(node, "Layer", c.Layer, kName);
			});
	}

	// ---- Soft bodies and constraints ----

	ComponentSerializer Cloth() {
		return ComponentSerializer::For<ClothComponent>("ClothComponent",
			[](YAML::Emitter& out, const ClothComponent& c) {
				LNX_CLOTH_FIELDS(LNX_YAML_WRITE_FIELD)
				YamlFields::WriteEnum(out, "Pins", c.Pins);
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "ClothComponent";
				auto& c = entity.AddOrReplaceComponent<ClothComponent>();
				LNX_CLOTH_FIELDS(LNX_YAML_READ_FIELD)
				YamlFields::ReadEnum(node, "Pins", c.Pins);
			});
	}

	ComponentSerializer Cable() {
		return ComponentSerializer::For<CableComponent>("CableComponent",
			[](YAML::Emitter& out, const CableComponent& c) { LNX_CABLE_FIELDS(LNX_YAML_WRITE_FIELD) },
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "CableComponent";
				auto& c = entity.AddOrReplaceComponent<CableComponent>();
				LNX_CABLE_FIELDS(LNX_YAML_READ_FIELD)
			});
	}

	ComponentSerializer Destructible() {
		return ComponentSerializer::For<DestructibleComponent>("DestructibleComponent",
			[](YAML::Emitter& out, const DestructibleComponent& c) {
				LNX_DESTRUCTIBLE_FIELDS(LNX_YAML_WRITE_FIELD)
				out << YAML::Key << "Pattern" << YAML::Value << static_cast<int>(c.Pattern);
				out << YAML::Key << "HeldBy" << YAML::Value << static_cast<int>(c.HeldBy);
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "DestructibleComponent";
				auto& c = entity.AddOrReplaceComponent<DestructibleComponent>();
				LNX_DESTRUCTIBLE_FIELDS(LNX_YAML_READ_FIELD)
				YamlFields::ReadEnum(node, "Pattern", c.Pattern);
				YamlFields::ReadEnum(node, "HeldBy", c.HeldBy);
			});
	}

	ComponentSerializer Water() {
		return ComponentSerializer::For<WaterComponent>("WaterComponent",
			[](YAML::Emitter& out, const WaterComponent& c) {
				YamlFields::WriteEnum(out, "Kind", c.Kind);
				LNX_WATER_FIELDS(LNX_YAML_WRITE_FIELD)
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "WaterComponent";
				auto& c = entity.AddOrReplaceComponent<WaterComponent>();
				c.Sound = 0.0f;   // (scenes from before it had one sound as they did)
				YamlFields::ReadEnum(node, "Kind", c.Kind);
				LNX_WATER_FIELDS(LNX_YAML_READ_FIELD)
			});
	}

	ComponentSerializer Field() {
		return ComponentSerializer::For<ForceFieldComponent>("ForceFieldComponent",
			[](YAML::Emitter& out, const ForceFieldComponent& c) {
				YamlFields::WriteEnum(out, "Kind", c.Kind);
				YamlFields::WriteEnum(out, "Area", c.Area);
				LNX_FORCE_FIELD_FIELDS(LNX_YAML_WRITE_FIELD)
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "ForceFieldComponent";
				auto& c = entity.AddOrReplaceComponent<ForceFieldComponent>();
				YamlFields::ReadEnum(node, "Kind", c.Kind);
				YamlFields::ReadEnum(node, "Area", c.Area);
				LNX_FORCE_FIELD_FIELDS(LNX_YAML_READ_FIELD)
			});
	}

	ComponentSerializer LooseGround() {
		return ComponentSerializer::For<LooseGroundComponent>("LooseGroundComponent",
			[](YAML::Emitter& out, const LooseGroundComponent& c) {
				YamlFields::WriteEnum(out, "Kind", c.Kind);
				LNX_LOOSE_GROUND_FIELDS(LNX_YAML_WRITE_FIELD)
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "LooseGroundComponent";
				auto& c = entity.AddOrReplaceComponent<LooseGroundComponent>();
				YamlFields::ReadEnum(node, "Kind", c.Kind);
				LNX_LOOSE_GROUND_FIELDS(LNX_YAML_READ_FIELD)
				if (!node["Lumps"]) {   // (saved before it had them)
					LooseGroundComponent like;
					ApplyLooseGroundPreset(like, LooseGroundPresetLike(c));
					c.Lumps = like.Lumps;
					c.LumpSize = like.LumpSize;
					c.LumpsStay = like.LumpsStay;
				}
				if (!node["Drifts"]) {
					LooseGroundComponent like;
					ApplyLooseGroundPreset(like, LooseGroundPresetLike(c));
					c.WindFrom = like.WindFrom;
					c.Drifts = like.Drifts;
				}
			});
	}

	ComponentSerializer SoftBody() {
		return ComponentSerializer::For<SoftBodyComponent>("SoftBodyComponent",
			[](YAML::Emitter& out, const SoftBodyComponent& c) {
				LNX_SOFT_BODY_FIELDS(LNX_YAML_WRITE_FIELD)
				YamlFields::WriteEnum(out, "Attached", c.Attached);
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "SoftBodyComponent";
				auto& c = entity.AddOrReplaceComponent<SoftBodyComponent>();
				LNX_SOFT_BODY_FIELDS(LNX_YAML_READ_FIELD)
				YamlFields::ReadEnum(node, "Attached", c.Attached);
			});
	}

	ComponentSerializer Ragdoll() {
		return ComponentSerializer::For<RagdollComponent>("RagdollComponent",
			[](YAML::Emitter& out, const RagdollComponent& c) {
				LNX_RAGDOLL_FIELDS(LNX_YAML_WRITE_FIELD)
				if (!c.Bones.empty()) {
					out << YAML::Key << "Bones" << YAML::Value << YAML::BeginSeq;
					for (const auto& bone : c.Bones) {
						out << YAML::BeginMap;
						out << YAML::Key << "Name" << YAML::Value << bone.Name;
						out << YAML::Key << "Radius" << YAML::Value << bone.Radius;
						out << YAML::Key << "SwingLimit" << YAML::Value << bone.SwingLimit;
						out << YAML::Key << "TwistLimit" << YAML::Value << bone.TwistLimit;
						out << YAML::Key << "Joint" << YAML::Value << static_cast<int>(bone.Joint);
						out << YAML::EndMap;
					}
					out << YAML::EndSeq;
				}
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "RagdollComponent";
				auto& c = entity.AddOrReplaceComponent<RagdollComponent>();
				LNX_RAGDOLL_FIELDS(LNX_YAML_READ_FIELD)
				if (auto bones = node["Bones"]; bones && bones.IsSequence())
					for (auto item : bones) {
						RagdollBone bone;
						bone.Name = item["Name"].as<std::string>("");
						bone.Radius = item["Radius"].as<float>(0.0f);
						bone.SwingLimit = item["SwingLimit"].as<float>(-1.0f);
						bone.TwistLimit = item["TwistLimit"].as<float>(-1.0f);
						bone.Joint = static_cast<RagdollJoint>(std::clamp(item["Joint"].as<int>(0), 0, 2));
						if (!bone.Name.empty()) c.Bones.push_back(bone);
					}
			});
	}

	ComponentSerializer Joint() {
		return ComponentSerializer::For<JointComponent>("JointComponent",
			[](YAML::Emitter& out, const JointComponent& c) {
				LNX_JOINT_FIELDS(LNX_YAML_WRITE_FIELD)
				YamlFields::WriteEnum(out, "Type", c.Type);
			},
			[](const YAML::Node& node, Entity entity) {
				constexpr const char* kName = "JointComponent";
				auto& c = entity.AddOrReplaceComponent<JointComponent>();
				LNX_JOINT_FIELDS(LNX_YAML_READ_FIELD)
				YamlFields::ReadEnum(node, "Type", c.Type);
			});
	}

}
