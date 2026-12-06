#version 450
#extension GL_GOOGLE_include_directive : require
// Model 2 quads (Model1Render.cpp's s_m2QuadGeometryShader): a quad (4 points
// of a line list with adjacency) as a strip of 2 triangles, with what the
// fragment shader needs to weigh the 4 corners at each pixel.
layout(lines_adjacency) in;
layout(triangle_strip, max_vertices = 4) out;

#include "m2_pc.glsl"

layout(location = 0) in VS_OUT
{
  vec2       uv;
  vec4       clip;
  flat uvec3 data;
} gs_in[4];

layout(location = 0) out GS_OUT
{
  flat vec2          corner[4];   // the corners (native pixels from the centre, y up)
  flat vec4          cornerCross; // cross(corner[i], corner[i + 1])
  flat vec3          P[4];        // the corners' 1/w, u/w, v/w
  vec4               bary;        // w = 1: a triangle
  vec2               triUV;       // interpolated across the emitted triangle (triangles, edges)
  flat vec4          clip;
  flat uvec3         data;
} gs_out;

float DifferenceOfProducts(float a, float b, float c, float d)
{
  precise float cd = c * d;
  precise float err = fma(-c, d, cd);
  precise float dop = fma(a, b, -cd);
  return dop + err;
}

void main(void)
{
  vec2 scale = pc.screenSize * 0.5;
  vec4 h[4];
  for (int i = 0; i < 4; i++)
  {
    vec4 c = gl_in[i].gl_Position;
    h[i] = vec4((c.x - pc.xMap.y * c.w) / pc.xMap.x - scale.x * c.w, c.y * scale.y, c.zw);
    float oneOverW = 1.0 / h[i].w;
    gs_out.P[i] = vec3(oneOverW, gs_in[i].uv * oneOverW);
  }
  gs_out.clip = gs_in[0].clip;
  gs_out.data = gs_in[0].data;

  if (gl_in[3].gl_Position == gl_in[2].gl_Position)
  {
    for (int i = 0; i < 3; i++)
    {
      for (int j = 0; j < 4; j++)
        gs_out.corner[j] = vec2(0.0);
      gs_out.cornerCross = vec4(0.0);
      gs_out.bary = vec4(i == 0, i == 1, i == 2, 1.0);
      gs_out.triUV = gs_in[i].uv;
      gl_Position = gl_in[i].gl_Position;
      EmitVertex();
    }
    return;
  }

  vec2 v[4];
  for (int i = 0; i < 4; i++)
    v[i] = h[i].xy / h[i].w;

  precise float cross[16];
  for (int i = 0; i < 4; i++)
  {
    cross[i * 4 + i] = 0.0;
    for (int j = i + 1; j < 4; j++)
      cross[i * 4 + j] = DifferenceOfProducts(h[i].x, h[j].y, h[j].x, h[i].y) / (h[i].w * h[j].w);
  }
  for (int i = 1; i < 4; i++)
    for (int j = 0; j < i; j++)
      cross[i * 4 + j] = -cross[j * 4 + i];

  const int reorder[4] = int[4](1, 0, 2, 3);
  const vec3 baryOf[4] = vec3[4](vec3(1.0, 0.0, 0.0), vec3(0.0, 1.0, 0.0), vec3(0.0, 0.0, 1.0), vec3(0.0, -1.0, 0.0));
  for (int i = 0; i < 4; i++)
  {
    int ii = reorder[i];
    for (int j = 0; j < 4; j++)
    {
      gs_out.corner[j] = v[j];
      gs_out.cornerCross[j] = cross[j * 4 + (j + 1) % 4];
    }
    gs_out.bary = vec4(baryOf[ii], 0.0);
    gs_out.triUV = gs_in[ii].uv;
    gl_Position = gl_in[ii].gl_Position;
    EmitVertex();
  }
}
