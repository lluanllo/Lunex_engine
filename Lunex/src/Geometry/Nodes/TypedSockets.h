#pragma once

/**
 * @file TypedSockets.h
 * @brief The drop-downs many geometry nodes share. "Data Type" (Switch, Random Value, Store
 * Named Attribute...): one socket per type, named "<base> <type>" and labeled "<base>", of which
 * only the selected type is shown (the pattern of the material Mix node). "Domain": where the
 * values live.
 */

#include "Geometry/Data/Attribute.h"
#include "Graph/NodeGraph.h"
#include "Graph/PinBuilders.h"

#include <string>
#include <vector>

namespace Lunex::GeometryNodes::TypedSockets {

	struct SocketType {
		const char* Name;          // drop-down entry and socket suffix
		Geo::DataType Data;
		Graph::PinType Pin;
	};

	// Float, Integer, Boolean, Vector, Color
	inline const std::vector<SocketType>& FieldTypes() {
		static const std::vector<SocketType> types = {
			{ "Float", Geo::DataType::Float, Graph::PinType::Float },
			{ "Integer", Geo::DataType::Int, Graph::PinType::Int },
			{ "Boolean", Geo::DataType::Bool, Graph::PinType::Bool },
			{ "Vector", Geo::DataType::Vector, Graph::PinType::Vec3 },
			{ "Color", Geo::DataType::Color, Graph::PinType::Color },
		};
		return types;
	}

	// The field types plus Geometry, String and Material (Switch, Index Switch...)
	inline const std::vector<SocketType>& AllTypes() {
		static const std::vector<SocketType> types = [] {
			std::vector<SocketType> all = FieldTypes();
			all.push_back({ "Geometry", Geo::DataType::Float, Graph::PinType::Geometry });
			all.push_back({ "String", Geo::DataType::Float, Graph::PinType::String });
			all.push_back({ "Material", Geo::DataType::Float, Graph::PinType::Material });
			return all;
		}();
		return types;
	}
	inline bool IsField(const SocketType& type) { return type.Pin != Graph::PinType::Geometry && type.Pin != Graph::PinType::String && type.Pin != Graph::PinType::Material; }

	inline std::vector<std::string> Names(const std::vector<SocketType>& types) {
		std::vector<std::string> names;
		for (const SocketType& t : types) names.push_back(t.Name);
		return names;
	}

	inline const SocketType& Find(const std::string& name) {
		for (const SocketType& t : AllTypes()) if (name == t.Name) return t;
		return AllTypes().front();
	}

	inline std::string Typed(const char* base, const SocketType& type) { return std::string(base) + " " + type.Name; }
	inline std::string Typed(const char* base, const std::string& type) { return std::string(base) + " " + type; }

	// One input per type, all labeled `base`; `value` is the default (each pin keeps its components)
	inline void AddInputs(std::vector<Graph::Pin>& pins, const char* base, const std::vector<SocketType>& types, const glm::vec4& value = glm::vec4(0.0f)) {
		for (const SocketType& t : types) {
			const std::string name = Typed(base, t);
			Graph::Pin pin = Graph::PinBuilders::In(name.c_str(), t.Pin, t.Pin == Graph::PinType::Color && value == glm::vec4(0.0f) ? glm::vec4(0.0f, 0.0f, 0.0f, 1.0f) : value);
			pin.HideValue = t.Pin == Graph::PinType::Geometry;
			pins.push_back(Graph::PinBuilders::Labeled(pin, base));
		}
	}
	inline void AddOutputs(std::vector<Graph::Pin>& pins, const char* base, const std::vector<SocketType>& types) {
		for (const SocketType& t : types) {
			const std::string name = Typed(base, t);
			pins.push_back(Graph::PinBuilders::Labeled(Graph::PinBuilders::Out(name.c_str(), t.Pin), base));
		}
	}

	// A typed socket is shown when its suffix is the type selected in `property`; others always
	inline bool Visible(const Graph::Node& node, const Graph::Pin& pin, const char* property = "Data Type", const char* fallback = "Float") {
		const std::string selected = Graph::PinBuilders::Prop(node, property, fallback);
		for (const SocketType& t : AllTypes()) {
			const std::string suffix = std::string(" ") + t.Name;
			if (pin.Name.size() > suffix.size() && pin.Name.compare(pin.Name.size() - suffix.size(), suffix.size(), suffix) == 0)
				return selected == t.Name;
		}
		return true;
	}

	inline const std::vector<std::string>& DomainNames() {
		static const std::vector<std::string> names = { "Point", "Face", "Face Corner", "Spline", "Instance" };
		return names;
	}
	inline Geo::Domain DomainFromName(const std::string& name) {
		if (name == "Face") return Geo::Domain::Face;
		if (name == "Face Corner") return Geo::Domain::Corner;
		if (name == "Spline") return Geo::Domain::Curve;
		if (name == "Instance") return Geo::Domain::Instance;
		return Geo::Domain::Point;
	}

}
