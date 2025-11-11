#version 450
layout(location=0) in vec2 inPosNDC;   // уже в NDC! (-1..1)
layout(location=1) in vec2 inUV;

layout(location=0) out vec2 vUV;

void main() {
    vUV = inUV;
    gl_Position = vec4(inPosNDC, 0.0, 1.0);
}
