#include "stpch.h"
#include "BlueprintExec.h"

#include "Assets/Data/DataTableAsset.h"
#include "Project/Project.h"
#include "Scripting/Runtime/GameOptions.h"
#include "Scripting/Runtime/GameSettings.h"
#include "Scripting/Runtime/GameWorld.h"

// Blueprint nodes for what is around the scene: fog and sky (GameWorld) and any option of the
// project settings by its path (GameSettings). Both go back when the game stops.

namespace Lunex::Blueprint::Detail {

	namespace {
		// A number option takes Value; a vector option takes Vector (a fourth number stays as it was)
		bool SetNumbers(const std::string& path, float value, const glm::vec3& vector) {
			SettingValue v;
			if (GameOptions::OwnsUser(path)) v.Count = 1;   // a value of the game's own may not exist yet
			else if (!GameSettings::Get(path, v) || v.Count == 0) return false;
			if (v.Count == 1) v.Numbers[0] = value;
			else for (int i = 0; i < std::min(v.Count, 3); i++) v.Numbers[i] = vector[i];
			return GameSettings::Set(path, v);
		}
	}

	void RegisterWorldNodes(NodeRegistry& r) {
		auto action = [&](const char* type, const char* title, const char* category, float width, Pins inputs, Pins outputs, ActFn run) -> NodeTypeInfo& {
			return DefineAction(r, type, title, category, width, std::move(inputs), std::move(outputs), std::move(run));
		};
		auto pure = [&](const char* type, const char* title, const char* category, float width, Pins inputs, Pins outputs, ActFn run) -> NodeTypeInfo& {
			return DefinePure(r, type, title, category, width, std::move(inputs), std::move(outputs), std::move(run));
		};

		// ================ FOG ================
		{
			const FogParams d;
			Pins inputs = {
				P("Enabled", PinType::Bool, glm::vec4(1.0f)), P("Color", PinType::Color, glm::vec4(d.Color, 1.0f)),
				PF("Density", d.Density, 0.0f, 1.0f), PF("Anisotropy", d.Anisotropy, -0.95f, 0.95f),
				PF("Height", d.Height), PF("Falloff", d.Falloff, 0.0f, 10.0f), PF("Distance", d.Distance, 0.0f, 100000.0f)
			};
			action("BP.SetFog", "Set Fog", "World", 180.0f, inputs, {}, [](Exec& x, const Node& n) {
				GameWorld::Fog fog = GameWorld::GetFog();   // absorption and glow stay as they are
				fog.Enabled = x.B(n, "Enabled");
				fog.Params.Color = glm::vec3(x.C(n, "Color"));
				fog.Params.Density = std::max(x.F(n, "Density"), 0.0f);
				fog.Params.Anisotropy = std::clamp(x.F(n, "Anisotropy"), -0.95f, 0.95f);
				fog.Params.Height = x.F(n, "Height");
				fog.Params.Falloff = std::max(x.F(n, "Falloff"), 0.0f);
				fog.Params.Distance = std::max(x.F(n, "Distance"), 0.0f);
				GameWorld::SetFog(fog);
			}).Description = "The fog of the World Volume; Height: full density below it, Falloff: how fast it thins above";
		}
		action("BP.SetFogGlow", "Set Fog Glow", "World", 180.0f, { P("Emission", PinType::Color, glm::vec4(1.0f)), PF("Strength", 0.0f, 0.0f, 100.0f), P("Absorption", PinType::Color, glm::vec4(0.0f)) }, {}, [](Exec& x, const Node& n) {
			GameWorld::Fog fog = GameWorld::GetFog();
			fog.Params.Emission = glm::vec3(x.C(n, "Emission"));
			fog.Params.EmissionStrength = std::max(x.F(n, "Strength"), 0.0f);
			fog.Params.Absorption = glm::vec3(x.C(n, "Absorption"));
			GameWorld::SetFog(fog);
		}).Description = "Light the fog gives off and light it swallows";
		{
			Pins outputs = { P("Enabled", PinType::Bool), P("Color", PinType::Color), P("Density", PinType::Float), P("Anisotropy", PinType::Float), P("Height", PinType::Float), P("Falloff", PinType::Float), P("Distance", PinType::Float) };
			pure("BP.GetFog", "Get Fog", "World", 160.0f, {}, outputs, [](Exec& x, const Node& n) {
				const GameWorld::Fog fog = GameWorld::GetFog();
				x.SetB(n, "Enabled", fog.Enabled);
				x.SetC(n, "Color", glm::vec4(fog.Params.Color, 1.0f));
				x.SetF(n, "Density", fog.Params.Density);
				x.SetF(n, "Anisotropy", fog.Params.Anisotropy);
				x.SetF(n, "Height", fog.Params.Height);
				x.SetF(n, "Falloff", fog.Params.Falloff);
				x.SetF(n, "Distance", fog.Params.Distance);
			});
		}

		// ================ SKY ================
		action("BP.SetSky", "Set Sky", "World", 160.0f, { PF("Strength", 1.0f, 0.0f, 100.0f), PF("Rotation", 0.0f, -360.0f, 360.0f) }, {}, [](Exec& x, const Node& n) {
			GameWorld::SetSkyStrength(x.F(n, "Strength"));
			GameWorld::SetSkyRotation(x.F(n, "Rotation"));
		}).Description = "Rotation in degrees";
		action("BP.SetSkyColor", "Set Sky Color", "World", 170.0f, { P("Color", PinType::Color, glm::vec4(0.1f, 0.1f, 0.12f, 1.0f)) }, {}, [](Exec& x, const Node& n) {
			GameWorld::SetSkyColor(glm::vec3(x.C(n, "Color")));
		}).Description = "The sky when there is no sky image";
		pure("BP.GetSky", "Get Sky", "World", 150.0f, {}, { P("Strength", PinType::Float), P("Rotation", PinType::Float), P("Color", PinType::Color) }, [](Exec& x, const Node& n) {
			x.SetF(n, "Strength", GameWorld::GetSkyStrength());
			x.SetF(n, "Rotation", GameWorld::GetSkyRotation());
			x.SetC(n, "Color", glm::vec4(GameWorld::GetSkyColor(), 1.0f));
		});

		// ================ DAY AND NIGHT, CLOUDS ================
		action("BP.SetTimeOfDay", "Set Time of Day", "World", 170.0f, { PF("Hour", 12.0f, 0.0f, 24.0f) }, {}, [](Exec& x, const Node& n) {
			GameWorld::SetTimeOfDay(x.F(n, "Hour"));
		}).Description = "Hour of the World's Day Night Sky; the sun is highest at 12";
		action("BP.SetDayLength", "Set Day Length", "World", 170.0f, { PF("Minutes", 20.0f, 0.0f, 1440.0f) }, {}, [](Exec& x, const Node& n) {
			GameWorld::SetDayLength(x.F(n, "Minutes"));
		}).Description = "Minutes a whole day lasts; 0: the hour stands still";
		pure("BP.GetTimeOfDay", "Get Time of Day", "World", 170.0f, {}, { P("Hour", PinType::Float), P("Is Night", PinType::Bool), P("Sun Direction", PinType::Vec3), P("Day Length", PinType::Float) }, [](Exec& x, const Node& n) {
			const glm::vec3 sun = GameWorld::GetSunDirection();
			x.SetF(n, "Hour", GameWorld::GetTimeOfDay());
			x.SetB(n, "Is Night", sun.y < 0.0f);
			x.SetV(n, "Sun Direction", sun);
			x.SetF(n, "Day Length", GameWorld::GetDayLength());
		}).Description = "Sun Direction points toward the sun";
		{
			const CloudParams d;
			action("BP.SetClouds", "Set Clouds", "World", 180.0f, { P("Enabled", PinType::Bool, glm::vec4(1.0f)), PF("Coverage", d.Coverage, 0.0f, 1.0f), PF("Cloud Type", d.Type, 0.0f, 1.0f), PF("Density", d.Density, 0.0f, 10.0f), PF("Cirrus", d.Cirrus, 0.0f, 1.0f), PF("Absorption", d.Absorption, 0.0f, 1.0f) }, {}, [](Exec& x, const Node& n) {
				CloudParams c = GameWorld::GetClouds().Params;   // the rest stays as it is
				c.Coverage = x.F(n, "Coverage");
				c.Type = x.F(n, "Cloud Type");
				c.Density = x.F(n, "Density");
				c.Cirrus = x.F(n, "Cirrus");
				c.Absorption = x.F(n, "Absorption");
				GameWorld::SetClouds(x.B(n, "Enabled"), c);
			}).Description = "The Volumetric Clouds of the World. Cloud Type: 0 stratus, 1 tall cumulus";
			action("BP.SetStorm", "Set Storm", "World", 180.0f, { PF("Lightning", 10.0f, 0.0f, 40.0f), PF("Power", d.LightningPower, 0.0f, 10.0f), PF("Thunder", d.Thunder, 0.0f, 4.0f) }, {}, [](Exec& x, const Node& n) {
				const auto state = GameWorld::GetClouds();
				CloudParams c = state.Params;
				c.Lightning = std::max(x.F(n, "Lightning"), 0.0f);
				c.LightningPower = std::max(x.F(n, "Power"), 0.0f);
				c.Thunder = std::max(x.F(n, "Thunder"), 0.0f);
				GameWorld::SetClouds(state.Enabled, c);
			}).Description = "The lightning of the Volumetric Clouds. Lightning: strikes per minute (0: none)";
			action("BP.StrikeLightning", "Strike Lightning", "World", 180.0f, { P("Position", PinType::Vec3), PF("Power", 1.0f, 0.0f, 10.0f) }, {}, [](Exec& x, const Node& n) {
				GameWorld::StrikeLightning(x.V3(n, "Position"), x.F(n, "Power"));
			}).Description = "One lightning that ends at Position, with its thunder. It needs Volumetric Clouds; seen on this machine only";
		}

		// ================ PROJECT SETTINGS ================
		const char* pathHelp = "Path of the option as the project file names it, e.g. PostProcessPreferences.Exposure or Physics.Gravity. "
			"Also Window.Width, .Height, .VSync, .FrameRateLimit, .Mode (text: Windowed or Fullscreen), and User.<name> for values of the game";
		action("BP.SetSetting", "Set Setting", "Settings", 210.0f, { Str("Path", "PostProcessPreferences.Exposure"), PF("Value", 1.0f), P("Vector", PinType::Vec3) }, { P("Done", PinType::Bool) }, [](Exec& x, const Node& n) {
			x.SetB(n, "Done", SetNumbers(x.S(n, "Path"), x.F(n, "Value"), x.V3(n, "Vector")));
		}).Description = pathHelp;
		action("BP.SetSettingText", "Set Setting Text", "Settings", 210.0f, { Str("Path"), Str("Text") }, { P("Done", PinType::Bool) }, [](Exec& x, const Node& n) {
			SettingValue v;
			v.Text = x.S(n, "Text");
			x.SetB(n, "Done", GameSettings::Set(x.S(n, "Path"), v));
		}).Description = pathHelp;
		pure("BP.GetSetting", "Get Setting", "Settings", 210.0f, { Str("Path", "PostProcessPreferences.Exposure") }, { P("Value", PinType::Float), P("Vector", PinType::Vec3), P("Text", PinType::String), P("Found", PinType::Bool) }, [](Exec& x, const Node& n) {
			SettingValue v;
			const bool found = GameSettings::Get(x.S(n, "Path"), v);
			x.SetF(n, "Value", found ? v.Numbers[0] : 0.0f);
			x.SetV(n, "Vector", found ? glm::vec3(v.Numbers[0], v.Numbers[1], v.Numbers[2]) : glm::vec3(0.0f));
			x.SetS(n, "Text", found ? v.Text : std::string());
			x.SetB(n, "Found", found);
		}).Description = pathHelp;

		action("BP.SaveSetting", "Save Setting", "Settings", 210.0f, { Str("Path", "Window.Mode") }, { P("Done", PinType::Bool) }, [](Exec& x, const Node& n) {
			x.SetB(n, "Done", GameOptions::Save(x.S(n, "Path")));
		}).Description = "The next run of the game starts with the value this option has now";
		action("BP.ResetSetting", "Reset Setting", "Settings", 210.0f, { Str("Path") }, {}, [](Exec& x, const Node& n) {
			const std::string path = x.S(n, "Path");
			if (path.empty()) GameOptions::ResetAll();
			else GameOptions::Reset(path);
		}).Description = "Back to the value the game came with, and no longer saved. No path: every saved option";

		// ================ DATA TABLES ================
		pure("BP.TableValue", "Table Value", "Data", 210.0f, { Str("Table", "Data/Table.ludata"), Str("Row"), Str("Column") },
			{ P("Value", PinType::Float), P("Vector", PinType::Vec3), P("Text", PinType::String), P("Found", PinType::Bool) }, [](Exec& x, const Node& n) {
			const auto table = DataTableAsset::GetOrLoad(Project::ResolveAssetPath(x.S(n, "Table")));
			const std::string row = x.S(n, "Row"), column = x.S(n, "Column");
			const std::string* cell = table ? table->Find(row, column) : nullptr;
			float v[4] = {};
			if (cell) table->Numbers(row, column, v);
			x.SetF(n, "Value", v[0]);
			x.SetV(n, "Vector", glm::vec3(v[0], v[1], v[2]));
			x.SetS(n, "Text", cell ? *cell : std::string());
			x.SetB(n, "Found", cell != nullptr);
		}).Description = "A cell of a data table (.ludata, relative to the assets), by the names of its row and column";
		pure("BP.TableRow", "Table Row", "Data", 190.0f, { Str("Table", "Data/Table.ludata"), P("Index", PinType::Int) }, { P("Row", PinType::String), P("Count", PinType::Int) }, [](Exec& x, const Node& n) {
			const auto table = DataTableAsset::GetOrLoad(Project::ResolveAssetPath(x.S(n, "Table")));
			const int count = table ? static_cast<int>(table->Rows().size()) : 0, index = x.I(n, "Index");
			x.SetS(n, "Row", index >= 0 && index < count ? table->Rows()[static_cast<size_t>(index)].Name : std::string());
			x.SetF(n, "Count", static_cast<float>(count));
		}).Description = "The name of a row by its place (from 0) and how many there are: to go through a table";

		// ================ RENDER ENGINE ================
		action("BP.SetRenderEngine", "Set Render Engine", "Settings", 190.0f, { P("Path Tracer", PinType::Bool, glm::vec4(1.0f)) }, {}, [](Exec& x, const Node& n) {
			SettingValue v;
			v.Text = x.B(n, "Path Tracer") ? "PathTracer" : "Rasterizer";
			GameSettings::Set("Render.Engine", v);
		}).Description = "Draw the game with the path tracer (on) or the rasterizer (off)";
		pure("BP.IsPathTracing", "Is Path Tracing", "Settings", 150.0f, {}, { P("Path Tracer", PinType::Bool) }, [](Exec& x, const Node& n) {
			SettingValue v;
			x.SetB(n, "Path Tracer", GameSettings::Get("Render.Engine", v) && v.Text == "PathTracer");
		});

		// ================ BUILD ================
		pure("BP.BuildInfo", "Build Info", "Settings", 170.0f, {}, { P("Configuration", PinType::String), P("Profile", PinType::String),
			P("Platform", PinType::String), P("Shipping", PinType::Bool), P("Editor", PinType::Bool) }, [](Exec& x, const Node& n) {
			auto text = [](const char* path) { SettingValue v; return GameSettings::Get(path, v) ? v.Text : std::string(); };
			const std::string configuration = text("Build.Configuration");
			x.SetS(n, "Configuration", configuration);
			x.SetS(n, "Profile", text("Build.Profile"));
			x.SetS(n, "Platform", text("Build.Platform"));
			x.SetB(n, "Shipping", configuration == "Shipping");
			x.SetB(n, "Editor", configuration == "Editor");
		}).Description = "The build that runs: Editor (Play), Development or Shipping (a compiled game), its build profile and platform";

		// ================ DLSS FRAME GENERATION ================
		action("BP.SetFrameGeneration", "Set Frame Generation", "Settings", 190.0f, { P("On", PinType::Bool, glm::vec4(1.0f)) }, {}, [](Exec& x, const Node& n) {
			SettingValue v;
			v.Count = 1;
			v.Numbers[0] = x.B(n, "On") ? 1.0f : 2.0f;
			GameSettings::Set("PostProcessPreferences.FrameGeneration", v);
		}).Description = "DLSS Frame Generation on or off while playing (compiled games on NVIDIA RTX 40 or newer, when the project allows it)";
		pure("BP.FrameGeneration", "Frame Generation", "Settings", 170.0f, {}, { P("Available", PinType::Bool), P("On", PinType::Bool), P("Presented FPS", PinType::Float) },
			[](Exec& x, const Node& n) {
			SettingValue available, mode, fps;
			const bool can = GameSettings::Get("Render.FrameGenerationAvailable", available) && available.Numbers[0] > 0.5f;
			x.SetB(n, "Available", can);
			x.SetB(n, "On", can && GameSettings::Get("PostProcessPreferences.FrameGeneration", mode) && static_cast<int>(mode.Numbers[0]) == 1);
			x.SetF(n, "Presented FPS", GameSettings::Get("Render.PresentedFps", fps) ? fps.Numbers[0] : 0.0f);
		});
	}

}
