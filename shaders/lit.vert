#version 450
layout(location=0) in vec3 inPos;
layout(location=1) in vec3 inNrm;
layout(location=2) in vec2 inUV;

layout(set=1,binding=0) uniform SceneUBO {
  mat4 proj;
  mat4 view;
  float time;
} scene;

layout(set=2,binding=0) uniform ObjectUBO {
  mat4 model;
} obj;

layout(location=0) out vec3 vNrmW;
layout(location=1) out vec2 vUV;
layout(location=2) out vec3 vPosW;

void main(){
  mat4 m = obj.model;
  vec4 pw = m * vec4(inPos,1.0);
  vPosW = pw.xyz;
  mat3 nrmM = mat3(transpose(inverse(m)));
  vNrmW = normalize(nrmM * inNrm);
  vUV = inUV;
  gl_Position = scene.proj * scene.view * pw;
}
