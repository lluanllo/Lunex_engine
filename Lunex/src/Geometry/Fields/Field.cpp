#include "stpch.h"
#include "Field.h"

namespace Lunex::Geo {

	namespace {
		// The stored array of a component + its domain, by name
		const Array* FindStored(const GeometrySet& g, Component owner, const std::string& name, Domain& domain) {
			auto find = [&](const AttributeSet* set, Domain d) -> const Array* {
				if (!set) return nullptr;
				const Array* a = set->Find(name);
				if (a) domain = d;
				return a;
			};
			switch (owner) {
				case Component::Mesh:
					if (!g.Mesh()) return nullptr;
					if (const Array* a = find(&g.Mesh()->PointAttributes, Domain::Point)) return a;
					if (const Array* a = find(&g.Mesh()->FaceAttributes, Domain::Face)) return a;
					return find(&g.Mesh()->CornerAttributes, Domain::Corner);
				case Component::Points:
					return g.Points() ? find(&g.Points()->Attributes, Domain::Point) : nullptr;
				case Component::Curves:
					if (!g.CurvesData()) return nullptr;
					if (const Array* a = find(&g.CurvesData()->PointAttributes, Domain::Point)) return a;
					return find(&g.CurvesData()->CurveAttributes, Domain::Curve);
				case Component::Instances:
					return g.InstancesData() ? find(&g.InstancesData()->Attributes, Domain::Instance) : nullptr;
			}
			return nullptr;
		}

		// Brings values of `from` to the context domain
		Array AdaptTo(const FieldContext& c, const Array& values, Domain from) {
			if (from == c.On) return values;
			if (c.Owner == Component::Mesh && c.Geometry->Mesh()) return c.Geometry->Mesh()->Adapt(values, from, c.On);
			if (c.Owner == Component::Curves && c.Geometry->CurvesData()) return c.Geometry->CurvesData()->Adapt(values, from, c.On);
			return MakeArray(TypeOf(values), c.Size);
		}

		Array Positions(const FieldContext& c) {
			const GeometrySet& g = *c.Geometry;
			switch (c.Owner) {
				case Component::Mesh: return g.Mesh() ? AdaptTo(c, g.Mesh()->Positions, Domain::Point) : MakeArray(DataType::Vector, c.Size);
				case Component::Points: return g.Points() ? Array(g.Points()->Positions) : MakeArray(DataType::Vector, c.Size);
				case Component::Curves: return g.CurvesData() ? AdaptTo(c, g.CurvesData()->Positions, Domain::Point) : MakeArray(DataType::Vector, c.Size);
				case Component::Instances: {
					std::vector<glm::vec3> p;
					if (g.InstancesData()) for (const glm::mat4& t : g.InstancesData()->Transforms) p.push_back(glm::vec3(t[3]));
					return p;
				}
			}
			return MakeArray(DataType::Vector, c.Size);
		}

		Array Normals(const FieldContext& c) {
			const GeometrySet& g = *c.Geometry;
			if (c.Owner == Component::Mesh && g.Mesh()) {
				if (c.On == Domain::Point) return g.Mesh()->PointNormals();
				const Array faces = g.Mesh()->FaceNormals();
				return c.On == Domain::Face ? faces : g.Mesh()->Adapt(faces, Domain::Face, c.On);
			}
			if (c.Owner == Component::Curves && g.CurvesData()) return AdaptTo(c, g.CurvesData()->Normals(), Domain::Point);
			// Points scattered on a surface keep its normal ("normal"); otherwise up (Y)
			Array stored;
			if (c.Owner == Component::Points && c.ReadAttribute("normal", stored)) return Convert(stored, DataType::Vector);
			return FilledArray(Scalar::Vector(glm::vec3(0.0f, 1.0f, 0.0f)), c.Size);
		}
	}

	bool FieldContext::ReadAttribute(const std::string& name, Array& out) const {
		if (!Geometry) return false;
		Domain domain = On;
		const Array* stored = FindStored(*Geometry, Owner, name, domain);
		if (!stored) return false;
		out = AdaptTo(*this, *stored, domain);
		return true;
	}

	Array InputField::Evaluate(const FieldContext& c) const {
		if (!c.Geometry) return MakeArray(Type(), c.Size);
		switch (m_Kind) {
			case Kind::Position: return Positions(c);
			case Kind::Normal: return Normals(c);
			case Kind::Index: {
				std::vector<int32_t> index(c.Size);
				for (size_t i = 0; i < c.Size; i++) index[i] = static_cast<int32_t>(i);
				return index;
			}
			case Kind::ID: {
				Array id;
				if (c.ReadAttribute("id", id)) return Convert(id, DataType::Int);
				std::vector<int32_t> index(c.Size);   // no stored ids: the index
				for (size_t i = 0; i < c.Size; i++) index[i] = static_cast<int32_t>(i);
				return index;
			}
			case Kind::Radius: {
				Array radius;
				if (c.ReadAttribute("radius", radius)) return Convert(radius, DataType::Float);
				return FilledArray(Scalar::Float(c.Owner == Component::Points ? 0.05f : 1.0f), c.Size);
			}
			case Kind::Named: {
				Array values;
				if (c.ReadAttribute(m_Name, values)) return Convert(values, Type());
				return MakeArray(Type(), c.Size);
			}
		}
		return MakeArray(Type(), c.Size);
	}

	Array FunctionField::Evaluate(const FieldContext& c) const {
		std::vector<Array> inputs;
		inputs.reserve(m_Inputs.size());
		for (size_t i = 0; i < m_Inputs.size(); i++) inputs.push_back(EvaluateAs(m_Inputs[i], c, m_InputTypes[i]));
		Array out = MakeArray(Type(), c.Size);
		m_Compute(inputs, out, c.Size);
		return out;
	}

	Array DomainField::Evaluate(const FieldContext& c) const {
		if (!c.Geometry || c.On == m_Domain) return m_Field->Evaluate(c);
		const FieldContext source = FieldContext::Of(*c.Geometry, c.Owner, m_Domain);
		const Array values = m_Field->Evaluate(source);
		return AdaptTo(c, values, m_Domain);
	}

	FieldPtr Constant(const Scalar& value) { return std::make_shared<ConstantField>(value); }
	FieldPtr PositionField() { static FieldPtr f = std::make_shared<InputField>(InputField::Kind::Position, DataType::Vector); return f; }
	FieldPtr NormalField() { static FieldPtr f = std::make_shared<InputField>(InputField::Kind::Normal, DataType::Vector); return f; }
	FieldPtr IndexField() { static FieldPtr f = std::make_shared<InputField>(InputField::Kind::Index, DataType::Int); return f; }
	FieldPtr IDField() { static FieldPtr f = std::make_shared<InputField>(InputField::Kind::ID, DataType::Int); return f; }

	FieldPtr MakeFunction(DataType type, std::vector<FieldPtr> inputs, std::vector<DataType> inputTypes, FunctionField::Compute compute) {
		bool constant = true;
		for (const FieldPtr& f : inputs) constant &= f->IsConstant();
		auto field = std::make_shared<FunctionField>(type, std::move(inputs), std::move(inputTypes), std::move(compute));
		if (!constant) return field;
		FieldContext one;
		one.Size = 1;
		return Constant(ValueAt(field->Evaluate(one), 0));
	}

	Array EvaluateAs(const FieldPtr& field, const FieldContext& context, DataType type) {
		if (const auto* constant = dynamic_cast<const ConstantField*>(field.get())) return FilledArray(constant->Value().As(type), context.Size);
		return Convert(field->Evaluate(context), type);
	}

	Scalar EvaluateSingle(const FieldPtr& field) {
		if (const auto* constant = dynamic_cast<const ConstantField*>(field.get())) return constant->Value();
		FieldContext one;
		one.Size = 1;
		return ValueAt(field->Evaluate(one), 0);
	}

	std::vector<int> Selected(const FieldPtr& selection, const FieldContext& context) {
		std::vector<int> indices;
		const Array mask = EvaluateAs(selection, context, DataType::Bool);
		const auto& m = Values<DataType::Bool>(mask);
		indices.reserve(m.size());
		for (size_t i = 0; i < m.size(); i++) if (m[i]) indices.push_back(static_cast<int>(i));
		return indices;
	}

}
