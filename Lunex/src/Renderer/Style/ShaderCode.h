#pragma once

/**
 * @file ShaderCode.h
 * @brief A shader written by the user (.lushader): what it is for, its values and its code, read from its text and
 * turned into the GLSL that every renderer inserts in its own shaders. No graphics API.
 *
 *     shader lighting;                                   // surface, lighting, post, or "post hdr" (before tone mapping)
 *     uniform float Steps : range(1, 8) = 3;             // what follows on the line is its help in the inspector
 *     uniform vec3 Shade : color = vec3(0.2, 0.25, 0.5);
 *     uniform sampler2D Paper;
 *     vec3 light(Surface s, LightRay l) { ... }
 *
 * What it declares gets a prefix, so that it cannot collide with the names of the engine.
 */

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace Lunex {

	enum class ShaderKind { Surface = 0, Lighting, Post };

	struct ShaderValue {
		enum class Type { Float = 0, Int, Bool, Vec2, Vec3, Vec4, Texture };
		std::string Name, Help;
		Type Kind = Type::Float;
		glm::vec4 Default{ 0.0f };
		glm::vec2 Range{ 0.0f };            // min == max: none
		bool Color = false;
		int Line = 0;
		int Slot = 0;                       // which value, or which texture
	};

	struct ShaderMessage { int Line = 0; std::string Text; };   // Line: of the file, from 1. 0: of all of it

	class ShaderCode {
	public:
		static constexpr int kMaxValues = 48, kMaxTextures = 4;
		static constexpr int kFirstValue = 16;                          // LnxValues[]: those before are the engine's
		static constexpr const char* kPrefix = "my_";

		static ShaderCode Read(const std::string& text);

		ShaderKind Kind = ShaderKind::Surface;
		bool Hdr = false;                   // Post: before tone mapping
		bool Cutout = false;                // Surface: its Alpha is all or nothing. It is solid: it has shadow, reflections, outline
		std::vector<ShaderValue> Values;    // in the order they are written
		std::vector<ShaderMessage> Errors;  // found while reading it
		uint64_t Hash = 0;                  // of what is compiled: comments, help and defaults are not in it

		bool Valid() const { return Errors.empty(); }
		bool Has(const std::string& function) const;
		bool Uses(const std::string& word) const;   // anywhere in its code
		const ShaderValue* Find(const std::string& name) const;

		// Its values and functions as GLSL, the values read from LnxValues[]. `textures` false: its textures read as white
		std::string Glsl(bool textures = true) const;
		// Of a surface, inside of a material: its values are variables that the material fills before it calls it, its
		// textures those samplers, and every name starts by `prefix` in place of kPrefix ("my12_")
		std::string SurfaceGlsl(const std::string& prefix, const std::vector<std::string>& textures) const;
		// What the renderer needs besides: functions with the names it calls and a define for each one there is
		std::string Defines() const;

		// Errors of the compiler, on the lines of the file and with the names the user gave
		static std::vector<ShaderMessage> ReadLog(const std::string& log);

	private:
		std::string m_Body;                 // without the declarations, same lines, names with prefix
		std::vector<std::string> m_Functions;
	};

}
