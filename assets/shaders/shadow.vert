#version 450

#ifndef PERSEUS_MAX_SHADOW_MAPS_2D
#error "PERSEUS_MAX_SHADOW_MAPS_2D must be provided by CMake"
#endif

struct LightSource {
  vec4 pos;
  vec4 col;
  mat4 lightView;
  mat4 lightProj;
  uint hasShadowMap;
};

layout(binding = 0) uniform GlobalUniformBufferObject {
// Pay attention to correct order of variables in this struct!
    vec4 pos;
    vec4 up;
    vec4 front;
    mat4 view;
    mat4 proj;
    ivec4 lightCount; 
    LightSource lightSources[10];
} uboGlobal;

layout(location=0) in vec3 inPosition;

layout(push_constant) uniform constants {
  mat4 transform;
} pushConstant;

void main() {
  LightSource light = uboGlobal.lightSources[0];
  gl_Position = light.lightProj 
              * light.lightView
              * pushConstant.transform
              * vec4(inPosition, 1.0);
}

