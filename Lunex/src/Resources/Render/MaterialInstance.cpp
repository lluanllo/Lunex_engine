#include "stpch.h"
#include "MaterialInstance.h"
#include "Renderer/Texture.h"
#include "Log/Log.h"

namespace Lunex {

	MaterialInstance::MaterialInstance(Ref<MaterialAsset> baseAsset)
		: m_BaseAsset(baseAsset)
	{
		LNX_CORE_ASSERT(baseAsset, "MaterialInstance - Base asset cannot be null");
	}

	Ref<MaterialInstance> MaterialInstance::Create(const std::filesystem::path& assetPath) {
		Ref<MaterialAsset> asset = MaterialAsset::LoadFromFile(assetPath);
		if (!asset) {
			LNX_LOG_ERROR("MaterialInstance::Create - Failed to load MaterialAsset from: {0}", assetPath.string());
			return nullptr;
		}
		return CreateRef<MaterialInstance>(asset);
	}

	Ref<MaterialInstance> MaterialInstance::Create(Ref<MaterialAsset> baseAsset) {
		if (!baseAsset) {
			LNX_LOG_ERROR("MaterialInstance::Create - Base asset is null");
			return nullptr;
		}
		return CreateRef<MaterialInstance>(baseAsset);
	}

	Ref<MaterialInstance> MaterialInstance::Clone() const {
		auto clone = CreateRef<MaterialInstance>(m_BaseAsset);
		
		clone->m_Own = m_Own;
		
		return clone;
	}

	void MaterialInstance::SetBaseAsset(Ref<MaterialAsset> asset) {
		LNX_CORE_ASSERT(asset, "MaterialInstance::SetBaseAsset - Asset cannot be null");
		m_BaseAsset = asset;
		ResetOverrides();
	}

	void MaterialInstance::ResetOverrides() {
		m_Own = {};
	}

	bool MaterialInstance::Values::Any() const {
		return Albedo || Metallic || Roughness || Specular || EmissionColor || EmissionIntensity || NormalIntensity ||
			MetallicMultiplier || RoughnessMultiplier || SpecularMultiplier || AOMultiplier || !Parameters.empty();
	}

	void MaterialInstance::ClearGraphParameter(const std::string& name) {
		m_Own.Parameters.erase(name);
		// The sockets that the setters below write in both places
		if (name == "Base Color") m_Own.Albedo.reset();
		else if (name == "Metallic") m_Own.Metallic.reset();
		else if (name == "Roughness") m_Own.Roughness.reset();
		else if (name == "Specular") m_Own.Specular.reset();
		else if (name == "Emission Color") m_Own.EmissionColor.reset();
		else if (name == "Emission Strength") m_Own.EmissionIntensity.reset();
	}

	glm::vec4 MaterialInstance::GetAlbedo() const {
		return m_Own.Albedo.value_or(m_BaseAsset->GetAlbedo());
	}

	void MaterialInstance::SetAlbedo(const glm::vec4& color, bool asOverride) {
		if (asOverride) {
			m_Own.Albedo = color;
			m_Own.Parameters["Base Color"] = color;   // node materials: Principled socket override
		} else {
			m_BaseAsset->SetAlbedo(color);
		}
	}

	float MaterialInstance::GetMetallic() const {
		return m_Own.Metallic.value_or(m_BaseAsset->GetMetallic());
	}

	void MaterialInstance::SetMetallic(float metallic, bool asOverride) {
		if (asOverride) {
			m_Own.Metallic = metallic;
			m_Own.Parameters["Metallic"] = glm::vec4(metallic);
		} else {
			m_BaseAsset->SetMetallic(metallic);
		}
	}

	float MaterialInstance::GetRoughness() const {
		return m_Own.Roughness.value_or(m_BaseAsset->GetRoughness());
	}

	void MaterialInstance::SetRoughness(float roughness, bool asOverride) {
		if (asOverride) {
			m_Own.Roughness = roughness;
			m_Own.Parameters["Roughness"] = glm::vec4(roughness);
		} else {
			m_BaseAsset->SetRoughness(roughness);
		}
	}

	float MaterialInstance::GetSpecular() const {
		return m_Own.Specular.value_or(m_BaseAsset->GetSpecular());
	}

	void MaterialInstance::SetSpecular(float specular, bool asOverride) {
		if (asOverride) {
			m_Own.Specular = specular;
			m_Own.Parameters["Specular"] = glm::vec4(specular);
		} else {
			m_BaseAsset->SetSpecular(specular);
		}
	}

	glm::vec3 MaterialInstance::GetEmissionColor() const {
		return m_Own.EmissionColor.value_or(m_BaseAsset->GetEmissionColor());
	}

	void MaterialInstance::SetEmissionColor(const glm::vec3& color, bool asOverride) {
		if (asOverride) {
			m_Own.EmissionColor = color;
			m_Own.Parameters["Emission Color"] = glm::vec4(color, 1.0f);
		} else {
			m_BaseAsset->SetEmissionColor(color);
		}
	}

	float MaterialInstance::GetEmissionIntensity() const {
		return m_Own.EmissionIntensity.value_or(m_BaseAsset->GetEmissionIntensity());
	}

	void MaterialInstance::SetEmissionIntensity(float intensity, bool asOverride) {
		if (asOverride) {
			m_Own.EmissionIntensity = intensity;
			m_Own.Parameters["Emission Strength"] = glm::vec4(intensity);
		} else {
			m_BaseAsset->SetEmissionIntensity(intensity);
		}
	}

	float MaterialInstance::GetNormalIntensity() const {
		return m_Own.NormalIntensity.value_or(m_BaseAsset->GetNormalIntensity());
	}

	void MaterialInstance::SetNormalIntensity(float intensity, bool asOverride) {
		if (asOverride) {
			m_Own.NormalIntensity = intensity;
		} else {
			m_BaseAsset->SetNormalIntensity(intensity);
		}
	}

	float MaterialInstance::GetMetallicMultiplier() const {
		return m_Own.MetallicMultiplier.value_or(m_BaseAsset->GetMetallicMultiplier());
	}

	void MaterialInstance::SetMetallicMultiplier(float multiplier, bool asOverride) {
		if (asOverride) {
			m_Own.MetallicMultiplier = multiplier;
		} else {
			m_BaseAsset->SetMetallicMultiplier(multiplier);
		}
	}

	float MaterialInstance::GetRoughnessMultiplier() const {
		return m_Own.RoughnessMultiplier.value_or(m_BaseAsset->GetRoughnessMultiplier());
	}

	void MaterialInstance::SetRoughnessMultiplier(float multiplier, bool asOverride) {
		if (asOverride) {
			m_Own.RoughnessMultiplier = multiplier;
		} else {
			m_BaseAsset->SetRoughnessMultiplier(multiplier);
		}
	}

	float MaterialInstance::GetSpecularMultiplier() const {
		return m_Own.SpecularMultiplier.value_or(m_BaseAsset->GetSpecularMultiplier());
	}

	void MaterialInstance::SetSpecularMultiplier(float multiplier, bool asOverride) {
		if (asOverride) {
			m_Own.SpecularMultiplier = multiplier;
		} else {
			m_BaseAsset->SetSpecularMultiplier(multiplier);
		}
	}

	float MaterialInstance::GetAOMultiplier() const {
		return m_Own.AOMultiplier.value_or(m_BaseAsset->GetAOMultiplier());
	}

	void MaterialInstance::SetAOMultiplier(float multiplier, bool asOverride) {
		if (asOverride) {
			m_Own.AOMultiplier = multiplier;
		} else {
			m_BaseAsset->SetAOMultiplier(multiplier);
		}
	}

	MaterialAsset::MaterialUniformData MaterialInstance::GetUniformData() const {
		MaterialAsset::MaterialUniformData data;
		memset(&data, 0, sizeof(data));

		data.Albedo = GetAlbedo();
		data.Metallic = GetMetallic();
		data.Roughness = GetRoughness();
		data.Specular = GetSpecular();
		data.EmissionIntensity = GetEmissionIntensity();
		data.EmissionColor = GetEmissionColor();
		data.NormalIntensity = GetNormalIntensity();

		data.UseAlbedoMap = HasAlbedoMap() ? 1 : 0;
		data.UseNormalMap = HasNormalMap() ? 1 : 0;
		data.UseMetallicMap = HasMetallicMap() ? 1 : 0;
		data.UseRoughnessMap = HasRoughnessMap() ? 1 : 0;
		data.UseSpecularMap = HasSpecularMap() ? 1 : 0;
		data.UseEmissionMap = HasEmissionMap() ? 1 : 0;
		data.UseAOMap = HasAOMap() ? 1 : 0;
		data._padding = 0.0f;

		data.SubsurfaceColorAmount = glm::vec4(m_BaseAsset->GetSubsurfaceColor(), m_BaseAsset->GetSubsurfaceAmount());
		data.UVTilingOffset = glm::vec4(m_BaseAsset->GetUVTiling(), m_BaseAsset->GetUVOffset());

		data.MetallicMultiplier = GetMetallicMultiplier();
		data.RoughnessMultiplier = GetRoughnessMultiplier();
		data.SpecularMultiplier = GetSpecularMultiplier();
		data.AOMultiplier = GetAOMultiplier();

		// Detail normals (from base asset)
		const auto& details = GetDetailNormalMaps();
		data.DetailNormalCount = static_cast<int>(std::min(details.size(), (size_t)MaterialAsset::MAX_DETAIL_NORMALS));
		for (int i = 0; i < data.DetailNormalCount; ++i) {
			data.DetailNormalIntensities[i] = details[i].Intensity;
			data.DetailNormalTilingX[i] = details[i].TilingX;
			data.DetailNormalTilingY[i] = details[i].TilingY;
		}

		// Layered texture (from base asset)
		if (HasLayeredTexture()) {
			const auto& config = GetLayeredTextureConfig();
			data.UseLayeredTexture = 1;
			data.LayeredMetallicChannel = static_cast<int>(config.MetallicChannel);
			data.LayeredRoughnessChannel = static_cast<int>(config.RoughnessChannel);
			data.LayeredAOChannel = static_cast<int>(config.AOChannel);
			data.LayeredUseMetallic = config.UseForMetallic ? 1 : 0;
			data.LayeredUseRoughness = config.UseForRoughness ? 1 : 0;
			data.LayeredUseAO = config.UseForAO ? 1 : 0;
		} else {
			data.UseLayeredTexture = 0;
		}

		return data;
	}

	void MaterialInstance::BindTextures() const {
		// Bind or unbind each texture slot to prevent texture bleeding between draws
		if (auto albedoMap = GetAlbedoMap()) albedoMap->Bind(0);
		else Texture2D::UnbindSlot(0);
		
		if (auto normalMap = GetNormalMap()) normalMap->Bind(1);
		else Texture2D::UnbindSlot(1);
		
		if (auto metallicMap = GetMetallicMap()) metallicMap->Bind(2);
		else Texture2D::UnbindSlot(2);
		
		if (auto roughnessMap = GetRoughnessMap()) roughnessMap->Bind(3);
		else Texture2D::UnbindSlot(3);
		
		if (auto specularMap = GetSpecularMap()) specularMap->Bind(4);
		else Texture2D::UnbindSlot(4);
		
		if (auto emissionMap = GetEmissionMap()) emissionMap->Bind(5);
		else Texture2D::UnbindSlot(5);
		
		if (auto aoMap = GetAOMap()) aoMap->Bind(6);
		else Texture2D::UnbindSlot(6);

		// Layered texture at slot 7
		if (HasLayeredTexture()) {
			auto layeredTex = GetLayeredTextureConfig().Texture;
			if (layeredTex) layeredTex->Bind(7);
			else Texture2D::UnbindSlot(7);
		} else {
			Texture2D::UnbindSlot(7);
		}

		// Detail normals at slots 12-15
		const auto& details = GetDetailNormalMaps();
		for (uint32_t i = 0; i < MaterialAsset::MAX_DETAIL_NORMALS; ++i) {
			if (i < details.size() && details[i].Texture) {
				details[i].Texture->Bind(12 + i);
			} else {
				Texture2D::UnbindSlot(12 + i);
			}
		}
	}

} // namespace Lunex
