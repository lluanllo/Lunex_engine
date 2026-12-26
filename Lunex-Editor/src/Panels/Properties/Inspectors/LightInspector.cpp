#include "stpch.h"
#include "Panels/Properties/Inspectors.h"

#include "Renderer/Sky/SkyState.h"
#include "UI/LunexUI.h"
#include "UI/Components/ComponentDrawer.h"
#include "UI/Controls/PropertyFields.h"
#include "UI/Graph/MaterialSurfaceUI.h"
#include "UI/Graph/NodeWidgets.h"
#include "Panels/ContentBrowser/ContentBrowserPayload.h"
#include "Panels/AnimationEditorPanel.h"
#include "Panels/BlueprintEditorPanel.h"
#include "Panels/AudioEditorPanel.h"
#include "Scripting/ScriptingEngine.h"
#include "Scripting/ScriptBuild.h"
#include "Scripting/ScriptReflection.h"
#include "Assets/Materials/MaterialRegistry.h"
#include "Assets/Animation/AnimationAsset.h"
#include "Assets/Mesh/MeshAsset.h"
#include "Project/ProjectManager.h"
#include "Project/Project.h"
#include "Scene/Components.h"

#include <glm/gtc/type_ptr.hpp>
#include <imgui.h>

#include <algorithm>
#include <filesystem>

// Light

namespace Lunex::Inspectors {

	void DrawLight(Entity entity, InspectorContext&) {
		using namespace UI;
		
		ComponentDrawer::Draw<LightComponent>("Light", entity, [](auto& component) {
			ComponentDrawer::DrawSectionHeader("", "Light Type");
			ComponentDrawer::BeginIndent();

			const char* lightTypes[] = { "Directional", "Point", "Spot" };
			int currentType = (int)component.GetType();

			if (PropertyDropdown("Type", currentType, lightTypes, 3, "Type of light source")) {
				component.SetType((LightType)currentType);
			}

			ComponentDrawer::EndIndent();

			ComponentDrawer::DrawSectionHeader("", "Appearance");
			ComponentDrawer::BeginIndent();

			glm::vec3 color = component.GetColor();
			if (PropertyColor("Color", color, "Light color")) {
				component.SetColor(color);
			}

			float intensity = component.GetIntensity();
			if (PropertyFloat("Intensity", intensity, 0.1f, 0.0f, 100.0f, "Light brightness")) {
				component.SetIntensity(intensity);
			}

			ComponentDrawer::EndIndent();

			if (component.GetType() == LightType::Point || component.GetType() == LightType::Spot) {
				ComponentDrawer::DrawSectionHeader("", "Range & Attenuation");
				ComponentDrawer::BeginIndent();

				float range = component.GetRange();
				if (PropertyFloat("Range", range, 0.1f, 0.1f, 1000.0f, "Maximum light distance")) {
					component.SetRange(range);
				}

				glm::vec3 attenuation = component.GetAttenuation();
				if (PropertyVec3("Attenuation", attenuation, 0.01f, "Constant, Linear, Quadratic")) {
					component.SetAttenuation(attenuation);
				}

				ComponentDrawer::EndIndent();
			}

			if (component.GetType() == LightType::Spot) {
				ComponentDrawer::DrawSectionHeader("", "Spotlight Cone");
				ComponentDrawer::BeginIndent();

				float innerAngle = component.GetInnerConeAngle();
				if (PropertySlider("Inner Angle", innerAngle, 0.0f, 90.0f, "%.1f", "Inner cone angle (full brightness)")) {
					component.SetInnerConeAngle(innerAngle);
				}

				float outerAngle = component.GetOuterConeAngle();
				if (PropertySlider("Outer Angle", outerAngle, 0.0f, 90.0f, "%.1f", "Outer cone angle (fades to zero)")) {
					component.SetOuterConeAngle(outerAngle);
				}

				ComponentDrawer::EndIndent();
			}
			
			if (component.GetType() == LightType::Directional) {
				ComponentDrawer::DrawSectionHeader("", "Sun / Sky");
				ComponentDrawer::BeginIndent();
				
				if (const DaySkyFrame& day = WorldDaySky::Get(); day.Active && day.LightsScene) {
					TextWrapped(day.FollowsLight ? "The sun of the World's sky follows this light, and the air colors it (Settings > World)."
						: "The World's Day Night Sky moves the sun of the scene: its direction, color and strength come from the hour (Settings > World).", TextVariant::Muted);
					AddSpacing(SpacingValues::XS);
				}
				bool isSunLight = component.IsSunLight();
				if (PropertyCheckbox("Is Sun Light", isSunLight, "Mark this light as the primary sun that controls the skybox")) {
					component.SetIsSunLight(isSunLight);
				}
				
				if (isSunLight) {
					AddSpacing(SpacingValues::XS);
					
					bool linkToSkybox = component.GetLinkToSkyboxRotation();
					if (PropertyCheckbox("Link to Skybox", linkToSkybox, "Skybox rotation follows this light's direction")) {
						component.SetLinkToSkyboxRotation(linkToSkybox);
					}
					
					float skyboxMult = component.GetSkyboxIntensityMultiplier();
					if (PropertyFloat("Skybox Intensity", skyboxMult, 0.01f, 0.0f, 10.0f, "Multiplier for skybox brightness")) {
						component.SetSkyboxIntensityMultiplier(skyboxMult);
					}
					
					AddSpacing(SpacingValues::XS);
					Separator();
					AddSpacing(SpacingValues::XS);
					
					bool contributeAmbient = component.GetContributeToAmbient();
					if (PropertyCheckbox("Contribute to Ambient", contributeAmbient, "Add ambient light from sky")) {
						component.SetContributeToAmbient(contributeAmbient);
					}
					
					if (contributeAmbient) {
						float ambientContrib = component.GetAmbientContribution();
						if (PropertySlider("Ambient Amount", ambientContrib, 0.0f, 1.0f, "%.2f", "Amount of ambient light from sky")) {
							component.SetAmbientContribution(ambientContrib);
						}
						
						glm::vec3 groundColor = component.GetGroundColor();
						if (PropertyColor("Ground Color", groundColor, "Color for hemisphere ambient (bottom)")) {
							component.SetGroundColor(groundColor);
						}
					}
					
					AddSpacing(SpacingValues::XS);
					Separator();
					AddSpacing(SpacingValues::XS);
					
					TextWrapped("Sun Disk (Procedural Sky - Coming Soon)", TextVariant::Muted);
					
					BeginDisabled(true);
					bool renderSunDisk = component.GetRenderSunDisk();
					PropertyCheckbox("Render Sun Disk", renderSunDisk, "Show sun disk in procedural sky");
					
					if (renderSunDisk) {
						float diskSize = component.GetSunDiskSize();
						PropertyFloat("Disk Size", diskSize, 0.1f, 0.1f, 10.0f, "Size of the sun disk");
						
						float diskIntensity = component.GetSunDiskIntensity();
						PropertyFloat("Disk Intensity", diskIntensity, 0.1f, 0.0f, 100.0f, "Brightness of the sun disk");
					}
					EndDisabled();
					
					AddSpacing(SpacingValues::XS);
					Separator();
					AddSpacing(SpacingValues::XS);
					
					TextWrapped("Atmosphere (Procedural Sky - Coming Soon)", TextVariant::Muted);
					
					BeginDisabled(true);
					bool affectAtmo = component.GetAffectAtmosphere();
					PropertyCheckbox("Affect Atmosphere", affectAtmo, "Light affects atmospheric scattering");
					
					if (affectAtmo) {
						float atmoDensity = component.GetAtmosphericDensity();
						PropertyFloat("Density", atmoDensity, 0.01f, 0.0f, 5.0f, "Atmospheric density");
					}
					EndDisabled();
					
					AddSpacing(SpacingValues::XS);
					Separator();
					AddSpacing(SpacingValues::XS);
					
					TextWrapped("Time of Day (Coming Soon)", TextVariant::Muted);
					
					BeginDisabled(true);
					bool useTimeOfDay = component.GetUseTimeOfDay();
					PropertyCheckbox("Use Time of Day", useTimeOfDay, "Animate sun position based on time");
					
					if (useTimeOfDay) {
						float timeOfDay = component.GetTimeOfDay();
						PropertySlider("Time", timeOfDay, 0.0f, 24.0f, "%.1f h", "Current time (0-24 hours)");
						
						float timeSpeed = component.GetTimeOfDaySpeed();
						PropertyFloat("Speed", timeSpeed, 0.1f, 0.0f, 100.0f, "Time speed multiplier");
					}
					EndDisabled();
				}
				
				ComponentDrawer::EndIndent();
			}

			ComponentDrawer::DrawSectionHeader("", "Shadows");
			ComponentDrawer::BeginIndent();

			bool castShadows = component.GetCastShadows();
			if (PropertyCheckbox("Cast Shadows", castShadows, "Enable shadow casting")) {
				component.SetCastShadows(castShadows);
			}

			ComponentDrawer::EndIndent();
		});
	}

}
