#pragma once

#include <string>

#include "Core/Core.h"
#include "Textures/BlockCompression.h"
#include "RHI/RHITexture.h"

namespace Lunex {
	
	class Texture {
		public:
			virtual ~Texture() = default;
			
			virtual uint32_t GetWidth() const = 0;
			virtual uint32_t GetHeight() const = 0;
			virtual uint32_t GetRendererID() const = 0;
			
			virtual const std::string& GetPath() const = 0;
			
			virtual void SetData(void* data, uint32_t size) = 0;
			
			virtual void Bind(uint32_t slot = 0) const = 0;
			
			virtual bool IsLoaded() const = 0;
			
			virtual uint32_t GetMipLevelCount() const = 0;
			
			// ========== RHI ACCESS ==========
			virtual RHI::RHITexture2D* GetRHITexture() const = 0;
			
			virtual bool operator==(const Texture& other) const = 0;
	};
	
	/**
	 * @class Texture2D
	 * @brief 2D texture that uses RHI internally
	 */
	class Texture2D : public Texture {
	public:
		Texture2D() = default;
		Texture2D(uint32_t width, uint32_t height);
		Texture2D(const std::string& path);
		virtual ~Texture2D() = default;
		
		uint32_t GetWidth() const override { return m_Width; }
		uint32_t GetHeight() const override { return m_Height; }
		uint32_t GetRendererID() const override;
		
		const std::string& GetPath() const override { return m_Path; }
		
		void SetData(void* data, uint32_t size) override;
		void Bind(uint32_t slot = 0) const override;
		
		// Unbind a specific texture slot (RHI-safe)
		static void UnbindSlot(uint32_t slot);
		
		bool IsLoaded() const override { return m_IsLoaded; }
		
		uint32_t GetMipLevelCount() const override { return m_MipLevels; }

		// ---- Streaming (TextureStreaming): the size of the texture stays; what is in video memory may lack its largest levels ----
		uint32_t GetDroppedLevels() const { return m_Dropped; }
		bool DropLevels(uint32_t count);
		// `image`: the texture without its `dropped` largest levels
		bool Restore(const BlockCompression::Image& image, uint32_t dropped);
		// This texture is from now on what `other` is (its file has changed)
		void TakeFrom(const Texture2D& other);
		// Something draws it now. With NotePixels, a repetition of it covers that many pixels; without, it is needed whole
		void NoteUse() const { m_Used = true; }
		void NotePixels(float pixels) const { m_Pixels = pixels > m_Pixels ? pixels : m_Pixels; }
		// What was noted since the last time (0: nobody used it)
		float TakePixels() const;
		
		RHI::RHITexture2D* GetRHITexture() const override { return m_RHITexture.get(); }
		
		bool operator==(const Texture& other) const override;
		
		// Factory methods
		static Ref<Texture2D> Create(uint32_t width, uint32_t height);
		static Ref<Texture2D> Create(const std::string& path);

		/// CPU-decoded image (no GL calls involved). Produced on any thread.
		struct DecodedImage {
			std::string Path;
			int Width = 0;
			int Height = 0;
			int Channels = 0;               // channels of Pixels (1 or 4)
			bool HighDynamicRange = false;  // .hdr / float files: Pixels hold RGBA half floats (light above 1 is kept)
			std::vector<uint8_t> Pixels;
			bool IsValid() const { return Width > 0 && Height > 0 && !Pixels.empty(); }
		};

		/// Decode an image file on the CPU. Thread-safe (no GL), meant to run on job workers.
		static DecodedImage DecodeFromFile(const std::string& path);

		/// Create the GPU texture from a decoded image. Must run on the render (main) thread.
		static Ref<Texture2D> CreateFromDecoded(const DecodedImage& image);

		/// Create the GPU texture from a block compressed image and its mips (main thread). When the
		/// video memory is short, the largest levels are left out. `skip`: how many to leave out anyway
		static Ref<Texture2D> CreateFromEncoded(const BlockCompression::Image& image, const std::string& path, uint32_t skip = 0);
		
	private:
		void LoadFromFile(const std::string& path);
		void UploadDecoded(const DecodedImage& image);
		Ref<RHI::RHITexture2D> MakeImage(const BlockCompression::Image& image) const;
		bool UploadEncoded(const BlockCompression::Image& image);
		
		Ref<RHI::RHITexture2D> m_RHITexture;
		
		std::string m_Path;
		uint32_t m_Width = 0;
		uint32_t m_Height = 0;
		uint32_t m_MipLevels = 1;
		uint32_t m_Dropped = 0;
		mutable bool m_Used = false;
		mutable float m_Pixels = 0.0f;
		bool m_IsLoaded = false;
		bool m_IsCompressed = false;   // block compressed: SetData cannot write raw pixels into it
	};
}