// What the clouds of the layer send along a ray: their light, what they let through and how far they are.
// Needs frame.glsl, shading.glsl and clouds.glsl. Shared by raster/volume/cloud_march.comp (the image) and
// cloud_dome.comp (the sky all around, for reflections and ambient light)

float HG(float c, float g) { float g2 = g * g; return (1.0 - g2) / (4.0 * PI * pow(max(1.0 + g2 - 2.0 * g * c, 1e-4), 1.5)); }
float CloudPhase(float c, float spread) { return mix(HG(c, 0.8 * spread), HG(c, -0.25 * spread), 0.35); }

// Optical depth from p toward the sun: steps that grow, the near ones with the fine shape
float ToSun(vec3 p, float height, float dither) {
	float sum = 0.0, step_ = C.Layer.y * 0.008, t = step_ * dither;
	for (int i = 0; i < C.Info.w; i++) {
		float h = (height + C.Sun.y * t - C.Layer.x) / C.Layer.y;
		if (h >= 1.0 || h <= 0.0) break;
		sum += CloudDensity(p + C.Sun.xyz * t, h, i < 2 ? 1 : 0) * step_;
		t += step_;
		step_ *= 2.1;
	}
	return sum * C.Medium.x;
}

// Clear air over p: how much of the sky it sees
float ToSky(vec3 p, float h) {
	float a = CloudShape(p + vec3(0.0, C.Layer.y * 0.10, 0.0), h + 0.10), b = CloudShape(p + vec3(0.0, C.Layer.y * 0.28, 0.0), h + 0.28);
	return (min(a * 3.0, 1.0) * 0.16 + min(b * 3.0, 1.0) * 0.22) * C.Layer.y * C.Medium.x;
}

// Light of a lightning of brightness 1 that gets to p through the cloud: it scatters so many times that it goes everywhere
float FlashReaching(vec3 p) {
	vec3 d = p - F.FlashAt.xyz;
	float r2 = dot(d, d);
	return 90000.0 / (r2 + 90000.0) * exp(-sqrt(r2) / 1400.0);
}

// rgb light toward `origin`, a transmittance; up to `surface` (meters). seen: how far the clouds are, 0 without any.
// flash: what they send of a lightning of brightness 1 (F.FlashAt). `noise` (0..1) moves the steps
vec4 CloudsAlong(vec3 origin, vec3 rd, float surface, float noise, out float seen, out float flash) {
	vec4 light = vec4(0.0, 0.0, 0.0, 1.0);
	seen = flash = 0.0;
	bool storm = F.Flash.w > 0.5;
	RayHeight ray = HeightAlong(origin, rd);
	float t0, t1, reach = C.Sun.w * 2.5;
	bool sunUp = C.Sun.y > -0.05;
	float cosSun = dot(rd, C.Sun.xyz);
	vec3 skyTop = EnvIrradiance(vec3(0.0, 1.0, 0.0)), skyLow = EnvIrradiance(vec3(0.0, -1.0, 0.0));
	vec3 skySide = EnvIrradiance(normalize(vec3(-rd.x, 0.15, -rd.z)));   // (of the side that is seen)
	// Light that is lost at each scattering: after many of them, inside a thick cloud, it is dark and has the color of
	// what is left. The light that goes deep fades as exp(-od * deep): diffusion with a phase of 0.85
	vec3 lost = C.Shadow.rgb, deep = sqrt(3.0 * lost * (1.0 - (1.0 - lost) * 0.85));
	// A low sun has crossed more air when it gets to the low clouds
	vec3 lowSun = vec3(5.8e-6, 13.5e-6, 33.1e-6) * C.Layer.y / max(C.Sun.y + 0.06, 0.06);
	if (CloudSpan(ray, t0, t1) && t0 < min(surface, reach)) {
		t1 = min(min(t1, surface), t0 + C.Layer.y * 14.0);
		// Long steps through clear air, short ones from the first bit of cloud until it has been clear for a while;
		// both grow with the distance
		float fineStep = C.Layer.y / float(C.Info.z), t = t0 + fineStep * 2.0 * noise;
		float T = 1.0, weight = 0.0, far = 0.0;
		vec3 L_ = vec3(0.0);
		float clear_ = 1e9;   // meters without cloud
		for (int i = 0; i < C.Info.z * 3 && t < t1; i++) {
			float far_ = max(fineStep, t * 0.004), dt = min(max(t * 0.005, fineStep * 0.25), far_);
			float height = HeightAt(ray, t), h = (height - C.Layer.x) / C.Layer.y;
			vec3 p = vec3(origin.x + rd.x * t, height, origin.z + rd.z * t);
			if (clear_ > far_ * 4.0) {
				if (CloudShape(p, h) <= 0.0) { t += far_ * 3.0; continue; }
				t = max(t - far_ * 3.0 + dt * noise, t0);
				clear_ = 0.0;
				continue;
			}
			float d = CloudDensity(p, h, t < 9000.0 ? 2 : 1);
			if (d <= 0.0) { float on = max(dt, far_ * 0.6); t += on; clear_ += on; continue; }
			t += dt;
			clear_ = 0.0;
			float crease = gCrease;   // (the rays to the sun write it too)
			// Each cloud is its own: thicker or thinner, a little warmer or colder
			vec2 which = textureLod(uWeather, vec3((p.xz + C.Wind.xy) * C.Medium.z * 0.37 + 0.31, 0.5), 0.0).rg - 0.5;
			float sigma = d * C.Medium.x * exp2(which.x * 2.5 * C.Shadow.w);
			vec3 own = max(deep * (1.0 + which.y * 2.0 * C.Shadow.w), 0.0);
			vec3 S = vec3(0.0);
			if (sunUp) {
				// Light that was scattered several times goes deeper and forgets where it came from: three passes of
				// it, each dimmer, less absorbed and more even (Wrenninge's approximation)
				float od = ToSun(p, height, noise);
				float a = 1.0, b = 1.0, c = 1.0;
				vec3 lit = vec3(0.0), left = vec3(1.0);
				for (int k = 0; k < 4; k++) {
					lit += a * left * exp(-od * max(vec3(b), own)) * CloudPhase(cosSun, c);
					a *= 0.58; b *= 0.3; c *= 0.5; left *= 1.0 - lost * 6.0;
				}
				S += C.SunLight.rgb * exp(-lowSun * (1.0 - h)) * lit * 2.1;
			}
			// Sky light: from above, less the lower; a little from the ground. (Not by the density here: its steps would
			// draw rings under a flat base)
			float roof = ToSky(p, h);
			vec3 open = exp(-roof * max(vec3(0.045), own)) * (1.0 - 0.6 * crease * smoothstep(0.02, 0.2, h));   // (less of it in the folds)
			S += skyTop * open * mix(0.22, 0.5, smoothstep(0.0, 0.9, h)) + skySide * mix(0.16, 0.1, h) + skyLow * 0.35 * (1.0 - h) * (1.0 - h);
			S *= C.Look.rgb * (1.0 + vec3(0.10, 0.02, -0.10) * which.y * 2.0 * C.Shadow.w);
			float Ts = exp(-sigma * dt);
			float gathered = T * (1.0 - Ts);
			L_ += S * gathered;
			if (storm) flash += FlashReaching(p) * gathered * (1.0 - 0.5 * crease);
			far += (t - dt) * gathered; weight += gathered;
			T *= Ts;
			if (T < 0.01) { T = 0.0; break; }
		}
		if (weight > 0.0) {
			seen = far / weight;
			// Air in front of them: they fade into the sky that is behind
			float clear = exp(-pow(seen / C.Sun.w, 1.5));
			light = vec4(L_ * clear, 1.0 - (1.0 - T) * clear);
			flash *= clear;
		}
	}
	// Ice clouds: a sheet high above
	if (C.Look.w > 0.0 && light.a > 0.01) {
		float sheet = max(C.Layer.x + C.Layer.y + 2500.0, C.SunLight.w + 8000.0), n, f;
		if (ray.C < sheet && ray.B > 0.0 && Crossings(ray, sheet, n, f) && f < surface) {
			vec2 q = (origin.xz + rd.xz * f + C.Wind.xy * 1.6) * C.Medium.z * 1.3;
			float streaks = textureLod(uWeather, vec3(q, 0.5), 0.0).b;
			float fibres = textureLod(uWeather, vec3(q.yx * vec2(5.0, 2.0) + streaks * 0.08, 0.5), 0.0).b;
			float d = Remap01(streaks, 0.85 - 0.6 * C.Look.w, 1.3) * mix(0.35, 1.0, fibres);
			float clear = exp(-pow(f / (C.Sun.w * 2.0), 1.5));
			float a = (1.0 - exp(-d * 1.4 / max(rd.y, 0.15) * 0.5)) * clear;
			vec3 S = (sunUp ? C.SunLight.rgb * (HG(cosSun, 0.75) * 0.7 + 0.12) : vec3(0.0)) + skyTop * 0.6;
			light.rgb += light.a * S * a;
			light.a *= 1.0 - a;
			if (seen <= 0.0) seen = min(f, 60000.0);
		}
	}
	return vec4(min(light.rgb, vec3(6e4)), light.a);
}
