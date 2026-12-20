#version 450

// Binding 0: NV12 sampled via VK_KHR_sampler_ycbcr_conversion
layout(set=0, binding=0) uniform sampler2D uVideo;

// Binding 1: grayscale blend weight mask (0..1)
layout(set=0, binding=1) uniform sampler2D uBlendMask;

layout(push_constant) uniform PushConsts {
  float gamma;
} pc;

layout(location=0) in vec2 vUv;
layout(location=0) out vec4 outColor;

void main() {
  vec3 c = texture(uVideo, vUv).rgb;
  float m = texture(uBlendMask, vUv).r;
  float w = pow(m, pc.gamma);
  outColor = vec4(c * w, 1.0);
}
