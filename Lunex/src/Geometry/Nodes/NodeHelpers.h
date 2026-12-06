#pragma once

/**
 * @file NodeHelpers.h
 * @brief What many geometry node Execs repeat: the Selection socket and evaluating a field on
 * the elements of one component of a geometry.
 */

#include "Geometry/Evaluation/ExecContext.h"
#include "Graph/PinBuilders.h"

#include <type_traits>

namespace Lunex::GeometryNodes::NodeHelpers {

	// Implicit Bool socket, true when nothing is linked
	inline Graph::Pin SelectionPin() {
		Graph::Pin p = Graph::PinBuilders::Implicit("Selection", Graph::PinType::Bool);
		p.DefaultValue = glm::vec4(1.0f);
		return p;
	}

	inline Geo::Array Evaluate(const Geo::GeometrySet& geometry, Geo::Component component, Geo::Domain domain, const Geo::FieldPtr& field, Geo::DataType type) {
		return Geo::EvaluateAs(field, Geo::FieldContext::Of(geometry, component, domain), type);
	}

	inline std::vector<int> Selected(ExecContext& c, const Geo::GeometrySet& geometry, Geo::Component component, Geo::Domain domain) {
		return Geo::Selected(c.Field("Selection"), Geo::FieldContext::Of(geometry, component, domain));
	}

	inline Geo::Array Mask(ExecContext& c, const Geo::GeometrySet& geometry, Geo::Component component, Geo::Domain domain) {
		return Evaluate(geometry, component, domain, c.Field("Selection"), Geo::DataType::Bool);
	}

	// Writes `values` into the named attribute of `set` only where `mask` is set (the rest keep
	// their value; a new attribute starts at zero)
	inline void SetMasked(Geo::AttributeSet& set, const std::string& name, const Geo::Array& values, const Geo::Array& mask, size_t size) {
		const auto& m = Geo::Values<Geo::DataType::Bool>(mask);
		Geo::Array target = set.Find(name) ? Geo::Convert(*set.Find(name), Geo::TypeOf(values)) : Geo::MakeArray(Geo::TypeOf(values), size);
		Geo::ResizeArray(target, size);
		std::visit([&](auto& dst) {
			const auto& src = std::get<std::decay_t<decltype(dst)>>(values);
			for (size_t i = 0; i < size && i < m.size() && i < src.size(); i++)
				if (m[i]) dst[i] = src[i];
		}, target);
		set.Set(name, std::move(target));
	}

}
