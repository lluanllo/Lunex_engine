#include "stpch.h"
#include "GameSettings.h"
#include "Renderer/Pipeline/RenderPipeline.h"
#include "RHI/Vulkan/Streamline/FrameGeneration.h"
#include "Project/Export/BuildProfile.h"

#include <map>

namespace Lunex::GameSettings {

	namespace {
		// Rasterizer or path tracer: not a section of the settings, the engine that draws
		constexpr const char* kRenderEngine = "Render.Engine";

		bool SetRenderEngine(const SettingValue& value) {
			RenderEngineType type;
			if (value.Count > 0) type = value.Numbers[0] >= 0.5f ? RenderEngineType::PathTracer : RenderEngineType::Rasterizer;
			else {
				std::string text;
				for (char c : value.Text) if (c != ' ' && c != '_' && c != '-') text += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
				if (text == "pathtracer" || text == "raytracing" || text == "raytracer") type = RenderEngineType::PathTracer;
				else if (text == "rasterizer" || text == "raster") type = RenderEngineType::Rasterizer;
				else return false;
			}
			RenderPipelineRegistry::SetRequested(type);
			return true;
		}

		SettingValue RenderEngineValue() {
			SettingValue value;
			value.Text = RenderEngineToString(RenderPipelineRegistry::GetRequested());
			return value;
		}

		// Value of every option before the game first changed it
		std::map<std::string, SettingValue>& Originals() {
			static std::map<std::string, SettingValue> originals;
			return originals;
		}
	}

	bool Get(const std::string& path, SettingValue& out) {
		if (path == kRenderEngine) { out = RenderEngineValue(); return true; }
		// DLSS Frame Generation: can this game use it here, and the frames it shows per second
		if (path == "Render.FrameGenerationAvailable" || path == "Render.PresentedFps") {
			out = {};
			out.Count = 1;
			out.Numbers[0] = path == "Render.PresentedFps" ? RHI::Vk::FrameGeneration::GetPresentedFps()
				: (RHI::Vk::FrameGeneration::IsAvailable() ? 1.0f : 0.0f);
			return true;
		}
		// The build that runs: read only
		if (path == "Build.Configuration" || path == "Build.Profile" || path == "Build.Platform") {
			out = {};
			out.Text = path == "Build.Configuration" ? GameBuild::ConfigurationName()
				: !GameBuild::IsGame() ? std::string("Editor")
				: path == "Build.Profile" ? GameBuild::Profile().Name : GameBuild::Profile().Platform;
			return true;
		}
		if (path == "Build.IsShipping" || path == "Build.IsGame") {
			out = {};
			out.Count = 1;
			out.Numbers[0] = (path == "Build.IsShipping" ? GameBuild::IsShipping() : GameBuild::IsGame()) ? 1.0f : 0.0f;
			return true;
		}
		return SettingsAccess::Get(path, out);
	}

	bool Set(const std::string& path, const SettingValue& value) {
		if (path == kRenderEngine) {
			const SettingValue before = RenderEngineValue();
			if (!SetRenderEngine(value)) return false;
			Originals().try_emplace(path, before);
			return true;
		}
		SettingValue before;
		if (!SettingsAccess::Get(path, before) || !SettingsAccess::Set(path, value)) return false;
		Originals().try_emplace(path, before);
		return true;
	}

	void Undo() {
		for (const auto& [path, value] : Originals()) {
			if (path == kRenderEngine) SetRenderEngine(value);
			else SettingsAccess::Set(path, value);
		}
		Originals().clear();
	}

}
