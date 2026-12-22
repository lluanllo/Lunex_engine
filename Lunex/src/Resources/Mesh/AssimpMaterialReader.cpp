#include "stpch.h"
#include "AssimpMaterialReader.h"
#include "Log/Log.h"

#include <assimp/material.h>
#include <assimp/GltfMaterial.h>

#include <cmath>

namespace Lunex::AssimpMaterialReader {

	namespace {

		constexpr int kGLNearest = 9728;   // glTF sampler magFilter NEAREST

		float GetFloat(const aiMaterial& m, const char* key, unsigned type, unsigned index, float fallback) {
			ai_real value = 0;
			return m.Get(key, type, index, value) == AI_SUCCESS ? static_cast<float>(value) : fallback;
		}

		glm::vec3 GetColor(const aiMaterial& m, const char* key, unsigned type, unsigned index, const glm::vec3& fallback) {
			aiColor4D value;
			if (m.Get(key, type, index, value) != AI_SUCCESS) return fallback;
			return { value.r, value.g, value.b };
		}

		ModelTexture::Wrap ToWrap(int mode) {
			if (mode == aiTextureMapMode_Clamp || mode == aiTextureMapMode_Decal) return ModelTexture::Wrap::Clamp;
			if (mode == aiTextureMapMode_Mirror) return ModelTexture::Wrap::Mirror;
			return ModelTexture::Wrap::Repeat;
		}

		// glTF KHR_texture_transform, as assimp stores it: scale s, rotation -r, and a translation that moves
		// the rotation to the centre of the texture and the origin to the bottom-left (glTF2Importer.cpp).
		// The glTF values come back exactly; then the transform is re-expressed for the v-up mesh UVs
		// (R(a) = counter-clockwise rotation; glTF's rotation turns its v-down UVs the other way, checked
		// with Khronos' TextureTransformTest):
		//   glTF (v down):  uv' = o + R(-r) S uv
		//   mesh (v = 1-v): uv' = (o.x + s.y sin r, 1 - o.y - s.y cos r) + R(r) S uv
		void ReadGltfTransform(const aiUVTransform& t, ModelTexture& texture) {
			const float r = -static_cast<float>(t.mRotation);
			const glm::vec2 s(t.mScaling.x, t.mScaling.y);
			const float c = std::cos(r), sn = std::sin(r);
			const glm::vec2 offset(
				static_cast<float>(t.mTranslation.x) - 0.5f * s.x * (-c + sn + 1.0f),
				0.5f * s.y * (sn + c - 1.0f) + 1.0f - s.y - static_cast<float>(t.mTranslation.y));
			texture.Scale = s;
			texture.Rotation = r;
			texture.Offset = { offset.x + s.y * sn, 1.0f - offset.y - s.y * c };
		}

		ModelTexture ReadTexture(const aiMaterial& m, aiTextureType type, unsigned slot, bool gltf, const ResolveTexture& resolve) {
			aiString reference;
			if (m.GetTexture(type, slot, &reference) != AI_SUCCESS || reference.length == 0) return {};
			ModelTexture texture;
			texture.Path = resolve(reference.C_Str());
			if (texture.Path.empty()) return {};

			int uvSet = 0;
			if (m.Get(AI_MATKEY_UVWSRC(type, slot), uvSet) == AI_SUCCESS && uvSet > 0) texture.UVSet = static_cast<uint32_t>(uvSet);

			aiUVTransform transform;
			if (m.Get(AI_MATKEY_UVTRANSFORM(type, slot), transform) == AI_SUCCESS) {
				if (gltf) ReadGltfTransform(transform, texture);
				else {   // the other formats: tiling and offset
					texture.Scale = { transform.mScaling.x, transform.mScaling.y };
					texture.Offset = { transform.mTranslation.x, transform.mTranslation.y };
					texture.Rotation = static_cast<float>(transform.mRotation);
				}
			}

			int wrap = 0;
			if (m.Get(AI_MATKEY_MAPPINGMODE_U(type, slot), wrap) == AI_SUCCESS) texture.WrapU = ToWrap(wrap);
			if (m.Get(AI_MATKEY_MAPPINGMODE_V(type, slot), wrap) == AI_SUCCESS) texture.WrapV = ToWrap(wrap);
			int mag = 0;
			if (m.Get(AI_MATKEY_GLTF_MAPPINGFILTER_MAG(type, slot), mag) == AI_SUCCESS) texture.Closest = mag == kGLNearest;
			return texture;
		}

		// The first slot that has a texture
		ModelTexture FirstTexture(const aiMaterial& m, std::initializer_list<aiTextureType> types, bool gltf, const ResolveTexture& resolve) {
			for (aiTextureType type : types)
				if (ModelTexture t = ReadTexture(m, type, 0, gltf, resolve); t.IsSet()) return t;
			return {};
		}

		void ReadGltf(const aiMaterial& m, ModelMaterialData& d, const ResolveTexture& resolve) {
			auto texture = [&](aiTextureType type, unsigned slot) { return ReadTexture(m, type, slot, true, resolve); };

			d.BaseColorTexture = texture(aiTextureType_BASE_COLOR, 0);
			if (!d.BaseColorTexture.IsSet()) d.BaseColorTexture = texture(aiTextureType_DIFFUSE, 0);
			d.MetallicRoughnessTexture = texture(AI_MATKEY_GLTF_PBRMETALLICROUGHNESS_METALLICROUGHNESS_TEXTURE);
			d.Metallic = GetFloat(m, AI_MATKEY_METALLIC_FACTOR, 1.0f);
			d.Roughness = GetFloat(m, AI_MATKEY_ROUGHNESS_FACTOR, 1.0f);

			d.NormalTexture = texture(aiTextureType_NORMALS, 0);
			d.NormalScale = GetFloat(m, AI_MATKEY_GLTF_TEXTURE_SCALE(aiTextureType_NORMALS, 0), 1.0f);
			d.OcclusionTexture = texture(aiTextureType_LIGHTMAP, 0);
			d.OcclusionStrength = GetFloat(m, "$tex.file.strength", aiTextureType_LIGHTMAP, 0, 1.0f);

			d.Emissive = GetColor(m, AI_MATKEY_COLOR_EMISSIVE, glm::vec3(0.0f));
			d.EmissiveStrength = GetFloat(m, AI_MATKEY_EMISSIVE_INTENSITY, 1.0f);
			d.EmissiveTexture = texture(aiTextureType_EMISSIVE, 0);

			aiString alphaMode;
			if (m.Get(AI_MATKEY_GLTF_ALPHAMODE, alphaMode) == AI_SUCCESS) {
				const std::string mode = alphaMode.C_Str();
				d.AlphaMode = mode == "MASK" ? ModelAlphaMode::Mask : mode == "BLEND" ? ModelAlphaMode::Blend : ModelAlphaMode::Opaque;
			}
			d.AlphaCutoff = GetFloat(m, AI_MATKEY_GLTF_ALPHACUTOFF, 0.5f);
			int twoSided = 0;
			if (m.Get(AI_MATKEY_TWOSIDED, twoSided) == AI_SUCCESS) d.DoubleSided = twoSided != 0;
			int shading = 0;
			if (m.Get(AI_MATKEY_SHADING_MODEL, shading) == AI_SUCCESS) d.Unlit = shading == aiShadingMode_Unlit;

			d.IOR = GetFloat(m, AI_MATKEY_REFRACTI, 1.5f);

			// KHR_materials_pbrSpecularGlossiness (archived): diffuse + glossiness, read as a dielectric
			ai_real glossiness = 0, specular = 0;
			if (m.Get(AI_MATKEY_GLOSSINESS_FACTOR, glossiness) == AI_SUCCESS) {
				aiColor4D diffuse;
				if (m.Get(AI_MATKEY_COLOR_DIFFUSE, diffuse) == AI_SUCCESS) d.BaseColor = { diffuse.r, diffuse.g, diffuse.b, diffuse.a };
				d.Metallic = 0.0f;
				d.Roughness = 1.0f - static_cast<float>(glossiness);
				d.RoughnessTexture = texture(aiTextureType_SPECULAR, 0);
				d.RoughnessFromGlossiness = d.RoughnessTexture.IsSet();
				LNX_LOG_WARN("Material '{0}' uses the specular-glossiness workflow: imported as a dielectric (diffuse + 1 - glossiness)", d.Name);
			}
			else if (m.Get(AI_MATKEY_SPECULAR_FACTOR, specular) == AI_SUCCESS) {   // KHR_materials_specular
				d.SpecularFactor = static_cast<float>(specular);
				d.SpecularColor = GetColor(m, AI_MATKEY_COLOR_SPECULAR, glm::vec3(1.0f));
				d.SpecularTexture = texture(aiTextureType_SPECULAR, 0);
				d.SpecularColorTexture = texture(aiTextureType_SPECULAR, 1);
			}

			d.Transmission = GetFloat(m, AI_MATKEY_TRANSMISSION_FACTOR, 0.0f);
			d.TransmissionTexture = texture(AI_MATKEY_TRANSMISSION_TEXTURE);
			d.Thickness = GetFloat(m, AI_MATKEY_VOLUME_THICKNESS_FACTOR, 0.0f);
			const float distance = GetFloat(m, AI_MATKEY_VOLUME_ATTENUATION_DISTANCE, 0.0f);
			d.AttenuationDistance = (distance > 0.0f && distance < 1e30f) ? distance : 0.0f;
			d.AttenuationColor = GetColor(m, AI_MATKEY_VOLUME_ATTENUATION_COLOR, glm::vec3(1.0f));

			d.Clearcoat = GetFloat(m, AI_MATKEY_CLEARCOAT_FACTOR, 0.0f);
			d.ClearcoatTexture = texture(AI_MATKEY_CLEARCOAT_TEXTURE);
			d.ClearcoatRoughness = GetFloat(m, AI_MATKEY_CLEARCOAT_ROUGHNESS_FACTOR, 0.0f);
			d.ClearcoatRoughnessTexture = texture(AI_MATKEY_CLEARCOAT_ROUGHNESS_TEXTURE);
			d.ClearcoatNormalTexture = texture(AI_MATKEY_CLEARCOAT_NORMAL_TEXTURE);

			d.SheenColor = GetColor(m, AI_MATKEY_SHEEN_COLOR_FACTOR, glm::vec3(0.0f));
			d.SheenColorTexture = texture(AI_MATKEY_SHEEN_COLOR_TEXTURE);
			d.SheenRoughness = GetFloat(m, AI_MATKEY_SHEEN_ROUGHNESS_FACTOR, 0.0f);
			d.SheenRoughnessTexture = texture(AI_MATKEY_SHEEN_ROUGHNESS_TEXTURE);

			d.Anisotropy = GetFloat(m, AI_MATKEY_ANISOTROPY_FACTOR, 0.0f);
#ifdef AI_MATKEY_ANISOTROPY_TEXTURE   // assimp 5.4+ (Linux distributions may ship older ones)
			d.AnisotropyRotation = GetFloat(m, AI_MATKEY_ANISOTROPY_ROTATION, 0.0f);
			d.AnisotropyTexture = texture(AI_MATKEY_ANISOTROPY_TEXTURE);
#endif
		}

		// FBX, OBJ, DAE...: the maps they name, the PBR factors when the exporter wrote them
		void ReadOther(const aiMaterial& m, ModelMaterialData& d, const ResolveTexture& resolve) {
			auto first = [&](std::initializer_list<aiTextureType> types) { return FirstTexture(m, types, false, resolve); };

			d.BaseColorTexture = first({ aiTextureType_BASE_COLOR, aiTextureType_DIFFUSE });
			d.Metallic = GetFloat(m, AI_MATKEY_METALLIC_FACTOR, 0.0f);
			d.Roughness = GetFloat(m, AI_MATKEY_ROUGHNESS_FACTOR, 0.5f);
			d.MetallicTexture = first({ aiTextureType_METALNESS });
			d.RoughnessTexture = first({ aiTextureType_DIFFUSE_ROUGHNESS });
			d.NormalTexture = first({ aiTextureType_NORMALS, aiTextureType_NORMAL_CAMERA, aiTextureType_HEIGHT });
			d.OcclusionTexture = first({ aiTextureType_AMBIENT_OCCLUSION, aiTextureType_LIGHTMAP, aiTextureType_AMBIENT });

			d.Emissive = GetColor(m, AI_MATKEY_COLOR_EMISSIVE, glm::vec3(0.0f));
			d.EmissiveStrength = GetFloat(m, AI_MATKEY_EMISSIVE_INTENSITY, 1.0f);
			d.EmissiveTexture = first({ aiTextureType_EMISSION_COLOR, aiTextureType_EMISSIVE });
			if (d.EmissiveTexture.IsSet() && d.Emissive == glm::vec3(0.0f)) d.Emissive = glm::vec3(1.0f);   // a map alone means "glows"

			const float opacity = GetFloat(m, AI_MATKEY_OPACITY, 1.0f);
			if (opacity > 0.0f && opacity < 1.0f) {   // some exporters write 0 for "unset"
				d.BaseColor.a = opacity;
				d.AlphaMode = ModelAlphaMode::Blend;
			}
			int twoSided = 0;
			if (m.Get(AI_MATKEY_TWOSIDED, twoSided) == AI_SUCCESS) d.DoubleSided = twoSided != 0;
		}

	}

	ModelMaterialData Read(const aiMaterial& material, bool gltf, const ResolveTexture& resolve) {
		ModelMaterialData d;
		aiString name;
		if (material.Get(AI_MATKEY_NAME, name) == AI_SUCCESS) d.Name = name.C_Str();

		aiColor4D base(1.0f, 1.0f, 1.0f, 1.0f);
		if (material.Get(AI_MATKEY_BASE_COLOR, base) == AI_SUCCESS || material.Get(AI_MATKEY_COLOR_DIFFUSE, base) == AI_SUCCESS)
			d.BaseColor = { base.r, base.g, base.b, base.a };
		if (!gltf && d.BaseColor.a <= 0.0f) d.BaseColor.a = 1.0f;   // exporters that leave it at 0

		if (gltf) ReadGltf(material, d, resolve);
		else ReadOther(material, d, resolve);

		const ModelTexture* textures[] = { &d.BaseColorTexture, &d.MetallicRoughnessTexture, &d.NormalTexture, &d.OcclusionTexture, &d.EmissiveTexture,
			&d.SpecularTexture, &d.SpecularColorTexture, &d.TransmissionTexture, &d.ClearcoatTexture, &d.ClearcoatRoughnessTexture,
			&d.ClearcoatNormalTexture, &d.SheenColorTexture, &d.SheenRoughnessTexture, &d.AnisotropyTexture };
		for (const ModelTexture* t : textures)
			if (t->IsSet() && t->UVSet > 1)
				LNX_LOG_WARN("Material '{0}': {1} reads UV set {2}; meshes keep the first two, so it uses the first", d.Name, t->Path, t->UVSet);
		return d;
	}

}
