#version 300 es
#ifdef lowp
#undef lowp
#endif
#ifdef mediump
#undef mediump
#endif
#ifdef highp
#undef highp
#endif
precision highp float;

layout(location=0) in vec2 a_pos_ndc; // NDC (x:-1..1, y:+1..-1)
layout(location=1) in vec2 a_in_uv;   // input uv, top-left origin (v=0 top)

uniform float u_viewScaleX;
uniform float u_viewOffsetX;

out vec2 v_in_uv;
out vec2 v_out_uv; // output uv, top-left origin (v=0 top)

void main() {
  v_in_uv = a_in_uv;

  // Convert NDC to [0..1] output uv with top-left origin.
  float out_u = (a_pos_ndc.x + 1.0) * 0.5;
  float out_v = (1.0 - a_pos_ndc.y) * 0.5; // y=+1(top)->0, y=-1(bottom)->1
  v_out_uv = vec2(out_u, out_v);

  gl_Position = vec4(a_pos_ndc.x * u_viewScaleX + u_viewOffsetX, a_pos_ndc.y, 0.0, 1.0);
}
