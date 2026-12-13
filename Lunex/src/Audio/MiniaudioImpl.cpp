#include "stpch.h"

// miniaudio (public domain / MIT-0) with the Ogg Vorbis decoder of stb_vorbis (public domain)
#pragma warning(push, 0)

#define NOMINMAX
#define STB_VORBIS_HEADER_ONLY
#include <stb_vorbis.c>

#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>

#undef STB_VORBIS_HEADER_ONLY
#include <stb_vorbis.c>

#pragma warning(pop)
