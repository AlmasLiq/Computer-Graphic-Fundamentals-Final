#version 450
layout(location=0) in vec3 vNrmW;
layout(location=1) in vec2 vUV;
layout(location=2) in vec3 vPosW;

layout(set=0,binding=0) uniform sampler2D uAlbedo;

layout(location=0) out vec4 outColor;

void main(){
  vec3 N = normalize(vNrmW);
  vec3 L = normalize(vec3(0.4, 0.8, 0.4)); // направленный свет
  vec3 V = normalize(-vPosW);              // камера в (0,0,0) в мировых

  float NdotL = max(dot(N,L), 0.0);
  vec3 albedo = texture(uAlbedo, vUV).rgb;
  vec3 diffuse = albedo * NdotL;

  // немного блина
  vec3 H = normalize(L+V);
  float spec = pow(max(dot(N,H),0.0), 32.0) * 0.25;

  vec3 c = diffuse + spec;
  outColor = vec4(c, 1.0);
}
