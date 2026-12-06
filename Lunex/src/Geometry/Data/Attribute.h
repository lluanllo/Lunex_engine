#pragma once

/**
 * @file Attribute.h
 * @brief Typed per-element values of a geometry (Blender attributes): one array per name and domain.
 *
 * Five value types, the ones the nodes compute with. Every type converts to every other (float
 * splats to vectors, vectors average to floats, colors keep alpha), so a node can read any array
 * as the type it needs.
 */

#include <glm/glm.hpp>

#include <cstdint>
#include <map>
#include <string>
#include <variant>
#include <vector>

namespace Lunex::Geo {

	// Where the values of an attribute live
	enum class Domain : uint8_t { Point, Face, Corner, Curve, Instance };
	enum class DataType : uint8_t { Float, Int, Bool, Vector, Color };

	const char* DomainName(Domain domain);
	const char* DataTypeName(DataType type);

	// One value of any type: Float / Int / Bool in x, Vector in xyz, Color in rgba
	struct Scalar {
		DataType Type = DataType::Float;
		glm::vec4 V{ 0.0f };

		static Scalar Float(float v) { return { DataType::Float, glm::vec4(v, 0.0f, 0.0f, 0.0f) }; }
		static Scalar Int(int v) { return { DataType::Int, glm::vec4(static_cast<float>(v), 0.0f, 0.0f, 0.0f) }; }
		static Scalar Bool(bool v) { return { DataType::Bool, glm::vec4(v ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f) }; }
		static Scalar Vector(const glm::vec3& v) { return { DataType::Vector, glm::vec4(v, 0.0f) }; }
		static Scalar Color(const glm::vec4& v) { return { DataType::Color, v }; }

		// The value as another type (same rules as the arrays)
		Scalar As(DataType type) const;
		float AsFloat() const { return As(DataType::Float).V.x; }
		int AsInt() const { return static_cast<int>(As(DataType::Int).V.x); }
		bool AsBool() const { return As(DataType::Bool).V.x != 0.0f; }
		glm::vec3 AsVector() const { return glm::vec3(As(DataType::Vector).V); }
		glm::vec4 AsColor() const { return As(DataType::Color).V; }
	};

	using Array = std::variant<std::vector<float>, std::vector<int32_t>, std::vector<uint8_t>, std::vector<glm::vec3>, std::vector<glm::vec4>>;

	// The C++ element type of each DataType
	template<DataType T> struct Element;
	template<> struct Element<DataType::Float> { using Type = float; };
	template<> struct Element<DataType::Int> { using Type = int32_t; };
	template<> struct Element<DataType::Bool> { using Type = uint8_t; };
	template<> struct Element<DataType::Vector> { using Type = glm::vec3; };
	template<> struct Element<DataType::Color> { using Type = glm::vec4; };

	DataType TypeOf(const Array& array);
	size_t SizeOf(const Array& array);
	Array MakeArray(DataType type, size_t size);
	// Every element set to `value` (converted)
	Array FilledArray(const Scalar& value, size_t size);
	// The array as another type (a copy; the same array when the type matches)
	Array Convert(const Array& array, DataType type);
	Scalar ValueAt(const Array& array, size_t index);
	void SetValue(Array& array, size_t index, const Scalar& value);

	// Elements picked by index (duplicates allowed): deleting, duplicating, splitting
	Array Gather(const Array& array, const std::vector<int>& indices);
	// A new element between two existing ones: A + (B - A) * T. Integers and booleans take the
	// nearer one
	struct Lerp {
		int A = 0, B = 0;
		float T = 0.0f;
	};
	Array Interpolate(const Array& array, const std::vector<Lerp>& samples);

	// `b` after `a` (b converted to a's type)
	void AppendArray(Array& a, const Array& b);
	void ResizeArray(Array& array, size_t size);

	// Typed access: the vector of an array that has that type
	template<DataType T> std::vector<typename Element<T>::Type>& Values(Array& a) { return std::get<std::vector<typename Element<T>::Type>>(a); }
	template<DataType T> const std::vector<typename Element<T>::Type>& Values(const Array& a) { return std::get<std::vector<typename Element<T>::Type>>(a); }

	// The named arrays of one domain (all the same size, kept by the owner)
	class AttributeSet {
	public:
		bool Has(const std::string& name) const { return m_Arrays.count(name) != 0; }
		const Array* Find(const std::string& name) const;
		Array* Find(const std::string& name);
		void Set(const std::string& name, Array array) { m_Arrays[name] = std::move(array); }
		void Remove(const std::string& name) { m_Arrays.erase(name); }
		const std::map<std::string, Array>& All() const { return m_Arrays; }
		bool Empty() const { return m_Arrays.empty(); }

		void Resize(size_t size);
		AttributeSet Gather(const std::vector<int>& indices) const;
		AttributeSet Interpolate(const std::vector<Lerp>& samples) const;
		// Appends `other` (size `otherSize`) to this set (size `size`): missing arrays filled with zeros
		void Append(const AttributeSet& other, size_t size, size_t otherSize);

	private:
		std::map<std::string, Array> m_Arrays;
	};

}
