#include "stpch.h"
#include "PostPassContext.h"

#include <glad/glad.h>

namespace Lunex {

	void PostTexture::Ensure(uint32_t format, uint32_t width, uint32_t height) {
		if (Id && Format == format && Width == width && Height == height) return;
		Release();
		glCreateTextures(GL_TEXTURE_2D, 1, &Id);
		glTextureStorage2D(Id, 1, format, width, height);
		glTextureParameteri(Id, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		glTextureParameteri(Id, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTextureParameteri(Id, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTextureParameteri(Id, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		Format = format;
		Width = width;
		Height = height;
	}

	void PostTexture::Release() {
		if (Id) glDeleteTextures(1, &Id);
		*this = {};
	}

}
