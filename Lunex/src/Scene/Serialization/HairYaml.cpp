#include "stpch.h"
#include "HairYaml.h"

#include "YamlFields.h"
#include "Project/Project.h"
#include "Scene/Components/HairComponent.h"

namespace Lunex::HairYaml {

	void WriteStyle(YAML::Emitter& out, const Nature::HairStyle& style) {
		Nature::HairStyle c = style;
		c.Source = Project::StoredAssetPath(c.Source);
		YamlFields::WriteEnum(out, "Shape", c.Is);
		if (c.Locks > 0) YamlFields::WriteEnum(out, "LockIs", c.LockIs);
		LNX_HAIR_FIELDS(LNX_YAML_WRITE_FIELD)
		if (c.Groom && !c.Groom->Guides.empty()) out << YAML::Key << "Groom" << YAML::Value << c.Groom->Encoded();
	}

	void ReadStyle(const YAML::Node& node, Nature::HairStyle& c, const char* who) {
		const char* kName = who;
		YamlFields::ReadEnum(node, "Shape", c.Is);
		if (node["LockIs"]) YamlFields::ReadEnum(node, "LockIs", c.LockIs);
		LNX_HAIR_FIELDS(LNX_YAML_READ_FIELD)
		if (const YAML::Node groom = node["Groom"]; groom && groom.IsScalar()) {
			auto combed = std::make_shared<Nature::HairGroom>();
			if (Nature::HairGroom::Decode(groom.Scalar(), *combed)) c.Groom = std::move(combed);
			else LNX_LOG_WARN("{0}: its combing cannot be read, it grows as its settings say", who);
		}
	}

	void WritePhysics(YAML::Emitter& out, const Nature::HairPhysics& p) {
		out << YAML::BeginMap;
		out << YAML::Key << "On" << YAML::Value << p.On << YAML::Key << "Strands" << YAML::Value << p.Strands << YAML::Key << "Joints" << YAML::Value << p.Joints;
		out << YAML::Key << "Stiffness" << YAML::Value << p.Stiffness << YAML::Key << "Damping" << YAML::Value << p.Damping << YAML::Key << "Gravity" << YAML::Value << p.Gravity;
		out << YAML::Key << "Wind" << YAML::Value << p.Wind << YAML::Key << "Collide" << YAML::Value << p.Collide;
		out << YAML::Key << "Follow" << YAML::Value << p.Follow << YAML::Key << "Together" << YAML::Value << p.Together << YAML::Key << "HoldRoot" << YAML::Value << p.HoldRoot << YAML::Key << "HoldTip" << YAML::Value << p.HoldTip;
		if (!p.HoldGroup.empty()) out << YAML::Key << "HoldGroup" << YAML::Value << p.HoldGroup << YAML::Key << "HoldInvert" << YAML::Value << p.HoldInvert;
		out << YAML::EndMap;
	}

	void ReadPhysics(const YAML::Node& node, Nature::HairPhysics& p, const char* who) {
		if (!node || !node.IsMap()) return;
		YamlFields::Read(node, "On", p.On, who);
		YamlFields::Read(node, "Strands", p.Strands, who);
		YamlFields::Read(node, "Joints", p.Joints, who);
		YamlFields::Read(node, "Stiffness", p.Stiffness, who);
		YamlFields::Read(node, "Damping", p.Damping, who);
		YamlFields::Read(node, "Gravity", p.Gravity, who);
		YamlFields::Read(node, "Wind", p.Wind, who);
		YamlFields::Read(node, "Collide", p.Collide, who);
		YamlFields::Read(node, "Follow", p.Follow, who);
		YamlFields::Read(node, "Together", p.Together, who);
		YamlFields::Read(node, "HoldRoot", p.HoldRoot, who);
		YamlFields::Read(node, "HoldTip", p.HoldTip, who);
		YamlFields::Read(node, "HoldGroup", p.HoldGroup, who);
		YamlFields::Read(node, "HoldInvert", p.HoldInvert, who);
	}

}
