#pragma once

/**
 * @file Field.h
 * @brief Fields: values computed per element of a geometry (Blender's fields, Houdini's VEX
 * per point). A node like Position or Random Value does not hold numbers; it describes how to
 * compute them, and the node that uses the field (Set Position, Instance on Points...) evaluates
 * it on its own geometry and domain.
 *
 * A constant is a field too (single value): every number socket carries a FieldPtr.
 */

#include "Geometry/Data/GeometrySet.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Lunex::Geo {

	// Where a field is evaluated: which elements, of which geometry
	struct FieldContext {
		const GeometrySet* Geometry = nullptr;
		Component Owner = Component::Mesh;
		Domain On = Domain::Point;
		size_t Size = 0;

		static FieldContext Of(const GeometrySet& geometry, Component owner, Domain domain) {
			return { &geometry, owner, domain, geometry.DomainSize(owner, domain) };
		}
		// Values of a stored array of the context geometry seen from this domain (null when missing)
		bool ReadAttribute(const std::string& name, Array& out) const;
	};

	class Field {
	public:
		explicit Field(DataType type) : m_Type(type) {}
		virtual ~Field() = default;
		DataType Type() const { return m_Type; }
		virtual bool IsConstant() const { return false; }
		// Size elements of the context, as the field's type
		virtual Array Evaluate(const FieldContext& context) const = 0;

	private:
		DataType m_Type;
	};

	using FieldPtr = std::shared_ptr<const Field>;

	class ConstantField : public Field {
	public:
		explicit ConstantField(const Scalar& value) : Field(value.Type), m_Value(value) {}
		bool IsConstant() const override { return true; }
		const Scalar& Value() const { return m_Value; }
		Array Evaluate(const FieldContext& context) const override { return FilledArray(m_Value, context.Size); }

	private:
		Scalar m_Value;
	};

	// Built-in inputs and named attributes of the evaluated geometry
	class InputField : public Field {
	public:
		enum class Kind { Position, Normal, Index, ID, Radius, Named };
		InputField(Kind kind, DataType type, std::string name = {}) : Field(type), m_Kind(kind), m_Name(std::move(name)) {}
		Array Evaluate(const FieldContext& context) const override;

	private:
		Kind m_Kind;
		std::string m_Name;
	};

	// An operation on input fields, element by element. `Compute` gets the inputs evaluated (as
	// the types it asked for) and fills `out` (sized, of the field type).
	class FunctionField : public Field {
	public:
		using Compute = std::function<void(const std::vector<Array>& inputs, Array& out, size_t size)>;
		FunctionField(DataType type, std::vector<FieldPtr> inputs, std::vector<DataType> inputTypes, Compute compute)
			: Field(type), m_Inputs(std::move(inputs)), m_InputTypes(std::move(inputTypes)), m_Compute(std::move(compute)) {}
		Array Evaluate(const FieldContext& context) const override;

	private:
		std::vector<FieldPtr> m_Inputs;
		std::vector<DataType> m_InputTypes;
		Compute m_Compute;
	};

	// Values computed from the context geometry itself (face area, spline parameter...)
	class ContextField : public Field {
	public:
		using Compute = std::function<Array(const FieldContext& context)>;
		ContextField(DataType type, Compute compute) : Field(type), m_Compute(std::move(compute)) {}
		Array Evaluate(const FieldContext& context) const override {
			if (!context.Geometry) return MakeArray(Type(), context.Size);
			return Convert(m_Compute(context), Type());
		}

	private:
		Compute m_Compute;
	};

	// A field evaluated on another domain and brought to the context's (Evaluate on Domain node)
	class DomainField : public Field {
	public:
		DomainField(FieldPtr field, Domain domain) : Field(field->Type()), m_Field(std::move(field)), m_Domain(domain) {}
		Array Evaluate(const FieldContext& context) const override;

	private:
		FieldPtr m_Field;
		Domain m_Domain;
	};

	// ----- Helpers -----

	FieldPtr Constant(const Scalar& value);
	inline FieldPtr Constant(float v) { return Constant(Scalar::Float(v)); }
	inline FieldPtr Constant(const glm::vec3& v) { return Constant(Scalar::Vector(v)); }
	FieldPtr PositionField();
	FieldPtr NormalField();
	FieldPtr IndexField();
	FieldPtr IDField();

	// Element-wise operation: constant inputs fold into a constant field right away
	FieldPtr MakeFunction(DataType type, std::vector<FieldPtr> inputs, std::vector<DataType> inputTypes, FunctionField::Compute compute);

	// Typed element-wise helpers: f(a), f(a, b), f(a, b, c) on the element types of the DataTypes
	template<DataType Out, DataType A, typename Fn>
	FieldPtr Map1(FieldPtr a, Fn fn) {
		return MakeFunction(Out, { std::move(a) }, { A }, [fn](const std::vector<Array>& in, Array& out, size_t n) {
			const auto& va = Values<A>(in[0]);
			auto& o = Values<Out>(out);
			for (size_t i = 0; i < n; i++) o[i] = fn(va[i]);
		});
	}
	template<DataType Out, DataType A, DataType B, typename Fn>
	FieldPtr Map2(FieldPtr a, FieldPtr b, Fn fn) {
		return MakeFunction(Out, { std::move(a), std::move(b) }, { A, B }, [fn](const std::vector<Array>& in, Array& out, size_t n) {
			const auto& va = Values<A>(in[0]);
			const auto& vb = Values<B>(in[1]);
			auto& o = Values<Out>(out);
			for (size_t i = 0; i < n; i++) o[i] = fn(va[i], vb[i]);
		});
	}
	template<DataType Out, DataType A, DataType B, DataType C, typename Fn>
	FieldPtr Map3(FieldPtr a, FieldPtr b, FieldPtr c, Fn fn) {
		return MakeFunction(Out, { std::move(a), std::move(b), std::move(c) }, { A, B, C }, [fn](const std::vector<Array>& in, Array& out, size_t n) {
			const auto& va = Values<A>(in[0]);
			const auto& vb = Values<B>(in[1]);
			const auto& vc = Values<C>(in[2]);
			auto& o = Values<Out>(out);
			for (size_t i = 0; i < n; i++) o[i] = fn(va[i], vb[i], vc[i]);
		});
	}

	// Evaluate as `type` on the context (converted)
	Array EvaluateAs(const FieldPtr& field, const FieldContext& context, DataType type);
	// The value of a field that does not depend on a geometry (constant, or evaluated once)
	Scalar EvaluateSingle(const FieldPtr& field);
	// Indices of the elements where a Bool field is true
	std::vector<int> Selected(const FieldPtr& selection, const FieldContext& context);

}
