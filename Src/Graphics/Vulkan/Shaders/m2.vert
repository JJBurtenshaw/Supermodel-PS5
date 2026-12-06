#version 450
#extension GL_GOOGLE_include_directive : require
// Model 2 polygons (Model1Render.cpp's s_m2VertexShader, s_m2QuadVertexShader)
layout(location = 0) in vec3  inPos;      // homogeneous native screen coordinates (y down), w = z
layout(location = 1) in vec2  inUV;       // texture coordinates
layout(location = 2) in vec4  inClip;     // viewport x1, y1, x2, y2 (native, inclusive)
layout(location = 3) in uvec3 inData;     // texture header 0|1, 2|3, luma|lod

#include "m2_pc.glsl"
const float nearW = 1.0 / 16384.0;        // the near plane (the board's w is >= 0.5 or so)

#ifdef QUADS
layout(location = 0) out VS_OUT
{
  vec2       uv;
  vec4       clip;
  flat uvec3 data;
} vs_out;
#else
layout(location = 0) out vec2 fsUV;       // perspective correct
layout(location = 1) flat out vec4 fsClip;
layout(location = 2) flat out uvec3 fsData;
#endif

void main(void)
{
  // Vulkan clips 0 <= z <= w (OpenGL -w <= z <= w): z = w - near keeps w >= near
  gl_Position = vec4(inPos.x * pc.xMap.x + pc.xMap.y * inPos.z, inPos.z - inPos.y / (pc.screenSize.y * 0.5), inPos.z - nearW, inPos.z);
#ifdef QUADS
  vs_out.uv = inUV;
  vs_out.clip = inClip;
  vs_out.data = inData;
#else
  fsUV = inUV;
  fsClip = inClip;
  fsData = inData;
#endif
}
