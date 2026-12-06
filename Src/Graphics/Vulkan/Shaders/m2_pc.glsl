// (included) The Model 2 shaders' push constants, as m1_quad's
layout(push_constant) uniform PC
{
  vec4  viewport;     // x, y (from the bottom, as OpenGL), width, height of the viewable area
  vec2  screenSize;   // 496, 384
  vec2  xMap;         // native x to clip space x: scale, offset (wide screen: the whole width)
  float fbHeight;     // the frame buffer's height (gl_FragCoord to OpenGL's)
  int   transparency; // checkerboard: 0 = output pixels, 1 = native grid, 2 = blended
} pc;
