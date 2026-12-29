#include "stpch.h"
#include "Texture.h"
#include "RHI/RHIDevice.h"
#include "RHI/RHI.h"
#include "Log/Log.h"
#include "Textures/TextureDiskCache.h"
#include "Textures/TextureLibrary.h"

#include "stb_image.h"

#include <glm/gtc/packing.hpp>

#include <algorithm>
#include <filesystem>
#include <limits>

namespace Lunex {

	// ============================================================================
	// TEXTURE2D IMPLEMENTATION (uses RHI directly)
	// ============================================================================
	
	Texture2D::Texture2D(uint32_t width, uint32_t height)
		: m_Width(width), m_Height(height), m_IsLoaded(true)
	{
		RHI::TextureCreateInfo info;
		info.Width = width;
		info.Height = height;
		info.Format = RHI::TextureFormat::RGBA8;
		info.GenerateMipmaps = false;
		
		m_RHITexture = RHI::RHIDevice::Get()->CreateTexture2D(info);
		m_MipLevels = 1;
	}
	
	Texture2D::Texture2D(const std::string& path)
		: m_Path(path)
	{
		LoadFromFile(path);
	}
	
	void Texture2D::LoadFromFile(const std::string& path) {
		LNX_PROFILE_FUNCTION();
		
		m_IsLoaded = false;
		m_Path = path;
		
		// CPU decode + GPU upload
		DecodedImage image = DecodeFromFile(path);
		if (image.IsValid()) {
			UploadDecoded(image);
		}
		else {
			m_IsLoaded = false;
		}
	}

	Texture2D::DecodedImage Texture2D::DecodeFromFile(const std::string& path) {
		DecodedImage image;
		image.Path = path;

		// In an exported game: the pixels are in the prepared texture
		if (TextureDiskCache::IsStandIn(path)) {
			BlockCompression::Image prepared;
			if (TextureDiskCache::Read(TextureLibrary::CacheDirectory(), path, true, prepared)) image.Pixels = BlockCompression::Decode(prepared);
			if (image.Pixels.empty()) { LNX_LOG_ERROR("Failed to load texture: {0} - its prepared texture is missing", path); return image; }
			image.Width = prepared.Width;
			image.Height = prepared.Height;
			image.Channels = prepared.Format == RHI::TextureFormat::BC4 ? 1 : 4;
			return image;
		}

		int width = 0, height = 0, channels = 0;
		// Thread-local flip flag: safe when several workers decode at once
		stbi_set_flip_vertically_on_load_thread(1);
		if (stbi_is_hdr(path.c_str())) {
			float* hdr = stbi_loadf(path.c_str(), &width, &height, &channels, 4);
			if (!hdr) {
				LNX_LOG_ERROR("Failed to load texture: {0} - {1}", path, stbi_failure_reason());
				return image;
			}
			image.Width = width;
			image.Height = height;
			image.Channels = 4;
			image.HighDynamicRange = true;
			const size_t values = static_cast<size_t>(width) * height * 4;
			image.Pixels.resize(values * sizeof(uint16_t));
			uint16_t* dst = reinterpret_cast<uint16_t*>(image.Pixels.data());
			for (size_t i = 0; i < values; i++) dst[i] = glm::packHalf1x16(std::min(hdr[i], 65000.0f));
			stbi_image_free(hdr);
			return image;
		}
		stbi_uc* data = stbi_load(path.c_str(), &width, &height, &channels, 0);
		if (!data) {
			LNX_LOG_ERROR("Failed to load texture: {0} - {1}", path, stbi_failure_reason());
			return image;
		}

		image.Width = width;
		image.Height = height;
		const size_t pixelCount = static_cast<size_t>(width) * height;

		if (channels == 1) {
			image.Channels = 1;
			image.Pixels.assign(data, data + pixelCount);
		}
		else {
			// Expand to RGBA (handles 2, 3 and 4 channel sources)
			image.Channels = 4;
			image.Pixels.resize(pixelCount * 4);
			for (size_t i = 0; i < pixelCount; i++) {
				const stbi_uc* src = data + i * channels;
				uint8_t* dst = image.Pixels.data() + i * 4;
				if (channels == 2) {
					dst[0] = dst[1] = dst[2] = src[0];
					dst[3] = src[1];
				}
				else {
					dst[0] = src[0];
					dst[1] = src[1];
					dst[2] = src[2];
					dst[3] = (channels == 4) ? src[3] : 255;
				}
			}
		}

		stbi_image_free(data);
		return image;
	}

	void Texture2D::UploadDecoded(const DecodedImage& image) {
		m_Path = image.Path;
		m_Width = image.Width;
		m_Height = image.Height;
		m_IsLoaded = true;

		m_MipLevels = static_cast<uint32_t>(std::floor(std::log2(std::max(image.Width, image.Height)))) + 1;

		RHI::TextureCreateInfo info;
		info.Width = image.Width;
		info.Height = image.Height;
		info.Format = image.HighDynamicRange ? RHI::TextureFormat::RGBA16F : (image.Channels == 1) ? RHI::TextureFormat::R8 : RHI::TextureFormat::RGBA8;
		info.MipLevels = m_MipLevels;
		info.GenerateMipmaps = true;
		info.InitialData = image.Pixels.data();
		info.InitialDataSize = image.Pixels.size();

		m_RHITexture = RHI::RHIDevice::Get()->CreateTexture2D(info);
		// Loaded only when the GPU had memory for it: the renderers use their default texture otherwise
		m_IsLoaded = m_RHITexture && m_RHITexture->IsValid();
	}

	Ref<Texture2D> Texture2D::CreateFromDecoded(const DecodedImage& image) {
		auto texture = CreateRef<Texture2D>();
		if (image.IsValid()) {
			texture->UploadDecoded(image);
		}
		return texture;
	}

	float Texture2D::TakePixels() const {
		const float pixels = m_Pixels > 0.0f ? m_Pixels : m_Used ? std::numeric_limits<float>::max() : 0.0f;
		m_Pixels = 0.0f;
		m_Used = false;
		return pixels;
	}

	bool Texture2D::DropLevels(uint32_t count) {
		if (!m_RHITexture) return false;
		const Ref<RHI::RHITexture2D> smaller = m_RHITexture->WithoutLargestLevels(count);
		if (!smaller || !smaller->IsValid()) return false;
		m_RHITexture = smaller;
		m_Dropped += count;
		return true;
	}

	bool Texture2D::Restore(const BlockCompression::Image& image, uint32_t dropped) {
		const Ref<RHI::RHITexture2D> made = MakeImage(image);
		if (!made) return false;
		if (m_RHITexture) made->TakePlaceOf(*m_RHITexture);
		m_RHITexture = made;
		m_Dropped = dropped;
		return true;
	}

	void Texture2D::TakeFrom(const Texture2D& other) {
		m_RHITexture = other.m_RHITexture;   // (a new serial: what was made from the old contents is made again)
		m_Path = other.m_Path;
		m_Width = other.m_Width;
		m_Height = other.m_Height;
		m_MipLevels = other.m_MipLevels;
		m_Dropped = other.m_Dropped;
		m_IsLoaded = other.m_IsLoaded;
		m_IsCompressed = other.m_IsCompressed;
	}

	Ref<RHI::RHITexture2D> Texture2D::MakeImage(const BlockCompression::Image& image) const {
		RHI::TextureCreateInfo info;
		info.Width = image.Width;
		info.Height = image.Height;
		info.Format = image.Format;
		info.MipLevels = static_cast<uint32_t>(image.Levels.size());
		const Ref<RHI::RHITexture2D> made = RHI::RHIDevice::Get()->CreateTexture2D(info);
		if (!made || !made->IsValid()) return nullptr;
		for (uint32_t i = 0; i < image.Levels.size(); i++) {
			const BlockCompression::Level& level = image.Levels[i];
			RHI::TextureRegion region;
			region.MipLevel = i;
			region.Width = level.Width;
			region.Height = level.Height;
			made->SetData(image.Data.data() + level.Offset, level.Size, region);
		}
		return made;
	}

	bool Texture2D::UploadEncoded(const BlockCompression::Image& image) {
		m_RHITexture = MakeImage(image);
		if (!m_RHITexture) return false;
		m_Width = image.Width;
		m_Height = image.Height;
		m_MipLevels = static_cast<uint32_t>(image.Levels.size());
		m_IsCompressed = true;
		return true;
	}

	Ref<Texture2D> Texture2D::CreateFromEncoded(const BlockCompression::Image& image, const std::string& path, uint32_t skip) {
		auto texture = CreateRef<Texture2D>();
		texture->m_Path = path;
		if (!image.IsValid()) return texture;
		// Not enough video memory for the whole image: half the size, then a quarter...
		skip = std::min(skip, static_cast<uint32_t>(image.Levels.size()) - 1);
		for (uint32_t dropped = skip; dropped < image.Levels.size(); dropped++) {
			if (image.Levels[dropped].Width < 64 && image.Levels[dropped].Height < 64 && dropped > skip) break;
			if (texture->UploadEncoded(dropped == 0 ? image : BlockCompression::DropLevels(image, dropped))) {
				texture->m_IsLoaded = true;
				if (dropped > skip)
					LNX_LOG_WARN("Not enough video memory: {0} loaded at {1}x{2} instead of {3}x{4}",
						std::filesystem::path(path).filename().string(), texture->m_Width, texture->m_Height, image.Width, image.Height);
				texture->m_Width = image.Width;
				texture->m_Height = image.Height;
				texture->m_MipLevels = static_cast<uint32_t>(image.Levels.size());
				texture->m_Dropped = dropped;
				return texture;
			}
		}
		LNX_LOG_ERROR("Not enough video memory for {0}", std::filesystem::path(path).filename().string());
		return texture;
	}
	
	uint32_t Texture2D::GetRendererID() const {
		NoteUse();
		return m_RHITexture ? m_RHITexture->GetRendererID() : 0;
	}
	
	void Texture2D::SetData(void* data, uint32_t size) {
		if (m_IsCompressed) {
			LNX_LOG_WARN("Cannot SetData on compressed texture");
			return;
		}
		
		if (m_RHITexture) {
			m_RHITexture->SetData(data, size);
		}
	}
	
	void Texture2D::Bind(uint32_t slot) const {
		if (m_RHITexture) {
			m_RHITexture->Bind(slot);
		}
	}
	
	void Texture2D::UnbindSlot(uint32_t slot) {
		auto* cmdList = RHI::GetImmediateCommandList();
		if (cmdList) {
			cmdList->SetTexture(nullptr, slot);
		}
	}
	
	bool Texture2D::operator==(const Texture& other) const {
		auto* otherTexture = dynamic_cast<const Texture2D*>(&other);
		if (!otherTexture) return false;
		return GetRendererID() == otherTexture->GetRendererID();
	}
	
	// ============================================================================
	// FACTORY METHODS
	// ============================================================================
	
	Ref<Texture2D> Texture2D::Create(uint32_t width, uint32_t height) {
		return CreateRef<Texture2D>(width, height);
	}

	Ref<Texture2D> Texture2D::Create(const std::string& path) {
		const Ref<Texture2D> texture = CreateRef<Texture2D>(path);
		TextureLibrary::Track(texture);
		return texture;
	}
}
