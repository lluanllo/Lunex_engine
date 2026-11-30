#pragma once

/**
 * @file PathTracerConfig.h
 * @brief Settings of the Lunex Path Tracer (per project, see ProjectConfig::PostProcessPreferences).
 */

namespace Lunex {

	struct PathTracerConfig {
		int   MaxBounces = 6;             // light bounces (1 = direct light only)
		int   RealtimeBounces = 3;        // at most, while something moves
		int   SamplesPerPixel = 1;        // paths per pixel and frame
		int   MaxSamples = 2048;          // the progressive image stops here (no GPU work afterwards)
		float RenderScale = 1.0f;         // resolution of the traced image
		bool  Denoise = true;             // while the image is not converged
		bool  Progressive = true;         // accumulate while nothing moves
		float ClampIndirect = 12.0f;      // fireflies (0 = off)
		bool  TintedShadows = true;       // light goes straight through glass (off: real caustics, noisier)
		float SunAngle = 0.53f;           // angular diameter in degrees: softness of directional shadows
		float LightRadius = 0.03f;        // softness of point / spot shadows (world units)
		bool  InvocationReorder = true;   // NVIDIA SER
		int   DebugView = 0;              // see PathTracerDebugViews
	};

	inline const char* const PathTracerDebugViews[] = { "Off", "Base Color", "Normal", "Roughness / Metallic / Transmission", "Emission", "Barycentrics", "Instances", "Diffuse Light", "Specular Light" };

}
