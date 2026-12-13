#include "stpch.h"
#include "NodeTypes.h"
#include "NodeTypeHelpers.h"

// Material Output and AOV Output

namespace Lunex::MaterialGraph::NodeTypes {

	using namespace Graph;

	void RegisterOutputNodeTypes(NodeTypeRegistrar& reg) {
		auto& output = reg(MaterialOutput, "Material Output", "Output", kOutput, 170.0f, [](Node& n) {
			n.Inputs = { Implicit("Surface", PinType::Shader), Implicit("Volume", PinType::Shader), Implicit("Displacement", PinType::Vec3) };
			n.Properties["Render Method"] = "Auto";
		});
		output.Unique = true;
		output.Enums = { { "Render Method", { "Auto", "Dithered", "Blended" } } };
		output.Description = "Render Method: Auto blends when the surface uses alpha or transmission; Dithered keeps alpha clip (0.5) in the deferred pass; Blended always uses the sorted transparent pass";
		reg(AOVOutput, "AOV Output", "Output", kOutput, 150.0f, [](Node& n) {
			n.Inputs = { C("Color", glm::vec4(0.0f, 0.0f, 0.0f, 1.0f)), F("Value", 0.0f) };
			n.Properties["Name"] = "";
		}).Description = "Arbitrary output value (render passes). No effect in the realtime viewport.";
	}

}
