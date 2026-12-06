#version 450
// Model 1 polygons (Model1Render.cpp's s_quadVertexShader)
layout(location = 0) in vec2  inPos;      // native screen coordinates (y down)
layout(location = 1) in vec4  inColor;
layout(location = 2) in float inMoire;

layout(push_constant) uniform PC
{
  vec4  viewport;     // x, y (from the bottom, as OpenGL), width, height of the viewable area
  vec2  screenSize;   // 496, 384
  vec2  xMap;         // native x to clip space x: scale, offset
  float fbHeight;     // the frame buffer's height (gl_FragCoord to OpenGL's)
  int   transparency; // 0 = output pixel checkerboard, 1 = native grid checkerboard, 2 = blended
} pc;

layout(location = 0) out vec4 fsColor;
layout(location = 1) flat out float fsMoire;

void main(void)
{
  gl_Position = vec4(inPos.x * pc.xMap.x + pc.xMap.y, 1.0 - inPos.y / pc.screenSize.y * 2.0, 0.5, 1.0);
  fsColor = inColor;
  fsMoire = inMoire;
}
