// End of the world bake: the light the Surface of the World Output emits towards the viewer

void main() {
	LnxBSDF sky = lnx_evaluate_graph();
	oColor = vec4(clamp(sky.Emission, vec3(0.0), vec3(60000.0)), 1.0);
}
