#include "stpch.h"
#include "Attribute.h"

#include <type_traits>

namespace Lunex::Geo {

	const char* DomainName(Domain domain) {
		switch (domain) {
			case Domain::Point: return "Point";
			case Domain::Face: return "Face";
			case Domain::Corner: return "Face Corner";
			case Domain::Curve: return "Spline";
			case Domain::Instance: return "Instance";
		}
		return "?";
	}

	const char* DataTypeName(DataType type) {
		switch (type) {
			case DataType::Float: return "Float";
			case DataType::Int: return "Integer";
			case DataType::Bool: return "Boolean";
			case DataType::Vector: return "Vector";
			case DataType::Color: return "Color";
		}
		return "?";
	}

	namespace {
		// Element <-> Scalar
		Scalar ToScalar(float v) { return Scalar::Float(v); }
		Scalar ToScalar(int32_t v) { return Scalar::Int(v); }
		Scalar ToScalar(uint8_t v) { return Scalar::Bool(v != 0); }
		Scalar ToScalar(const glm::vec3& v) { return Scalar::Vector(v); }
		Scalar ToScalar(const glm::vec4& v) { return Scalar::Color(v); }

		template<typename T> T FromScalar(const Scalar& s);
		template<> float FromScalar<float>(const Scalar& s) { return s.AsFloat(); }
		template<> int32_t FromScalar<int32_t>(const Scalar& s) { return s.AsInt(); }
		template<> uint8_t FromScalar<uint8_t>(const Scalar& s) { return s.AsBool() ? 1 : 0; }
		template<> glm::vec3 FromScalar<glm::vec3>(const Scalar& s) { return s.AsVector(); }
		template<> glm::vec4 FromScalar<glm::vec4>(const Scalar& s) { return s.AsColor(); }
	}

	Scalar Scalar::As(DataType type) const {
		if (type == Type) return *this;
		// Everything goes through a float or a vector, like Blender's implicit conversions
		float f = V.x;
		glm::vec3 v(V.x);
		switch (Type) {
			case DataType::Float: case DataType::Int: case DataType::Bool: f = V.x; v = glm::vec3(V.x); break;
			case DataType::Vector: f = (V.x + V.y + V.z) / 3.0f; v = glm::vec3(V); break;
			case DataType::Color: f = 0.2126f * V.r + 0.7152f * V.g + 0.0722f * V.b; v = glm::vec3(V); break;
		}
		switch (type) {
			case DataType::Float: return Float(f);
			case DataType::Int: return Int(static_cast<int>(f));
			case DataType::Bool: return Bool(Type == DataType::Vector ? glm::dot(v, v) > 0.0f : f > 0.0f);
			case DataType::Vector: return Vector(v);
			case DataType::Color: return Color(Type == DataType::Float || Type == DataType::Int || Type == DataType::Bool ? glm::vec4(glm::vec3(f), 1.0f) : glm::vec4(v, 1.0f));
		}
		return *this;
	}

	DataType TypeOf(const Array& array) { return static_cast<DataType>(array.index()); }

	size_t SizeOf(const Array& array) { return std::visit([](const auto& v) { return v.size(); }, array); }

	Array MakeArray(DataType type, size_t size) {
		switch (type) {
			case DataType::Float: return std::vector<float>(size, 0.0f);
			case DataType::Int: return std::vector<int32_t>(size, 0);
			case DataType::Bool: return std::vector<uint8_t>(size, 0);
			case DataType::Vector: return std::vector<glm::vec3>(size, glm::vec3(0.0f));
			case DataType::Color: return std::vector<glm::vec4>(size, glm::vec4(0.0f));
		}
		return std::vector<float>(size, 0.0f);
	}

	Array FilledArray(const Scalar& value, size_t size) {
		Array a = MakeArray(value.Type, size);
		std::visit([&](auto& v) { using T = typename std::decay_t<decltype(v)>::value_type; std::fill(v.begin(), v.end(), FromScalar<T>(value)); }, a);
		return a;
	}

	Array Convert(const Array& array, DataType type) {
		if (TypeOf(array) == type) return array;
		const size_t n = SizeOf(array);
		Array out = MakeArray(type, n);
		std::visit([&](const auto& src) {
			std::visit([&](auto& dst) {
				using T = typename std::decay_t<decltype(dst)>::value_type;
				for (size_t i = 0; i < n; i++) dst[i] = FromScalar<T>(ToScalar(src[i]));
			}, out);
		}, array);
		return out;
	}

	Scalar ValueAt(const Array& array, size_t index) {
		return std::visit([&](const auto& v) { return ToScalar(v[index]); }, array);
	}

	void SetValue(Array& array, size_t index, const Scalar& value) {
		std::visit([&](auto& v) { using T = typename std::decay_t<decltype(v)>::value_type; v[index] = FromScalar<T>(value); }, array);
	}

	Array Gather(const Array& array, const std::vector<int>& indices) {
		return std::visit([&](const auto& v) -> Array {
			std::decay_t<decltype(v)> out(indices.size());
			for (size_t i = 0; i < indices.size(); i++) out[i] = v[static_cast<size_t>(indices[i])];
			return out;
		}, array);
	}

	Array Interpolate(const Array& array, const std::vector<Lerp>& samples) {
		return std::visit([&](const auto& v) -> Array {
			using Vector = std::decay_t<decltype(v)>;
			using T = typename Vector::value_type;
			Vector out(samples.size());
			for (size_t i = 0; i < samples.size(); i++) {
				const Lerp& s = samples[i];
				if constexpr (std::is_same_v<T, int32_t> || std::is_same_v<T, uint8_t>) out[i] = s.T < 0.5f ? v[s.A] : v[s.B];
				else out[i] = v[s.A] + (v[s.B] - v[s.A]) * s.T;
			}
			return out;
		}, array);
	}

	void AppendArray(Array& a, const Array& b) {
		const Array converted = Convert(b, TypeOf(a));
		std::visit([&](auto& dst) {
			const auto& src = std::get<std::decay_t<decltype(dst)>>(converted);
			dst.insert(dst.end(), src.begin(), src.end());
		}, a);
	}

	void ResizeArray(Array& array, size_t size) {
		std::visit([&](auto& v) { v.resize(size); }, array);
	}

	// ----- AttributeSet -----

	const Array* AttributeSet::Find(const std::string& name) const {
		auto it = m_Arrays.find(name);
		return it == m_Arrays.end() ? nullptr : &it->second;
	}

	Array* AttributeSet::Find(const std::string& name) {
		auto it = m_Arrays.find(name);
		return it == m_Arrays.end() ? nullptr : &it->second;
	}

	void AttributeSet::Resize(size_t size) {
		for (auto& [name, array] : m_Arrays) ResizeArray(array, size);
	}

	AttributeSet AttributeSet::Gather(const std::vector<int>& indices) const {
		AttributeSet out;
		for (const auto& [name, array] : m_Arrays) out.m_Arrays[name] = Geo::Gather(array, indices);
		return out;
	}

	AttributeSet AttributeSet::Interpolate(const std::vector<Lerp>& samples) const {
		AttributeSet out;
		for (const auto& [name, array] : m_Arrays) out.m_Arrays[name] = Geo::Interpolate(array, samples);
		return out;
	}

	void AttributeSet::Append(const AttributeSet& other, size_t size, size_t otherSize) {
		for (auto& [name, array] : m_Arrays) {
			if (const Array* b = other.Find(name)) AppendArray(array, *b);
			else ResizeArray(array, size + otherSize);
		}
		for (const auto& [name, array] : other.m_Arrays) {
			if (m_Arrays.count(name)) continue;
			Array a = MakeArray(TypeOf(array), size);
			AppendArray(a, array);
			m_Arrays[name] = std::move(a);
		}
	}

}
