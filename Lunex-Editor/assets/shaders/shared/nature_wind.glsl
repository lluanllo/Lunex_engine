// How the wind moves a plant (Lunex/src/Nature/Builder.h: what its vertices carry). Raster of both APIs.
// It depends on nothing but the place of each vertex, so a leaf never comes off its branch.

// The record of a plant (MeshComponent::Wind): speed of the air in m/s and seconds, now and in the last frame
//   mat4[0]: xyz air, w time   mat4[1]: the same one frame ago
// Meters in the world that a vertex moves. `rest`: where it is without wind; `foot`: the origin of the plant
vec3 PlantWind(vec4 wind, vec3 rest, vec3 foot, float scale, vec4 color) {
	float speed = length(wind.xyz), time = wind.w;
	if (speed < 0.01 || (color.r <= 0.0 && color.b <= 0.0)) return vec3(0.0);
	vec3 dir = wind.xyz / speed;
	float strength = min(speed / 12.0, 2.5);
	float place = dot(rest, vec3(0.93, 0.31, 0.71));
	// A gust is seen to run over a meadow, down the wind
	float gust = 0.5 + 0.5 * sin(0.9 * time - dot(rest, dir) * 0.22 + 0.6 * sin(0.23 * time + place * 0.05));
	float lean = strength * (0.35 + 0.5 * gust + 0.13 * sin(2.1 * time + place) + 0.06 * sin(3.7 * time + place * 2.3));
	float aside = strength * (0.13 * sin(1.5 * time + place * 1.3) + 0.07 * sin(2.9 * time + place * 2.9));
	vec3 across = abs(dir.y) < 0.95 ? normalize(cross(dir, vec3(0.0, 1.0, 0.0))) : vec3(1.0, 0.0, 0.0);
	vec3 move = (dir * lean + across * aside) * (max(color.r, 0.0) * scale);
	// What leans comes down: it does not get longer
	float high = max(rest.y - foot.y, 0.001), flat_ = min(length(move.xz), 0.9 * high);
	move.y -= high - sqrt(high * high - flat_ * flat_);
	// Leaves tremble (stems have something else in b, below zero)
	float shake = 0.6 * sin(6.8 * time + color.g * 6.2832 + place * 3.0) + 0.4 * sin(11.3 * time + color.g * 17.0 + place * 5.0);
	// (one direction for all of a leaf: with the normal of each vertex a folded one would open and close)
	float heading = color.g * 39.0;
	vec3 flap = vec3(0.45 * cos(heading), 0.8, 0.45 * sin(heading));
	return move + flap * (max(color.b, 0.0) * scale * shake * (0.15 + 0.85 * min(strength, 1.3)));
}
