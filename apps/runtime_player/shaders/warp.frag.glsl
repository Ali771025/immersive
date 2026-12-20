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

in vec2 v_in_uv;
in vec2 v_out_uv;

layout(location=0) out vec4 o_color;

uniform sampler2D u_input;     // video / test pattern
uniform sampler2D u_blend;     // blend mask (defined in output space)
uniform sampler2D u_blackMask; // black mask (defined in output space)
uniform sampler2D u_gain;      // gain map (output space, UNORM)
uniform sampler2D u_adaptive;  // content-adaptive map (output space, UNORM)

uniform float u_blendGamma;
uniform int   u_blendMode;     // 0: simple, 1: multiband, 2: poisson
uniform float u_mbLowLod;
uniform float u_mbHighSharpness;
uniform float u_poissonMix;
uniform float u_brightness;
uniform float u_blackLift;
uniform int   u_channelEnabled;
uniform int   u_hasBlackMask;
uniform int   u_hasBlendMask;
uniform int   u_hasGainMap;
uniform int   u_hasAdaptive;
uniform float u_gainMin;
uniform float u_gainMax;
uniform float u_adaptiveStrength;
uniform int   u_adaptiveMode;  // 1: confidence, 2: edges, 3: contrast

uniform int   u_hasColor;
uniform mat3  u_colorM;
uniform vec3  u_colorOffset;

uniform int   u_overlayMode;    // 0=off, 1=blend mask, 2=black mask, 3=gain map, 4=color strength
uniform vec3  u_overlayTint;
uniform float u_overlayMix;

float sharpenComplementaryWeight(float weight, float sharpness) {
  float opposite = 1.0 - weight;
  float ratio = min(weight, opposite) / max(weight, opposite);
  float smaller = pow(ratio, max(0.0001, sharpness));
  return (weight < opposite ? smaller : 1.0) / (1.0 + smaller);
}

void main() {
  if (u_channelEnabled == 0) {
    o_color = vec4(0.0, 0.0, 0.0, 1.0);
    return;
  }

  // Helpers
  float gamma = max(0.0001, u_blendGamma);
  vec2 texel = 1.0 / vec2(textureSize(u_input, 0));

  // Input sampling uses v_in_uv (top-left)
  vec3 cBase = texture(u_input, v_in_uv).rgb;

  // Color correction (phase 7)
  if (u_hasColor == 1) {
    cBase = clamp(u_colorM * cBase + u_colorOffset, 0.0, 1.0);
  }

  // Photometric gain map (phase 7)
  float gain = 1.0;
  if (u_hasGainMap == 1) {
    float g = clamp(texture(u_gain, v_out_uv).r, 0.0, 1.0);
    gain = mix(u_gainMin, u_gainMax, g);
  }
  cBase *= gain;

  // Blend sampling uses v_out_uv (top-left)
  float wBase = 1.0;
  if (u_hasBlendMask == 1) {
    wBase = pow(clamp(texture(u_blend, v_out_uv).r, 0.0, 1.0), gamma);
  }
  float wMod = 1.0;
  if (u_hasAdaptive == 1) {
    float a = clamp(texture(u_adaptive, v_out_uv).r, 0.0, 1.0);
    float target = (u_adaptiveMode == 2 || u_adaptiveMode == 3) ? (1.0 - a) : a;
    float s = max(u_adaptiveStrength, 0.0);
    if (s > 0.0) {
      wMod = pow(clamp(target, 0.0, 1.0), s);
    }
  }
  float wFinal = wBase * wMod;

  vec3 c = cBase;

  if (u_blendMode == 1 && u_hasBlendMask == 1) {
    // Multi-band: low-frequency uses blurred mask + lower mip of input, high-frequency keeps sharper weight.
    float wLow = pow(clamp(textureLod(u_blend, v_out_uv, u_mbLowLod).r, 0.0, 1.0), gamma);
    float wHigh = sharpenComplementaryWeight(wBase, u_mbHighSharpness);
    wLow *= wMod;
    wHigh *= wMod;
    wLow = clamp(wLow, 0.0, 1.0);
    wHigh = clamp(wHigh, 0.0, 1.0);

    vec3 low = textureLod(u_input, v_in_uv, u_mbLowLod).rgb;
    if (u_hasColor == 1) low = clamp(u_colorM * low + u_colorOffset, 0.0, 1.0);
    low *= gain;
    vec3 high = cBase - low;
    c = low * wLow + high * wHigh;
  } else {
    c = cBase * wFinal;
  }

  if (u_blendMode == 2 && u_hasBlendMask == 1 && u_poissonMix > 0.0) {
    // Lightweight gradient-domain smoothing around seams.
    float overlap = wFinal * (1.0 - wFinal);
    if (overlap > 0.0) {
      vec3 cR = texture(u_input, v_in_uv + vec2(texel.x, 0.0)).rgb;
      vec3 cL = texture(u_input, v_in_uv - vec2(texel.x, 0.0)).rgb;
      vec3 cU = texture(u_input, v_in_uv + vec2(0.0, texel.y)).rgb;
      vec3 cD = texture(u_input, v_in_uv - vec2(0.0, texel.y)).rgb;
      if (u_hasColor == 1) {
        cR = clamp(u_colorM * cR + u_colorOffset, 0.0, 1.0);
        cL = clamp(u_colorM * cL + u_colorOffset, 0.0, 1.0);
        cU = clamp(u_colorM * cU + u_colorOffset, 0.0, 1.0);
        cD = clamp(u_colorM * cD + u_colorOffset, 0.0, 1.0);
      }
      cR *= gain; cL *= gain; cU *= gain; cD *= gain;
      vec3 lap = (cR + cL + cU + cD) - (4.0 * cBase);
      c += overlap * u_poissonMix * lap;
    }
  }

  c *= u_brightness;

  float bm = 1.0;
  if (u_hasBlackMask == 1) {
    bm = clamp(texture(u_blackMask, v_out_uv).r, 0.0, 1.0);
  }
  c = clamp(c + (u_blackLift * bm), 0.0, 1.0);

  vec3 outColor = c;
  if (u_overlayMode != 0 && u_overlayMix > 0.0) {
    float dv = 0.0;
    if (u_overlayMode == 1) {
      dv = (u_hasBlendMask == 1) ? wFinal : 1.0;
    } else if (u_overlayMode == 2) {
      dv = (u_hasBlackMask == 1) ? clamp(texture(u_blackMask, v_out_uv).r, 0.0, 1.0) : 0.0;
    } else if (u_overlayMode == 3) {
      dv = (u_hasGainMap == 1) ? clamp(texture(u_gain, v_out_uv).r, 0.0, 1.0) : 0.0;
    } else if (u_overlayMode == 4) {
      float diag = (u_colorM[0][0] + u_colorM[1][1] + u_colorM[2][2]) / 3.0;
      dv = clamp(diag, 0.0, 2.0) * 0.5;
    }
    vec3 overlay = vec3(dv) * u_overlayTint;
    outColor = mix(c, overlay, clamp(u_overlayMix, 0.0, 1.0));
  }

  o_color = vec4(outColor, 1.0);
}
