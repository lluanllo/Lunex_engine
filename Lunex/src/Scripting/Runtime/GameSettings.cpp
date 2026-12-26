#include "stpch.h"
#include "GameSettings.h"
#include "GameOptions.h"
#include "GameWindow.h"
#include "Renderer/Pipeline/RenderPipeline.h"
#include "Renderer/Quality.h"
#include "Renderer/Upscaling/UpscalerSupport.h"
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

		// A quality level is its factors: they are what is put back (the project's may be of no level)
		constexpr const char* kQualityLevel = "Quality.Level";
		constexpr const char* kQualityFactors[] = {
			#define LNX_X(f) "Quality." #f,
			LNX_QUALITY_FIELDS(LNX_X)
			#undef LNX_X
		};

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
		if (GameWindow::Owns(path)) return GameWindow::Get(path, out);
		if (GameOptions::OwnsUser(path)) return GameOptions::GetUser(path, out);
		// DLSS Frame Generation: can this game use it here, and the frames it shows per second
		if (path == "Render.FrameGenerationAvailable" || path == "Render.PresentedFps") {
			out = {};
			out.Count = 1;
			out.Numbers[0] = path == "Render.PresentedFps" ? RHI::Vk::FrameGeneration::GetPresentedFps()
				: (RHI::Vk::FrameGeneration::IsAvailable() ? 1.0f : 0.0f);
			return true;
		}
		// What this computer can do with the graphics API it runs on
		if (path == "Render.PathTracerAvailable" || path == "Render.DlssAvailable") {
			out = {};
			out.Count = 1;
			out.Numbers[0] = (path == "Render.DlssAvailable" ? Upscaling::IsDlssAvailable()
				: RenderPipelineRegistry::Get(RenderEngineType::PathTracer)->IsAvailable()) ? 1.0f : 0.0f;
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

	bool CanSet(const std::string& path) {
		SettingValue value;
		return path == kRenderEngine || GameWindow::CanSet(path) || GameOptions::OwnsUser(path) || SettingsAccess::Get(path, value);
	}

	bool Set(const std::string& path, const SettingValue& value) {
		if (GameOptions::OwnsUser(path)) return GameOptions::SetUser(path, value);
		if (GameWindow::Owns(path)) {
			SettingValue before;
			if (!GameWindow::Get(path, before) || !GameWindow::Set(path, value)) return false;
			Originals().try_emplace(path, before);
			return true;
		}
		if (path == kRenderEngine) {
			const SettingValue before = RenderEngineValue();
			if (!SetRenderEngine(value)) return false;
			Originals().try_emplace(path, before);
			return true;
		}
		if (path == kQualityLevel) {
			QualityConfig known;
			if (value.Count != 0 || !Quality::SetLevel(known, value.Text)) return false;
			for (const char* factor : kQualityFactors) {
				SettingValue own;
				if (SettingsAccess::Get(factor, own)) Originals().try_emplace(factor, own);
			}
			return SettingsAccess::Set(path, value);
		}
		SettingValue before;
		if (!SettingsAccess::Get(path, before) || !SettingsAccess::Set(path, value)) return false;
		Originals().try_emplace(path, before);
		return true;
	}

	void Undo() {
		for (auto it = Originals().begin(); it != Originals().end();) {
			const auto& [path, value] = *it;
			// The window is no part of the project: a new scene does not resize it
			if (GameWindow::Owns(path)) { ++it; continue; }
			if (path == kRenderEngine) SetRenderEngine(value);
			else SettingsAccess::Set(path, value);
			it = Originals().erase(it);
		}
	}

	bool GetOriginal(const std::string& path, SettingValue& out) {
		const auto found = Originals().find(path);
		if (found == Originals().end()) return false;
		out = found->second;
		return true;
	}

	void Accept(const std::string& path) {
		if (!GameBuild::IsGame()) return;
		Originals().erase(path);
		if (path == kQualityLevel) for (const char* factor : kQualityFactors) Originals().erase(factor);
	}

	void AcceptAll() { Originals().clear(); }

}
