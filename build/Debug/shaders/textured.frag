#version 450
layout(location=0) in vec2 vUV;
layout(location=0) out vec4 outColor;

layout(set=0, binding=0) uniform sampler2D uTex;

void main() {
    vec4 texel = texture(uTex, vUV);
    if (texel.a < 0.01)
        discard;                  // 🔥 убирает прозрачные пиксели
    outColor = texel;
}
