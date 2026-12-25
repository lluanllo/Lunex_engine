#include "stpch.h"
#include "SerializationCheck.h"

#include "ComponentSerializer.h"
#include "Scene/Components.h"
#include "Scene/Scene.h"
#include "Scene/SceneSerializer.h"

#include <yaml-cpp/yaml.h>

#include <cmath>
#include <optional>

namespace Lunex::SerializationCheck {

	namespace {
		// The way to a value: keys of maps and indices of lists, as text
		using Path = std::vector<std::string>;

		std::string Join(const Path& path) {
			std::string out;
			for (const std::string& part : path) out += (out.empty() ? "" : ".") + part;
			return out;
		}

		void Collect(const YAML::Node& node, Path& path, std::vector<Path>& out) {
			if (node.IsScalar()) { out.push_back(path); return; }
			size_t index = 0;
			for (const auto& child : node) {
				path.push_back(node.IsMap() ? child.first.as<std::string>() : std::to_string(index++));
				Collect(node.IsMap() ? child.second : static_cast<const YAML::Node&>(child), path, out);
				path.pop_back();
			}
		}

		YAML::Node At(YAML::Node node, const Path& path) {
			for (const std::string& part : path) {
				if (!node.IsDefined() || node.IsScalar() || node.IsNull()) return YAML::Node(YAML::NodeType::Undefined);
				node.reset(node.IsSequence() ? node[static_cast<size_t>(std::stoul(part))] : node[part]);
			}
			return node;
		}

		std::optional<double> Number(const std::string& text) {
			char* end = nullptr;
			const double value = std::strtod(text.c_str(), &end);
			if (text.empty() || end != text.c_str() + text.size()) return std::nullopt;
			return value;
		}

		bool Same(const std::string& a, const std::string& b) {
			if (a == b) return true;
			const auto x = Number(a), y = Number(b);
			return x && y && std::abs(*x - *y) <= 1e-4 * std::max(1.0, std::abs(*x));
		}

		// Another value of the same kind
		std::string Changed(const std::string& value) {
			if (value == "true") return "false";
			if (value == "false") return "true";
			if (const auto number = Number(value)) {
				if (value.find_first_of(".eEn") != std::string::npos) return std::to_string(*number * 0.5 + 0.125);
				return value.size() > 9 ? value.substr(0, value.size() - 1) + (value.back() == '1' ? "2" : "1") : std::to_string(static_cast<long long>(*number) + 1);
			}
			return value + "x";
		}

		std::string Write(const ComponentSerializer& component, Entity entity) {
			YAML::Emitter out;
			out << YAML::BeginMap;
			component.Write(out, entity);
			out << YAML::EndMap;
			return out.c_str();
		}

		// `data` read into an entity of its own and written again
		YAML::Node Through(const ComponentSerializer& component, const YAML::Node& data) {
			Ref<Scene> scene = CreateRef<Scene>();
			Entity entity = scene->CreateEntity("Check");
			component.Read(data, entity);
			return component.ShouldWrite(entity) ? YAML::Load(Write(component, entity)) : YAML::Node();
		}

		void Compare(const YAML::Node& before, const YAML::Node& after, Path& path, const std::string& who, std::vector<std::string>& findings) {
			if (before.IsScalar()) {
				const std::string text = after.IsDefined() && after.IsScalar() ? after.Scalar() : "(nothing)";
				if (!Same(before.Scalar(), text)) findings.push_back(who + " " + Join(path) + ": " + before.Scalar() + " came back as " + text);
				return;
			}
			size_t index = 0;
			for (const auto& child : before) {
				path.push_back(before.IsMap() ? child.first.as<std::string>() : std::to_string(index++));
				const Path one{ path.back() };
				Compare(before.IsMap() ? child.second : static_cast<const YAML::Node&>(child), At(after, one), path, who, findings);
				path.pop_back();
			}
		}
	}

	Report Components() {
		Report report;
		for (const ComponentSerializer& component : ComponentSerializers::All()) {
			YAML::Node defaults;
			try { defaults = Through(component, YAML::Load("{}")); }
			catch (const std::exception& e) {
				report.Findings.push_back(component.Key + ": a file without its values is not read (" + e.what() + ")");
				continue;
			}
			if (!defaults.IsMap()) continue;   // nothing to write for an entity that only has this

			std::vector<Path> paths;
			Path path;
			Collect(defaults, path, paths);
			for (const Path& where : paths) {
				report.Checked++;
				const std::string before = At(defaults, where).Scalar(), wanted = Changed(before);
				YAML::Node data = YAML::Clone(defaults);
				At(data, where) = wanted;
				std::string found;
				try {
					const YAML::Node result = At(Through(component, data), where);
					found = result.IsDefined() && result.IsScalar() ? result.Scalar() : "(nothing)";
				}
				catch (const std::exception& e) { found = std::string("error: ") + e.what(); }
				if (!Same(found, wanted)) report.Findings.push_back(component.Key + "." + Join(where) + ": " + wanted + " came back as " + found + " (default " + before + ")");
			}
		}
		return report;
	}

	Report Entities(const Ref<Scene>& scene) {
		Report report;
		YAML::Emitter all;
		all << YAML::BeginMap << YAML::Key << "Entities" << YAML::Value << YAML::BeginSeq;
		std::vector<std::pair<UUID, std::string>> before;
		for (auto id : scene->GetAllEntitiesWith<IDComponent>()) {
			Entity entity{ id, scene.get() };
			before.push_back({ entity.GetUUID(), SceneSerializer::EntityToText(entity) });
			all << YAML::Load(before.back().second);
		}
		all << YAML::EndSeq << YAML::EndMap;

		Ref<Scene> copy = CreateRef<Scene>();
		if (!SceneSerializer::DeserializeEntities(copy, all.c_str())) report.Findings.push_back("the entities could not be read back");
		for (const auto& [id, text] : before) {
			report.Checked++;
			Entity entity = copy->GetEntityByUUID(id);
			const YAML::Node data = YAML::Load(text);
			const std::string name = data["TagComponent"] ? data["TagComponent"]["Tag"].as<std::string>() : std::to_string(static_cast<uint64_t>(id));
			if (!entity) { report.Findings.push_back(name + ": not in the copy"); continue; }
			Path path;
			Compare(data, YAML::Load(SceneSerializer::EntityToText(entity)), path, name, report.Findings);
		}
		// And in the same order: a scene that is saved, opened and saved again must be the same file
		report.Checked++;
		std::vector<UUID> after;
		for (auto id : copy->GetAllEntitiesWith<IDComponent>()) after.push_back(Entity{ id, copy.get() }.GetUUID());
		std::reverse(after.begin(), after.end());   // (read in the order of `before`, a view gives the last one first)
		if (!std::equal(before.begin(), before.end(), after.begin(), after.end(), [](const auto& a, UUID b) { return a.first == b; }))
			report.Findings.push_back("the entities come back in another order");
		return report;
	}

}
