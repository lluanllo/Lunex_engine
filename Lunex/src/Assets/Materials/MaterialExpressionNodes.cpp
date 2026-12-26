#include "stpch.h"
#include "MaterialExpressionNodes.h"
#include "Renderer/Style/ShaderFiles.h"

namespace Lunex::MaterialGraph {

	using namespace Graph;

	namespace {
		ExprInput F(const char* name, float def = 0.0f, float min = 0.0f, float max = 0.0f) { return { name, 'f', glm::vec4(def), { min, max }, "" }; }
		ExprInput V(const char* name, const glm::vec3& def = glm::vec3(0.0f)) { return { name, 'v', glm::vec4(def, 0.0f), {}, "" }; }
		ExprInput C(const char* name, const glm::vec4& def = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f)) { return { name, 'c', def, {}, "" }; }
		ExprInput P(const char* name, float def = 0.0f) { return { name, 'p', glm::vec4(def, def, def, 1.0f), {}, "" }; }
		ExprInput IV(const char* name, const char* implicit) { return { name, 'v', glm::vec4(0.0f), {}, implicit }; }
		ExprInput IF(const char* name, const char* implicit) { return { name, 'f', glm::vec4(0.0f), {}, implicit }; }
		ExprInput UV() { return IV("UV", "vec3(LNX_UV, 0.0)"); }
		ExprOutput OF(const char* name, const char* expr) { return { name, 'f', expr }; }
		ExprOutput OV(const char* name, const char* expr) { return { name, 'v', expr }; }
		ExprOutput OC(const char* name, const char* expr) { return { name, 'c', expr }; }
		ExprOutput OP(const char* name, const char* expr) { return { name, 'p', expr }; }

		const char* kTime = "u_GraphParams[0].x";

		std::vector<ExprNode> BuildTable() {
			std::vector<ExprNode> t;
			auto add = [&](const char* type, const char* title, const char* category, std::vector<ExprInput> in, std::vector<ExprOutput> out,
				const char* description = "", const char* prelude = "") {
				ExprNode n;
				n.Type = std::string("Expr.") + type;
				n.Title = title; n.Category = category; n.Description = description;
				n.Inputs = std::move(in); n.Outputs = std::move(out); n.Prelude = prelude;
				t.push_back(std::move(n));
			};

			// ---------------- Math ----------------
			add("Lerp", "Lerp", "Math", { P("A", 0.0f), P("B", 1.0f), F("Alpha", 0.5f, 0.0f, 1.0f) }, { OP("Result", "mix(${A}, ${B}, ${Alpha})") },
				"Linear interpolation (Alpha is not clamped)");
			add("InverseLerp", "Inverse Lerp", "Math", { F("A", 0.0f), F("B", 1.0f), F("Value", 0.5f) }, { OF("Result", "((${Value} - ${A}) / ((${B} - ${A}) == 0.0 ? 1e-5 : (${B} - ${A})))") },
				"Where Value lies between A and B");
			add("If", "If", "Math", { F("A"), F("B"), P("A > B", 1.0f), P("A == B", 0.5f), P("A < B", 0.0f), F("Threshold", 0.0001f) },
				{ OP("Result", "(abs(${A} - ${B}) <= ${Threshold} ? ${A == B} : (${A} > ${B} ? ${A > B} : ${A < B}))") }, "Picks a value by comparing A and B");
			add("Switch", "Switch", "Math", { F("Condition", 0.0f, 0.0f, 1.0f), P("False", 0.0f), P("True", 1.0f) }, { OP("Result", "(${Condition} >= 0.5 ? ${True} : ${False})") });
			add("Saturate", "Saturate", "Math", { P("Value", 0.5f) }, { OP("Result", "clamp(${Value}, 0.0, 1.0)") }, "Clamp to 0..1");
			add("OneMinus", "One Minus", "Math", { P("Value", 0.5f) }, { OP("Result", "(${T}(1.0) - ${Value})") });
			add("Step", "Step", "Math", { P("Edge", 0.5f), P("Value", 0.5f) }, { OP("Result", "step(${Edge}, ${Value})") }, "0 below Edge, 1 above");
			add("SmoothStep", "Smooth Step", "Math", { F("Min", 0.0f), F("Max", 1.0f), P("Value", 0.5f) }, { OP("Result", "smoothstep(${T}(${Min}), ${T}(max(${Max}, ${Min} + 1e-5)), ${Value})") });
			add("Power", "Power", "Math", { P("Base", 0.5f), F("Exponent", 2.0f) }, { OP("Result", "pow(max(${Base}, ${T}(0.0)), ${T}(${Exponent}))") });
			add("AddNode", "Add", "Math", { P("A"), P("B") }, { OP("Result", "(${A} + ${B})") });
			add("SubtractNode", "Subtract", "Math", { P("A"), P("B") }, { OP("Result", "(${A} - ${B})") });
			add("MultiplyNode", "Multiply", "Math", { P("A", 1.0f), P("B", 1.0f) }, { OP("Result", "(${A} * ${B})") });
			add("DivideNode", "Divide", "Math", { P("A", 1.0f), P("B", 1.0f) }, { OP("Result", "(${A} / max(abs(${B}), ${T}(1e-5)) * (step(${T}(0.0), ${B}) * 2.0 - 1.0))") });
			add("Abs", "Abs", "Math", { P("Value") }, { OP("Result", "abs(${Value})") });
			add("Frac", "Frac", "Math", { P("Value") }, { OP("Result", "fract(${Value})") });
			add("FloorNode", "Floor", "Math", { P("Value") }, { OP("Result", "floor(${Value})") });
			add("CeilNode", "Ceil", "Math", { P("Value") }, { OP("Result", "ceil(${Value})") });
			add("Fmod", "Fmod", "Math", { P("A", 1.0f), P("B", 1.0f) }, { OP("Result", "mod(${A}, max(${B}, ${T}(1e-5)))") });
			add("MinNode", "Min", "Math", { P("A"), P("B") }, { OP("Result", "min(${A}, ${B})") });
			add("MaxNode", "Max", "Math", { P("A"), P("B") }, { OP("Result", "max(${A}, ${B})") });
			add("Posterize", "Posterize", "Math", { P("Value", 0.5f), F("Steps", 4.0f, 1.0f, 64.0f) }, { OP("Result", "(floor(${Value} * ${Steps}) / max(${Steps}, 1e-5))") }, "Quantizes to a number of steps");
			add("SineWave", "Sine", "Math", { IF("Time", kTime), F("Period", 1.0f), F("Min", 0.0f), F("Max", 1.0f) },
				{ OF("Result", "mix(${Min}, ${Max}, 0.5 + 0.5 * sin(${Time} * 6.2831853 / max(abs(${Period}), 1e-4)))") }, "Animated sine wave between Min and Max (Period in seconds)");
			add("DDX", "DDX", "Math", { P("Value") }, { OP("Result", "dFdx(${Value})") }, "Change of the value across one pixel (horizontal)");
			add("DDY", "DDY", "Math", { P("Value") }, { OP("Result", "dFdy(${Value})") }, "Change of the value across one pixel (vertical)");
			add("Append", "Append", "Math", { F("X"), F("Y"), F("Z"), F("W", 1.0f) }, { OC("Vector", "vec4(${X}, ${Y}, ${Z}, ${W})") }, "Builds a vector from scalars");
			add("Mask", "Component Mask", "Math", { C("Value") }, { OF("R", "${Value}.r"), OF("G", "${Value}.g"), OF("B", "${Value}.b"), OF("A", "${Value}.a"),
				OV("RG", "vec3(${Value}.rg, 0.0)"), OV("GB", "vec3(${Value}.gb, 0.0)"), OV("RB", "vec3(${Value}.rb, 0.0)") });
			add("Truncate", "Round", "Math", { P("Value") }, { OP("Result", "floor(${Value} + 0.5)") });
			add("SmoothUnion", "Smooth Min/Max", "Math", { F("A"), F("B"), F("Smoothness", 0.1f, 0.0f, 1.0f) },
				{ OF("Min", "lnx_soft_min(${A}, ${B}, ${Smoothness})"), OF("Max", "(-lnx_soft_min(-(${A}), -(${B}), ${Smoothness}))") });

			// ---------------- Color ----------------
			add("Desaturate", "Desaturation", "Color", { C("Color", glm::vec4(1.0f)), F("Fraction", 1.0f, 0.0f, 1.0f) }, { OC("Color", "vec4(mix(${Color}.rgb, vec3(lnx_luma(${Color}.rgb)), ${Fraction}), ${Color}.a)") });
			add("CheapContrast", "Cheap Contrast", "Color", { F("Value", 0.5f, 0.0f, 1.0f), F("Contrast", 0.5f) }, { OF("Result", "clamp(mix(-${Contrast}, 1.0 + ${Contrast}, ${Value}), 0.0, 1.0)") });
			add("HeightLerp", "Height Lerp", "Color", { C("A", glm::vec4(1.0f)), C("B"), F("Phase", 0.5f, 0.0f, 1.0f), F("Height", 0.5f, 0.0f, 1.0f), F("Contrast", 0.2f, 0.0f, 1.0f) },
				{ OC("Result", "mix(${A}, ${B}, lnx_height_blend(${Phase}, ${Height}, ${Contrast}))"), OF("Alpha", "lnx_height_blend(${Phase}, ${Height}, ${Contrast})") },
				"Blends two layers using a height map (sand between stones)");
			add("HueShift", "Hue Shift", "Color", { C("Color", glm::vec4(1.0f, 0.2f, 0.2f, 1.0f)), F("Shift", 0.0f, 0.0f, 1.0f) }, { OC("Color", "vec4(lnx_hue_shift(${Color}.rgb, ${Shift}), ${Color}.a)") });
			add("ThinFilm", "Iridescence", "Color", { F("Thickness", 400.0f, 0.0f, 1000.0f), F("IOR", 1.33f, 1.0f, 3.0f), IV("Normal", "LNX_NORMAL") },
				{ OC("Color", "vec4(lnx_thin_film(${Thickness}, ${IOR}, dot(normalize(${Normal}), normalize(LNX_VIEWPOS - LNX_POS))), 1.0)") }, "Soap bubble / oil interference colors");
			add("Lut", "Color Balance", "Color", { C("Color", glm::vec4(0.5f, 0.5f, 0.5f, 1.0f)), V("Lift", glm::vec3(0.0f)), V("Gamma", glm::vec3(1.0f)), V("Gain", glm::vec3(1.0f)) },
				{ OC("Color", "vec4(pow(max(${Color}.rgb * ${Gain} + ${Lift} * (1.0 - ${Color}.rgb), vec3(0.0)), 1.0 / max(${Gamma}, vec3(1e-3))), ${Color}.a)") });

			// ---------------- Coordinates ----------------
			add("Panner", "Panner", "Coordinates", { UV(), V("Speed", glm::vec3(0.1f, 0.0f, 0.0f)), IF("Time", kTime) }, { OV("UV", "(${UV} + ${Speed} * ${Time})") }, "Scrolls the coordinates over time");
			add("Rotator", "Rotator", "Coordinates", { UV(), V("Center", glm::vec3(0.5f, 0.5f, 0.0f)), F("Speed", 1.0f), F("Angle", 0.0f), IF("Time", kTime) },
				{ OV("UV", "vec3(lnx_rotate2d(${UV}.xy - ${Center}.xy, ${Angle} + ${Speed} * ${Time}) + ${Center}.xy, ${UV}.z)") }, "Spins the coordinates around Center");
			add("Flipbook", "Flipbook", "Coordinates", { UV(), F("Columns", 4.0f, 1.0f, 64.0f), F("Rows", 4.0f, 1.0f, 64.0f), F("Frame", 0.0f), F("FPS", 12.0f), IF("Time", kTime) },
				{ OV("UV", "vec3(lnx_flipbook(${UV}.xy, floor(${Columns}), floor(${Rows}), ${Frame} + ${Time} * ${FPS}), 0.0)"),
				  OV("Next UV", "vec3(lnx_flipbook(${UV}.xy, floor(${Columns}), floor(${Rows}), ${Frame} + ${Time} * ${FPS} + 1.0), 0.0)"),
				  OF("Blend", "fract(${Frame} + ${Time} * ${FPS})") }, "Sprite sheet animation (SubUV)");
			add("BumpOffset", "Bump Offset", "Coordinates", { UV(), F("Height", 0.5f, 0.0f, 1.0f), F("Height Ratio", 0.05f), F("Reference", 0.5f, 0.0f, 1.0f) },
				{ OV("UV", "vec3(${UV}.xy + (transpose(LNX_TBN) * normalize(LNX_VIEWPOS - LNX_POS)).xy * (${Height} - ${Reference}) * ${Height Ratio}, 0.0)") }, "Cheap parallax");
			add("Polar", "Polar Coordinates", "Coordinates", { UV(), V("Center", glm::vec3(0.5f, 0.5f, 0.0f)), F("Radial Scale", 1.0f), F("Length Scale", 1.0f) },
				{ OV("UV", "vec3(length(${UV}.xy - ${Center}.xy) * 2.0 * ${Radial Scale}, atan(${UV}.x - ${Center}.x, ${UV}.y - ${Center}.y) / 6.2831853 * ${Length Scale}, 0.0)"),
				  OF("Radius", "length(${UV}.xy - ${Center}.xy)"), OF("Angle", "(atan(${UV}.y - ${Center}.y, ${UV}.x - ${Center}.x) / 6.2831853 + 0.5)") });
			add("Twirl", "Twirl", "Coordinates", { UV(), V("Center", glm::vec3(0.5f, 0.5f, 0.0f)), F("Strength", 4.0f) },
				{ OV("UV", "vec3(lnx_rotate2d(${UV}.xy - ${Center}.xy, ${Strength} * length(${UV}.xy - ${Center}.xy)) + ${Center}.xy, 0.0)") });
			add("RadialShear", "Radial Shear", "Coordinates", { UV(), V("Center", glm::vec3(0.5f, 0.5f, 0.0f)), F("Strength", 2.0f) },
				{ OV("UV", "vec3(${UV}.xy + vec2(${UV}.y - ${Center}.y, -(${UV}.x - ${Center}.x)) * dot(${UV}.xy - ${Center}.xy, ${UV}.xy - ${Center}.xy) * ${Strength}, 0.0)") });
			add("Spherize", "Spherize", "Coordinates", { UV(), V("Center", glm::vec3(0.5f, 0.5f, 0.0f)), F("Strength", 2.0f) },
				{ OV("UV", "vec3(${UV}.xy + (${UV}.xy - ${Center}.xy) * pow(dot(${UV}.xy - ${Center}.xy, ${UV}.xy - ${Center}.xy), 2.0) * ${Strength}, 0.0)") });
			add("WorldAligned", "World Aligned UV", "Coordinates", { IV("Position", "LNX_POS"), IV("Normal", "LNX_NORMAL"), F("Size", 1.0f) },
				{ OV("UV", "vec3(lnx_world_uv(${Position}, ${Normal}) / max(abs(${Size}), 1e-4), 0.0)") }, "UVs from the world position (dominant axis): no stretching, continuous across objects");
			add("Pixelate", "Pixelate", "Coordinates", { UV(), F("Resolution", 64.0f, 1.0f, 2048.0f) }, { OV("UV", "vec3((floor(${UV}.xy * ${Resolution}) + 0.5) / ${Resolution}, 0.0)") });
			add("HexTiling", "Hex Tiling", "Coordinates", { UV(), F("Scale", 8.0f) },
				{ OF("Edge", "${id}_h.x"), OF("Cell Random", "${id}_h.y"), OV("Cell", "vec3(${id}_h.zw, 0.0)") }, "Hexagonal grid: distance to the edge and a random value per cell",
				"vec4 ${id}_h = lnx_hex(${UV}.xy * ${Scale});");

			// ---------------- Input ----------------
			add("WorldPosition", "World Position", "Input", {}, { OV("Position", "LNX_POS") });
			add("ObjectPosition", "Object Position", "Input", {}, { OV("Position", "LNX_MODEL[3].xyz"), OF("Radius", "max(length(LNX_MODEL[0].xyz), max(length(LNX_MODEL[1].xyz), length(LNX_MODEL[2].xyz)))") });
			add("CameraVector", "Camera Vector", "Input", {}, { OV("Vector", "normalize(LNX_VIEWPOS - LNX_POS)"), OF("Distance", "length(LNX_VIEWPOS - LNX_POS)") });
			add("ReflectionVector", "Reflection Vector", "Input", { IV("Normal", "LNX_NORMAL") }, { OV("Vector", "reflect(-normalize(LNX_VIEWPOS - LNX_POS), normalize(${Normal}))") });
			add("VertexNormal", "Vertex Normal", "Input", {}, { OV("World", "LNX_NORMAL"), OV("Tangent", "normalize(LNX_TBN[0])"), OV("Bitangent", "normalize(LNX_TBN[1])") });
			add("TwoSided", "Two Sided Sign", "Input", {}, { OF("Sign", "(gl_FrontFacing ? 1.0 : -1.0)"), OF("Front", "(gl_FrontFacing ? 1.0 : 0.0)") }, "+1 on front faces, -1 on back faces");
			add("FresnelUE", "Fresnel (Exponent)", "Input", { F("Exponent", 5.0f), F("Base Reflect", 0.04f, 0.0f, 1.0f), IV("Normal", "LNX_NORMAL") },
				{ OF("Fac", "(${Base Reflect} + (1.0 - ${Base Reflect}) * pow(clamp(1.0 - abs(dot(normalize(${Normal}), normalize(LNX_VIEWPOS - LNX_POS))), 0.0, 1.0), ${Exponent}))") },
				"Rim factor with a free exponent");
			add("DistanceFade", "Camera Distance Fade", "Input", { F("Start", 1.0f), F("End", 10.0f) }, { OF("Fac", "clamp((length(LNX_VIEWPOS - LNX_POS) - ${Start}) / max(${End} - ${Start}, 1e-4), 0.0, 1.0)") });
			add("SlopeMask", "Slope Mask", "Input", { IV("Normal", "LNX_NORMAL"), V("Up", glm::vec3(0.0f, 1.0f, 0.0f)), F("Threshold", 0.7f, 0.0f, 1.0f), F("Falloff", 0.1f, 0.0f, 1.0f) },
				{ OF("Mask", "smoothstep(${Threshold} - ${Falloff}, ${Threshold} + ${Falloff} + 1e-4, dot(normalize(${Normal}), normalize(${Up})))") }, "Snow on top, moss on one side...");

			// ---------------- Masks & shapes ----------------
			add("SphereMask", "Sphere Mask", "Mask", { IV("Position", "LNX_POS"), V("Center"), F("Radius", 1.0f), F("Hardness", 0.5f, 0.0f, 1.0f) },
				{ OF("Mask", "clamp((1.0 - distance(${Position}, ${Center}) / max(${Radius}, 1e-4)) / max(1.0 - ${Hardness}, 1e-4), 0.0, 1.0)") });
			add("BoxMask", "Box Mask", "Mask", { IV("Position", "LNX_POS"), V("Center"), V("Size", glm::vec3(1.0f)), F("Falloff", 0.2f) },
				{ OF("Mask", "(1.0 - clamp(lnx_box_dist(${Position} - ${Center}, ${Size} * 0.5) / max(${Falloff}, 1e-4), 0.0, 1.0))") });
			add("Ellipse", "Ellipse", "Mask", { UV(), F("Width", 0.5f, 0.0f, 1.0f), F("Height", 0.5f, 0.0f, 1.0f) }, { OF("Mask", "lnx_aa(1.0 - length((${UV}.xy * 2.0 - 1.0) / max(vec2(${Width}, ${Height}), vec2(1e-4))))") });
			add("Rectangle", "Rounded Rectangle", "Mask", { UV(), F("Width", 0.5f, 0.0f, 1.0f), F("Height", 0.5f, 0.0f, 1.0f), F("Radius", 0.1f, 0.0f, 1.0f) },
				{ OF("Mask", "lnx_aa(-lnx_round_rect(${UV}.xy * 2.0 - 1.0, vec2(${Width}, ${Height}), ${Radius}))") });
			add("Polygon", "Polygon", "Mask", { UV(), F("Sides", 6.0f, 3.0f, 32.0f), F("Size", 0.6f, 0.0f, 1.0f) }, { OF("Mask", "lnx_aa(${Size} - lnx_polygon(${UV}.xy * 2.0 - 1.0, ${Sides}))") });
			add("Ring", "Ring", "Mask", { UV(), F("Radius", 0.35f, 0.0f, 1.0f), F("Thickness", 0.05f, 0.0f, 0.5f) }, { OF("Mask", "lnx_aa(${Thickness} - abs(length(${UV}.xy - 0.5) - ${Radius}))") });
			add("GridLines", "Grid", "Mask", { UV(), F("Scale", 10.0f), F("Thickness", 0.05f, 0.0f, 1.0f) }, { OF("Mask", "lnx_grid(${UV}.xy * ${Scale}, ${Thickness})") }, "Antialiased grid lines");
			add("Stripes", "Stripes", "Mask", { UV(), F("Scale", 10.0f), F("Angle", 0.0f), F("Width", 0.5f, 0.0f, 1.0f) },
				{ OF("Mask", "lnx_aa(${Width} * 0.5 - abs(fract(dot(${UV}.xy, vec2(cos(${Angle}), sin(${Angle}))) * ${Scale}) - 0.5))") });
			add("Dither", "Dither", "Mask", { F("Alpha", 0.5f, 0.0f, 1.0f) }, { OF("Result", "(${Alpha} > lnx_ign(gl_FragCoord.xy) ? 1.0 : 0.0)") }, "Screen-door transparency: plug it into Alpha of an opaque material");
			add("EdgeWear", "Edge Wear", "Mask", { IV("Normal", "LNX_NORMAL"), F("Width", 1.0f), F("Contrast", 4.0f) },
				{ OF("Mask", "clamp(length(fwidth(normalize(${Normal}))) * ${Width} * ${Contrast}, 0.0, 1.0)") }, "Highlights where the normal bends (screen-space curvature)");

			// ---------------- Normals ----------------
			add("BlendNormals", "Blend Normals", "Vector", { IV("A", "LNX_NORMAL"), IV("B", "LNX_NORMAL") }, { OV("Normal", "normalize(normalize(${A}) + normalize(${B}) - LNX_NORMAL)") }, "Combines two normal maps (world space)");
			add("FlattenNormal", "Flatten Normal", "Vector", { IV("Normal", "LNX_NORMAL"), F("Flatness", 0.5f, 0.0f, 1.0f) }, { OV("Normal", "normalize(mix(normalize(${Normal}), LNX_NORMAL, ${Flatness}))") });
			add("NormalFromHeight", "Normal From Height", "Vector", { F("Height", 0.0f), F("Strength", 1.0f) }, { OV("Normal", "lnx_normal_from_height(${Height}, ${Strength})") }, "Normal of a procedural height (screen derivatives)");
			add("TransformTangent", "Tangent To World", "Vector", { V("Vector", glm::vec3(0.0f, 0.0f, 1.0f)) }, { OV("World", "(LNX_TBN * ${Vector})") });

			// ---------------- Effects ----------------
			add("FuzzyShading", "Fuzzy Shading", "Effects", { C("Color", glm::vec4(0.5f, 0.1f, 0.1f, 1.0f)), IV("Normal", "LNX_NORMAL"), F("Core Darkness", 0.8f, 0.0f, 1.0f), F("Power", 4.0f), F("Edge Brightness", 0.5f, 0.0f, 2.0f) },
				{ OC("Color", "vec4(lnx_fuzzy(${Color}.rgb, dot(normalize(${Normal}), normalize(LNX_VIEWPOS - LNX_POS)), ${Core Darkness}, ${Power}, ${Edge Brightness}), 1.0)") }, "Velvet / moss base color");
			add("RimLight", "Rim Light", "Effects", { C("Color", glm::vec4(0.3f, 0.6f, 1.0f, 1.0f)), F("Power", 3.0f), F("Intensity", 1.0f) },
				{ OC("Color", "vec4(${Color}.rgb * pow(clamp(1.0 - dot(LNX_NORMAL, normalize(LNX_VIEWPOS - LNX_POS)), 0.0, 1.0), ${Power}) * ${Intensity}, 1.0)") });
			add("Dissolve", "Dissolve", "Effects", { F("Noise", 0.5f, 0.0f, 1.0f), F("Amount", 0.3f, 0.0f, 1.0f), F("Edge Width", 0.05f, 0.0f, 0.5f), C("Edge Color", glm::vec4(1.0f, 0.4f, 0.05f, 1.0f)) },
				{ OF("Alpha", "step(${Amount}, ${Noise})"), OC("Edge", "vec4(${Edge Color}.rgb * (1.0 - smoothstep(0.0, max(${Edge Width}, 1e-4), ${Noise} - ${Amount})), 1.0)"), }, "Alpha + glowing edge from a noise");
			add("Hologram", "Scanlines", "Effects", { IV("Position", "LNX_POS"), F("Density", 40.0f), F("Speed", 2.0f), F("Sharpness", 2.0f) },
				{ OF("Mask", "pow(0.5 + 0.5 * sin(${Position}.y * ${Density} - u_GraphParams[0].x * ${Speed}), max(${Sharpness}, 0.01))") });
			add("Caustics", "Caustics", "Effects", { UV(), F("Scale", 5.0f), F("Speed", 1.0f), F("Sharpness", 6.0f) },
				{ OF("Value", "lnx_caustics(${UV}.xy * ${Scale}, u_GraphParams[0].x * ${Speed}, ${Sharpness})") }, "Animated water caustics");
			add("Random", "Random", "Effects", { IV("Seed", "vec3(LNX_OBJECT_ID)"), F("Min", 0.0f), F("Max", 1.0f) }, { OF("Value", "mix(${Min}, ${Max}, lnx_hash13(${Seed}))"), OC("Color", "vec4(lnx_hash13(${Seed}), lnx_hash13(${Seed} + 17.3), lnx_hash13(${Seed} + 41.7), 1.0)") },
				"Random value per seed (default: one per object)");
			return t;
		}

		PinType ToPinType(char c) { return c == 'v' ? PinType::Vec3 : c == 'c' ? PinType::Color : PinType::Float; }
		glm::vec4 HeaderColor(const std::string& category) {
			if (category == "Input") return { 0.514f, 0.192f, 0.290f, 1.0f };
			if (category == "Color") return { 0.427f, 0.412f, 0.153f, 1.0f };
			if (category == "Vector") return { 0.235f, 0.235f, 0.514f, 1.0f };
			if (category == "Coordinates") return { 0.475f, 0.275f, 0.114f, 1.0f };
			if (category == "Mask") return { 0.30f, 0.20f, 0.45f, 1.0f };
			if (category == "Effects") return { 0.12f, 0.42f, 0.40f, 1.0f };
			return { 0.141f, 0.384f, 0.514f, 1.0f };
		}
	}

	bool ExprNode::IsPoly() const {
		for (const auto& i : Inputs) if (i.Type == 'p') return true;
		for (const auto& o : Outputs) if (o.Type == 'p') return true;
		return false;
	}

	const std::vector<ExprNode>& GetExpressionNodes() {
		static const std::vector<ExprNode> table = BuildTable();
		return table;
	}

	const ExprNode* FindExpressionNode(const std::string& type) {
		if (type.rfind("Expr.", 0) != 0) return nullptr;
		for (const auto& n : GetExpressionNodes()) if (n.Type == type) return &n;
		return nullptr;
	}

	std::string PolyPinName(const std::string& name, const std::string& dataType) {
		return dataType == "Float" ? name : name + " " + dataType;
	}

	void RegisterExpressionNodes(NodeRegistry& registry) {
		static const char* kTypes[] = { "Float", "Vector", "Color" };
		static const PinType kPinTypes[] = { PinType::Float, PinType::Vec3, PinType::Color };
		for (const ExprNode& node : GetExpressionNodes()) {
			NodeTypeInfo info;
			info.TypeName = node.Type;
			info.Title = node.Title;
			info.Category = node.Category;
			info.HeaderColor = HeaderColor(node.Category);
			info.Width = node.Width;
			info.Description = node.Description;
			const ExprNode* def = &node;
			info.Build = [def](Node& n) {
				for (const auto& o : def->Outputs) {
					if (o.Type != 'p') { Pin p; p.Name = o.Name; p.Type = ToPinType(o.Type); n.Outputs.push_back(p); continue; }
					for (int k = 0; k < 3; k++) { Pin p; p.Name = PolyPinName(o.Name, kTypes[k]); p.Label = o.Name; p.Type = kPinTypes[k]; n.Outputs.push_back(p); }
				}
				for (const auto& i : def->Inputs) {
					auto make = [&](const std::string& name, PinType type) {
						Pin p;
						p.Name = name; p.Label = i.Name; p.Type = type; p.DefaultValue = i.Default; p.Range = i.Range;
						p.HideValue = !i.Implicit.empty();
						n.Inputs.push_back(p);
					};
					if (i.Type != 'p') make(i.Name, ToPinType(i.Type));
					else for (int k = 0; k < 3; k++) make(PolyPinName(i.Name, kTypes[k]), kPinTypes[k]);
				}
				if (def->IsPoly()) n.Properties["Data Type"] = "Float";
			};
			if (node.IsPoly()) {
				info.Enums = { { "Data Type", { "Float", "Vector", "Color" } } };
				info.PinVisible = [def](const Node& n, const Pin& pin) {
					auto it = n.Properties.find("Data Type");
					const std::string type = it != n.Properties.end() ? it->second : "Float";
					auto visible = [&](const auto& sockets) {
						for (const auto& s : sockets) {
							if (s.Type != 'p') { if (s.Name == pin.Name) return true; }
							else if (PolyPinName(s.Name, type) == pin.Name) return true;
						}
						return false;
					};
					return visible(def->Inputs) || visible(def->Outputs);
				};
			}
			registry.Register(info);
		}

		// Texture / code nodes
		{
			NodeTypeInfo info;
			info.TypeName = ParallaxNode;
			info.Title = "Parallax Occlusion";
			info.Category = "Coordinates";
			info.HeaderColor = HeaderColor("Coordinates");
			info.Width = 240.0f;
			info.Description = "Ray-marched height map: plug UV into the Vector of the material's textures";
			info.Build = [](Node& n) {
				Pin uv; uv.Name = "UV"; uv.Type = PinType::Vec3;
				Pin height; height.Name = "Height"; height.Type = PinType::Float;
				n.Outputs = { uv, height };
				Pin in; in.Name = "Vector"; in.Type = PinType::Vec3; in.HideValue = true;
				Pin scale; scale.Name = "Scale"; scale.Type = PinType::Float; scale.DefaultValue = glm::vec4(0.05f); scale.Range = { 0.0f, 0.3f };
				Pin steps; steps.Name = "Steps"; steps.Type = PinType::Float; steps.DefaultValue = glm::vec4(24.0f); steps.Range = { 4.0f, 96.0f };
				n.Inputs = { in, scale, steps };
				n.Properties["Path"] = "";
				n.Properties["Color Space"] = "Non-Color";
			};
			registry.Register(info);
		}
		{
			NodeTypeInfo info;
			info.TypeName = CustomCodeNode;
			info.Title = "Custom GLSL";
			info.Category = "Effects";
			info.HeaderColor = HeaderColor("Effects");
			info.Width = 200.0f;
			info.Description = "Your own GLSL: function body with vec4 A, B, C, D, float time, vec2 uv, vec3 pos, vec3 normal, vec3 view. Must return a vec4";
			info.Build = [](Node& n) {
				Pin color; color.Name = "Color"; color.Type = PinType::Color;
				Pin value; value.Name = "Value"; value.Type = PinType::Float;
				n.Outputs = { color, value };
				for (const char* name : { "A", "B", "C", "D" }) { Pin p; p.Name = name; p.Type = PinType::Color; p.DefaultValue = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f); n.Inputs.push_back(p); }
				n.Properties["Code"] = "return vec4(uv, 0.5 + 0.5 * sin(time), 1.0);";
			};
			registry.Register(info);
		}
		{
			NodeTypeInfo info;
			info.TypeName = ShaderFileNode;
			info.Title = "Shader File";
			info.Category = "Shader";
			info.HeaderColor = HeaderColor("Shader");
			info.Width = 220.0f;
			info.Description = "A surface shader of yours (.lushader). Its values are the inputs of the node";
			info.Build = [](Node& n) {
				Pin bsdf; bsdf.Name = "BSDF"; bsdf.Type = PinType::Shader;
				n.Outputs = { bsdf };
				n.Properties["Path"] = "";
			};
			info.Sockets = [](Node& n) {
				if (n.Properties["Path"].empty()) return true;
				// (the last version without errors: a line half written does not take the links away)
				const Ref<ShaderFile> file = ShaderFiles::Get(n.Properties["Path"]);
				const auto code = file ? file->Good() : nullptr;
				if (!code || code->Kind != ShaderKind::Surface) return false;
				constexpr PinType types[] = { PinType::Float, PinType::Float, PinType::Float, PinType::Vec2, PinType::Vec3, PinType::Color };
				for (const ShaderValue& v : code->Values) {
					if (v.Kind == ShaderValue::Type::Texture) continue;
					Pin p;
					p.Name = v.Name;
					p.Type = v.Color ? PinType::Color : types[static_cast<int>(v.Kind)];
					p.DefaultValue = v.Color && v.Kind == ShaderValue::Type::Vec3 ? glm::vec4(glm::vec3(v.Default), 1.0f) : v.Default;
					p.Range = v.Kind == ShaderValue::Type::Bool ? glm::vec2(0.0f, 1.0f) : v.Range;
					n.Inputs.push_back(p);
				}
				return true;
			};
			registry.Register(info);
		}
	}

	const char* GetExpressionLibrary() {
		return R"GLSL(
// ---------------- expression nodes ----------------
float lnx_soft_min(float a, float b, float k) { if (k <= 0.0) return min(a, b); float h = clamp(0.5 + 0.5 * (b - a) / k, 0.0, 1.0); return mix(b, a, h) - k * h * (1.0 - h); }
float lnx_height_blend(float phase, float height, float contrast) { return clamp((height - (1.0 - phase) + 0.5 * contrast) / max(contrast, 1e-4) * step(1e-5, phase) + step(0.99999, phase), 0.0, 1.0); }
vec3 lnx_hue_shift(vec3 c, float s) {
	float a = s * 6.2831853;
	vec3 k = vec3(0.57735);
	return c * cos(a) + cross(k, c) * sin(a) + k * dot(k, c) * (1.0 - cos(a));
}
vec3 lnx_thin_film(float nm, float ior, float c) {
	float cosT = sqrt(max(1.0 - (1.0 - c * c) / (ior * ior), 0.0));
	float path = 2.0 * ior * nm * cosT;
	vec3 phase = 6.2831853 * path / vec3(650.0, 532.0, 450.0) + 3.14159265;
	return (0.5 + 0.5 * cos(phase)) * clamp(nm / 50.0, 0.0, 1.0);
}
vec2 lnx_rotate2d(vec2 p, float a) { float s = sin(a), c = cos(a); return vec2(c * p.x - s * p.y, s * p.x + c * p.y); }
vec2 lnx_flipbook(vec2 uv, float cols, float rows, float frame) {
	cols = max(cols, 1.0); rows = max(rows, 1.0);
	float f = mod(floor(frame), cols * rows);
	return (fract(uv) + vec2(mod(f, cols), rows - 1.0 - floor(f / cols))) / vec2(cols, rows);
}
vec2 lnx_world_uv(vec3 p, vec3 n) { vec3 a = abs(n); return a.y >= a.x && a.y >= a.z ? p.xz : (a.x >= a.z ? p.zy : p.xy); }
float lnx_hash13(vec3 p) { p = fract(p * 0.1031); p += dot(p, p.zyx + 31.32); return fract((p.x + p.y) * p.z); }
vec4 lnx_hex(vec2 p) {
	const vec2 s = vec2(1.0, 1.7320508);
	vec4 c = floor(vec4(p, p - vec2(0.5, 1.0)) / s.xyxy) + 0.5;
	vec4 h = vec4(p - c.xy * s, p - (c.zw + 0.5) * s);
	vec4 r = dot(h.xy, h.xy) < dot(h.zw, h.zw) ? vec4(h.xy, c.xy) : vec4(h.zw, c.zw + 0.5);
	vec2 q = abs(r.xy);
	return vec4((0.5 - max(dot(q, s * 0.5), q.x)) * 2.0, lnx_hash13(vec3(r.zw, 7.0)), r.zw);
}
float lnx_box_dist(vec3 p, vec3 b) { vec3 q = abs(p) - b; return length(max(q, vec3(0.0))); }
float lnx_aa(float d) { return clamp(d / max(fwidth(d), 1e-5) + 0.5, 0.0, 1.0); }
float lnx_round_rect(vec2 p, vec2 size, float r) { r = min(r, min(size.x, size.y)); vec2 q = abs(p) - size + r; return length(max(q, vec2(0.0))) + min(max(q.x, q.y), 0.0) - r; }
float lnx_polygon(vec2 p, float sides) { float a = atan(p.x, p.y) + 3.14159265; float r = 6.2831853 / max(floor(sides), 3.0); return cos(floor(0.5 + a / r) * r - a) * length(p); }
float lnx_grid(vec2 p, float thickness) { vec2 d = abs(fract(p - 0.5) - 0.5); vec2 w = max(fwidth(p), vec2(1e-5)); vec2 l = clamp((thickness * 0.5 - d) / w + 0.5, 0.0, 1.0); return max(l.x, l.y); }
float lnx_ign(vec2 p) { return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))); }
vec3 lnx_normal_from_height(float h, float strength) {
	vec3 dx = dFdx(LNX_POS), dy = dFdy(LNX_POS), n = LNX_NORMAL;
	vec3 r1 = cross(dy, n), r2 = cross(n, dx);
	float det = dot(dx, r1);
	vec3 g = sign(det) * (dFdx(h) * r1 + dFdy(h) * r2) * strength;
	return normalize(abs(det) * n - g + n * 1e-9);
}
vec3 lnx_fuzzy(vec3 color, float ndv, float core, float power, float edge) {
	float f = pow(clamp(1.0 - abs(ndv), 0.0, 1.0), power);
	return color * ((1.0 - core * (1.0 - f)) + f * edge);
}
float lnx_caustics(vec2 uv, float t, float sharpness) {
	vec2 p = mod(uv * 6.2831853, 6.2831853) - 250.0;
	vec2 i = p;
	float c = 1.0;
	for (int n = 0; n < 5; n++) {
		float k = t * (1.0 - 3.5 / float(n + 1));
		i = p + vec2(cos(k - i.x) + sin(k + i.y), sin(k - i.y) + cos(k + i.x));
		c += 1.0 / length(vec2(p.x / (sin(i.x + k) / 0.005), p.y / (cos(i.y + k) / 0.005)));
	}
	c = 1.17 - pow(c / 5.0, 1.4);
	return clamp(pow(abs(c), max(sharpness, 0.1)), 0.0, 1.0);
}
vec3 lnx_parallax(sampler2D tex, vec2 uv, float scale, float steps) {
	vec3 v = normalize(transpose(LNX_TBN) * normalize(LNX_VIEWPOS - LNX_POS));
	float count = clamp(steps, 4.0, 96.0);
	float layer = 1.0 / count;
	vec2 delta = v.xy / max(abs(v.z), 0.15) * scale * layer;
	vec2 gx = dFdx(uv), gy = dFdy(uv);
	vec2 p = uv;
	float depth = 0.0, d = 1.0 - textureGrad(tex, p, gx, gy).r;
	for (int i = 0; i < 96 && depth < d; i++) {
		p -= delta;
		depth += layer;
		d = 1.0 - textureGrad(tex, p, gx, gy).r;
	}
	vec2 prev = p + delta;
	float after = d - depth, before = (1.0 - textureGrad(tex, prev, gx, gy).r) - depth + layer;
	float w = clamp(after / (after - before + 1e-5), 0.0, 1.0);
	p = mix(p, prev, w);
	return vec3(p, 1.0 - d);
}
)GLSL";
	}

}
