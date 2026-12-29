// After the code of a material graph with screen derivatives (shift_begin.glsl)

#undef dFdx
#undef dFdy
#undef fwidth
LnxBSDF lnxEvaluateShifted() {
	gPass = 0; gSlot = 0; lnxShift(vec2(1.0, 0.0)); lnx_evaluate_graph();
	gPass = 1; gSlot = 0; lnxShift(vec2(0.0, 1.0)); lnx_evaluate_graph();
	gPass = 2; gSlot = 0; lnxShift(vec2(0.0));
	return lnx_evaluate_graph();
}
#define lnx_evaluate_graph lnxEvaluateShifted
