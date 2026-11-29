#include "stpch.h"
#include "ProjectSerializer.h"

#include "Log/Log.h"
#include <fstream>
#include <yaml-cpp/yaml.h>

namespace Lunex {
	ProjectSerializer::ProjectSerializer(Ref<Project> project)
		: m_Project(project)
	{
	}
	
	bool ProjectSerializer::Serialize(const std::filesystem::path& filepath) {
		const auto& config = m_Project->m_Config;
		
		YAML::Emitter out;
		out << YAML::BeginMap;
		out << YAML::Key << "Project" << YAML::Value;
		out << YAML::BeginMap;
		
		out << YAML::Key << "Name" << YAML::Value << config.Name;
		out << YAML::Key << "Version" << YAML::Value << config.Version;
		out << YAML::Key << "StartScene" << YAML::Value << config.StartScene.string();
		out << YAML::Key << "AssetDirectory" << YAML::Value << config.AssetDirectory.string();
		out << YAML::Key << "ScriptModulePath" << YAML::Value << config.ScriptModulePath.string();
		
		out << YAML::Key << "Settings" << YAML::Value;
		out << YAML::BeginMap;
		out << YAML::Key << "Width" << YAML::Value << config.Width;
		out << YAML::Key << "Height" << YAML::Value << config.Height;
		out << YAML::Key << "VSync" << YAML::Value << config.VSync;
		out << YAML::Key << "RenderEngine" << YAML::Value << config.RenderEngine;
		out << YAML::EndMap;
		
		// ? NEW: Serialize Input Bindings
		out << YAML::Key << "InputBindings" << YAML::Value;
		out << YAML::BeginSeq;
		for (const auto& binding : config.InputBindings) {
			out << YAML::BeginMap;
			out << YAML::Key << "Key" << YAML::Value << binding.KeyCode;
			out << YAML::Key << "Modifiers" << YAML::Value << binding.Modifiers;
			out << YAML::Key << "Action" << YAML::Value << binding.ActionName;
			out << YAML::EndMap;
		}
		out << YAML::EndSeq;
		
		// ? Serialize Outline Preferences
		{
			const auto& op = config.OutlinePreferences;
			out << YAML::Key << "OutlinePreferences" << YAML::Value;
			out << YAML::BeginMap;
			out << YAML::Key << "OutlineColor" << YAML::Value << YAML::Flow << YAML::BeginSeq << op.OutlineColor.r << op.OutlineColor.g << op.OutlineColor.b << op.OutlineColor.a << YAML::EndSeq;
			out << YAML::Key << "KernelSize" << YAML::Value << op.OutlineKernelSize;
			out << YAML::Key << "Hardness" << YAML::Value << op.OutlineHardness;
			out << YAML::Key << "InsideAlpha" << YAML::Value << op.OutlineInsideAlpha;
			out << YAML::Key << "ShowBehindObjects" << YAML::Value << op.ShowBehindObjects;
			out << YAML::Key << "Collider2DColor" << YAML::Value << YAML::Flow << YAML::BeginSeq << op.Collider2DColor.r << op.Collider2DColor.g << op.Collider2DColor.b << op.Collider2DColor.a << YAML::EndSeq;
			out << YAML::Key << "Collider3DColor" << YAML::Value << YAML::Flow << YAML::BeginSeq << op.Collider3DColor.r << op.Collider3DColor.g << op.Collider3DColor.b << op.Collider3DColor.a << YAML::EndSeq;
			out << YAML::Key << "ColliderLineWidth" << YAML::Value << op.ColliderLineWidth;
			out << YAML::Key << "GizmoLineWidth" << YAML::Value << op.GizmoLineWidth;
			out << YAML::EndMap;
		}
		
		// ? Serialize Post-Processing Preferences
		{
			const auto& pp = config.PostProcessPreferences;
			out << YAML::Key << "PostProcessPreferences" << YAML::Value;
			out << YAML::BeginMap;
			out << YAML::Key << "EnableBloom" << YAML::Value << pp.EnableBloom;
			out << YAML::Key << "BloomThreshold" << YAML::Value << pp.BloomThreshold;
			out << YAML::Key << "BloomIntensity" << YAML::Value << pp.BloomIntensity;
			out << YAML::Key << "BloomRadius" << YAML::Value << pp.BloomRadius;
			out << YAML::Key << "BloomMipLevels" << YAML::Value << pp.BloomMipLevels;
			out << YAML::Key << "EnableVignette" << YAML::Value << pp.EnableVignette;
			out << YAML::Key << "VignetteIntensity" << YAML::Value << pp.VignetteIntensity;
			out << YAML::Key << "VignetteRoundness" << YAML::Value << pp.VignetteRoundness;
			out << YAML::Key << "VignetteSmoothness" << YAML::Value << pp.VignetteSmoothness;
			out << YAML::Key << "EnableChromaticAberration" << YAML::Value << pp.EnableChromaticAberration;
			out << YAML::Key << "ChromaticAberrationIntensity" << YAML::Value << pp.ChromaticAberrationIntensity;
			out << YAML::Key << "ToneMapOperator" << YAML::Value << pp.ToneMapOperator;
			out << YAML::Key << "Exposure" << YAML::Value << pp.Exposure;
			out << YAML::Key << "Gamma" << YAML::Value << pp.Gamma;
			out << YAML::Key << "EnableSSR" << YAML::Value << pp.EnableSSR;
			out << YAML::Key << "SSRIntensity" << YAML::Value << pp.SSRIntensity;
			out << YAML::Key << "SSRMaxDistance" << YAML::Value << pp.SSRMaxDistance;
			out << YAML::Key << "SSRThickness" << YAML::Value << pp.SSRThickness;
			out << YAML::Key << "SSRMaxSteps" << YAML::Value << pp.SSRMaxSteps;
			out << YAML::Key << "SSRMaxRoughness" << YAML::Value << pp.SSRMaxRoughness;
			out << YAML::Key << "EmissiveLighting" << YAML::Value << pp.EmissiveLighting;
			out << YAML::Key << "EmissiveLightIntensity" << YAML::Value << pp.EmissiveLightIntensity;
			out << YAML::Key << "EnableSSGI" << YAML::Value << pp.EnableSSGI;
			out << YAML::Key << "SSGIIntensity" << YAML::Value << pp.SSGIIntensity;
			out << YAML::Key << "SSGIRadius" << YAML::Value << pp.SSGIRadius;
			out << YAML::Key << "SSGIRays" << YAML::Value << pp.SSGIRays;
			out << YAML::Key << "BloomSource" << YAML::Value << pp.BloomSource;
			out << YAML::Key << "EnableLensFlare" << YAML::Value << pp.EnableLensFlare;
			out << YAML::Key << "LensFlareIntensity" << YAML::Value << pp.LensFlareIntensity;
			out << YAML::Key << "LensFlareGhosts" << YAML::Value << pp.LensFlareGhosts;
			out << YAML::Key << "LensFlareHalo" << YAML::Value << pp.LensFlareHalo;
			out << YAML::Key << "LensFlareDistortion" << YAML::Value << pp.LensFlareDistortion;
			out << YAML::Key << "LensFlareStreaks" << YAML::Value << pp.LensFlareStreaks;
			out << YAML::Key << "PathTracer" << YAML::Value << YAML::BeginMap;
			out << YAML::Key << "MaxBounces" << YAML::Value << pp.PathTracer.MaxBounces;
			out << YAML::Key << "RealtimeBounces" << YAML::Value << pp.PathTracer.RealtimeBounces;
			out << YAML::Key << "SamplesPerPixel" << YAML::Value << pp.PathTracer.SamplesPerPixel;
			out << YAML::Key << "MaxSamples" << YAML::Value << pp.PathTracer.MaxSamples;
			out << YAML::Key << "RenderScale" << YAML::Value << pp.PathTracer.RenderScale;
			out << YAML::Key << "Denoise" << YAML::Value << pp.PathTracer.Denoise;
			out << YAML::Key << "Progressive" << YAML::Value << pp.PathTracer.Progressive;
			out << YAML::Key << "ClampIndirect" << YAML::Value << pp.PathTracer.ClampIndirect;
			out << YAML::Key << "TintedShadows" << YAML::Value << pp.PathTracer.TintedShadows;
			out << YAML::Key << "SunAngle" << YAML::Value << pp.PathTracer.SunAngle;
			out << YAML::Key << "LightRadius" << YAML::Value << pp.PathTracer.LightRadius;
			out << YAML::Key << "InvocationReorder" << YAML::Value << pp.PathTracer.InvocationReorder;
			out << YAML::EndMap;
			out << YAML::EndMap;
		}
		
		out << YAML::EndMap;
		out << YAML::EndMap;
		
		std::ofstream fout(filepath);
		fout << out.c_str();
		
		LNX_LOG_INFO("Project saved: {0}", filepath.string());
		return true;
	}
	
	bool ProjectSerializer::Deserialize(const std::filesystem::path& filepath) {
		YAML::Node data;
		try {
			data = YAML::LoadFile(filepath.string());
		}
		catch (YAML::ParserException e) {
			LNX_LOG_ERROR("Failed to load project file '{0}'\n     {1}", filepath.string(), e.what());
			return false;
		}
		
		auto projectNode = data["Project"];
		if (!projectNode)
			return false;
		
		m_Project->m_Config.Name = projectNode["Name"].as<std::string>();
		m_Project->m_Config.Version = projectNode["Version"] ? projectNode["Version"].as<uint32_t>() : 1;
		m_Project->m_Config.StartScene = projectNode["StartScene"].as<std::string>();
		m_Project->m_Config.AssetDirectory = projectNode["AssetDirectory"].as<std::string>();
		
		if (projectNode["ScriptModulePath"])
			m_Project->m_Config.ScriptModulePath = projectNode["ScriptModulePath"].as<std::string>();
		
		auto settings = projectNode["Settings"];
		if (settings) {
			m_Project->m_Config.Width = settings["Width"].as<uint32_t>();
			m_Project->m_Config.Height = settings["Height"].as<uint32_t>();
			m_Project->m_Config.VSync = settings["VSync"].as<bool>();
			m_Project->m_Config.RenderEngine = settings["RenderEngine"].as<std::string>("Rasterizer");
}
		
		// ? NEW: Deserialize Input Bindings
		auto inputBindings = projectNode["InputBindings"];
		if (inputBindings) {
			m_Project->m_Config.InputBindings.clear();
			for (const auto& bindingNode : inputBindings) {
				InputBindingEntry entry;
				entry.KeyCode = bindingNode["Key"].as<int>();
				entry.Modifiers = bindingNode["Modifiers"].as<int>();
				entry.ActionName = bindingNode["Action"].as<std::string>();
				m_Project->m_Config.InputBindings.push_back(entry);
			}
			LNX_LOG_INFO("Loaded {0} input bindings from project", m_Project->m_Config.InputBindings.size());
		}
		
		// ? NEW: Deserialize Outline Preferences
		auto outlineNode = projectNode["OutlinePreferences"];
		if (outlineNode) {
			auto& op = m_Project->m_Config.OutlinePreferences;
			
			if (outlineNode["OutlineColor"]) {
				auto c = outlineNode["OutlineColor"];
				op.OutlineColor = glm::vec4(c[0].as<float>(), c[1].as<float>(), c[2].as<float>(), c[3].as<float>());
			}
			if (outlineNode["KernelSize"])
				op.OutlineKernelSize = outlineNode["KernelSize"].as<int>();
			if (outlineNode["Hardness"])
				op.OutlineHardness = outlineNode["Hardness"].as<float>();
			if (outlineNode["InsideAlpha"])
				op.OutlineInsideAlpha = outlineNode["InsideAlpha"].as<float>();
			if (outlineNode["ShowBehindObjects"])
				op.ShowBehindObjects = outlineNode["ShowBehindObjects"].as<bool>();
			if (outlineNode["Collider2DColor"]) {
				auto c = outlineNode["Collider2DColor"];
				op.Collider2DColor = glm::vec4(c[0].as<float>(), c[1].as<float>(), c[2].as<float>(), c[3].as<float>());
			}
			if (outlineNode["Collider3DColor"]) {
				auto c = outlineNode["Collider3DColor"];
				op.Collider3DColor = glm::vec4(c[0].as<float>(), c[1].as<float>(), c[2].as<float>(), c[3].as<float>());
			}
			if (outlineNode["ColliderLineWidth"])
				op.ColliderLineWidth = outlineNode["ColliderLineWidth"].as<float>();
			if (outlineNode["GizmoLineWidth"])
				op.GizmoLineWidth = outlineNode["GizmoLineWidth"].as<float>();
			
			LNX_LOG_INFO("Loaded outline preferences from project");
		}
		
		// ? NEW: Deserialize Post-Processing Preferences
		auto ppNode = projectNode["PostProcessPreferences"];
		if (ppNode) {
			auto& pp = m_Project->m_Config.PostProcessPreferences;
			
			if (ppNode["EnableBloom"])
				pp.EnableBloom = ppNode["EnableBloom"].as<bool>();
			if (ppNode["BloomThreshold"])
				pp.BloomThreshold = ppNode["BloomThreshold"].as<float>();
			if (ppNode["BloomIntensity"])
				pp.BloomIntensity = ppNode["BloomIntensity"].as<float>();
			if (ppNode["BloomRadius"])
				pp.BloomRadius = ppNode["BloomRadius"].as<float>();
			if (ppNode["BloomMipLevels"])
				pp.BloomMipLevels = ppNode["BloomMipLevels"].as<int>();
			if (ppNode["EnableVignette"])
				pp.EnableVignette = ppNode["EnableVignette"].as<bool>();
			if (ppNode["VignetteIntensity"])
				pp.VignetteIntensity = ppNode["VignetteIntensity"].as<float>();
			if (ppNode["VignetteRoundness"])
				pp.VignetteRoundness = ppNode["VignetteRoundness"].as<float>();
			if (ppNode["VignetteSmoothness"])
				pp.VignetteSmoothness = ppNode["VignetteSmoothness"].as<float>();
			if (ppNode["EnableChromaticAberration"])
				pp.EnableChromaticAberration = ppNode["EnableChromaticAberration"].as<bool>();
			if (ppNode["ChromaticAberrationIntensity"])
				pp.ChromaticAberrationIntensity = ppNode["ChromaticAberrationIntensity"].as<float>();
			if (ppNode["ToneMapOperator"])
				pp.ToneMapOperator = ppNode["ToneMapOperator"].as<int>();
			if (ppNode["Exposure"])
				pp.Exposure = ppNode["Exposure"].as<float>();
			if (ppNode["Gamma"])
				pp.Gamma = ppNode["Gamma"].as<float>();
			if (ppNode["EnableSSR"])
				pp.EnableSSR = ppNode["EnableSSR"].as<bool>();
			if (ppNode["SSRIntensity"])
				pp.SSRIntensity = ppNode["SSRIntensity"].as<float>();
			if (ppNode["SSRMaxDistance"])
				pp.SSRMaxDistance = ppNode["SSRMaxDistance"].as<float>();
			if (ppNode["SSRThickness"])
				pp.SSRThickness = ppNode["SSRThickness"].as<float>();
			if (ppNode["SSRMaxSteps"])
				pp.SSRMaxSteps = ppNode["SSRMaxSteps"].as<int>();
			if (ppNode["SSRMaxRoughness"])
				pp.SSRMaxRoughness = ppNode["SSRMaxRoughness"].as<float>();
			if (ppNode["EmissiveLighting"]) pp.EmissiveLighting = ppNode["EmissiveLighting"].as<bool>();
			if (ppNode["EmissiveLightIntensity"]) pp.EmissiveLightIntensity = ppNode["EmissiveLightIntensity"].as<float>();
			if (ppNode["EnableSSGI"]) pp.EnableSSGI = ppNode["EnableSSGI"].as<bool>();
			if (ppNode["SSGIIntensity"]) pp.SSGIIntensity = ppNode["SSGIIntensity"].as<float>();
			if (ppNode["SSGIRadius"]) pp.SSGIRadius = ppNode["SSGIRadius"].as<float>();
			if (ppNode["SSGIRays"]) pp.SSGIRays = ppNode["SSGIRays"].as<int>();
			if (ppNode["BloomSource"]) pp.BloomSource = ppNode["BloomSource"].as<int>();
			if (ppNode["EnableLensFlare"]) pp.EnableLensFlare = ppNode["EnableLensFlare"].as<bool>();
			if (ppNode["LensFlareIntensity"]) pp.LensFlareIntensity = ppNode["LensFlareIntensity"].as<float>();
			if (ppNode["LensFlareGhosts"]) pp.LensFlareGhosts = ppNode["LensFlareGhosts"].as<int>();
			if (ppNode["LensFlareHalo"]) pp.LensFlareHalo = ppNode["LensFlareHalo"].as<float>();
			if (ppNode["LensFlareDistortion"]) pp.LensFlareDistortion = ppNode["LensFlareDistortion"].as<float>();
			if (ppNode["LensFlareStreaks"]) pp.LensFlareStreaks = ppNode["LensFlareStreaks"].as<float>();
			if (YAML::Node pt = ppNode["PathTracer"]) {
				if (pt["MaxBounces"]) pp.PathTracer.MaxBounces = pt["MaxBounces"].as<int>();
				if (pt["RealtimeBounces"]) pp.PathTracer.RealtimeBounces = pt["RealtimeBounces"].as<int>();
				if (pt["SamplesPerPixel"]) pp.PathTracer.SamplesPerPixel = pt["SamplesPerPixel"].as<int>();
				if (pt["MaxSamples"]) pp.PathTracer.MaxSamples = pt["MaxSamples"].as<int>();
				if (pt["RenderScale"]) pp.PathTracer.RenderScale = pt["RenderScale"].as<float>();
				if (pt["Denoise"]) pp.PathTracer.Denoise = pt["Denoise"].as<bool>();
				if (pt["Progressive"]) pp.PathTracer.Progressive = pt["Progressive"].as<bool>();
				if (pt["ClampIndirect"]) pp.PathTracer.ClampIndirect = pt["ClampIndirect"].as<float>();
				if (pt["TintedShadows"]) pp.PathTracer.TintedShadows = pt["TintedShadows"].as<bool>();
				if (pt["SunAngle"]) pp.PathTracer.SunAngle = pt["SunAngle"].as<float>();
				if (pt["LightRadius"]) pp.PathTracer.LightRadius = pt["LightRadius"].as<float>();
				if (pt["InvocationReorder"]) pp.PathTracer.InvocationReorder = pt["InvocationReorder"].as<bool>();
			}

			LNX_LOG_INFO("Loaded post-processing preferences from project");
		}
		
		LNX_LOG_INFO("Project loaded: {0}", m_Project->m_Config.Name);
		return true;
	}
}
