#version 450
// Model 1 polygons (Model1Render.cpp's s_quadFragmentShader)
layout(push_constant) uniform PC
{
  vec4  viewport;
  vec2  screenSize;
  vec2  xMap;
  float fbHeight;
  int   transparency;
} pc;

layout(location = 0) in vec4 fsColor;
layout(location = 1) flat in float fsMoire;
layout(location = 0) out vec4 fragColor;

void main(void)
{
  vec2 fragCoord = vec2(gl_FragCoord.x, pc.fbHeight - gl_FragCoord.y);   // OpenGL's: from the bottom left
  if (fsMoire > 0.5)
  {
    if (pc.transparency >= 2)
    {
      fragColor = vec4(fsColor.rgb, 0.5);
      return;
    }
    ivec2 p = pc.transparency == 1 ? ivec2(floor((fragCoord - pc.viewport.xy) * pc.screenSize / pc.viewport.zw))
                                   : ivec2(floor(fragCoord - pc.viewport.xy));
    int x = p.x;
    int y = (pc.transparency == 1 ? int(pc.screenSize.y) : int(pc.viewport.w)) - 1 - p.y;
    if (((x ^ y) & 1) != 0)
      discard;
  }
  fragColor = vec4(fsColor.rgb, 1.0);
}
