// End of a node preview: main()

void main() {
	vec4 c = lnx_preview(P.Entity);
	oColor = vec4(pow(clamp(c.rgb, 0.0, 1.0), vec3(1.0 / 2.2)), 1.0);   // display transform like Blender
}
