#version 450
#extension GL_GOOGLE_include_directive : require
/*
 * Model 2 polygons: Model1Render.cpp's s_m2FragmentShader (and, with QUADS,
 * s_m2QuadFragmentInputs) for Vulkan: MAME's Model 2 rasterizer
 * (model2rd.ipp) as a fragment shader.
 *
 * Based on original work by R. Belmont, Olivier Galibert, ElSemi, Angelo
 * Salese and Matthew Daniels in MAME (model2rd.ipp), and its log2 table on
 * original work by Aaron Giles in MAME (voodoo_render.cpp). Portions
 * Copyright (c) R. Belmont, Olivier Galibert, ElSemi, Angelo Salese, Matthew
 * Daniels and Aaron Giles, used under the BSD 3-Clause License: see
 * Docs/README.txt.
 */
#include "m2_pc.glsl"

layout(set = 0, binding = 0) uniform usampler2D     texRAM0;   // 2x2 texel blocks, a mip level per hardware level
layout(set = 0, binding = 1) uniform usampler2D     texRAM1;
layout(set = 0, binding = 2) uniform usamplerBuffer lumaRAM;   // 8-bit
layout(set = 0, binding = 3) uniform usamplerBuffer colorXlat; // 16-bit
layout(set = 0, binding = 4) uniform usamplerBuffer palRAM;    // 16-bit
layout(set = 0, binding = 5) uniform usamplerBuffer gammaTable;// 8-bit
layout(set = 0, binding = 6, std140) uniform Log2Table { uvec4 log2Table[32]; };   // voodoo_render.cpp's fast_log2 table

layout(location = 0) out vec4 fragColor;

vec2 FragCoordGL()   // gl_FragCoord.xy as OpenGL's (from the bottom left)
{
  return vec2(gl_FragCoord.x, pc.fbHeight - gl_FragCoord.y);
}

#ifdef QUADS
layout(location = 0) in GS_OUT
{
  flat vec2          corner[4];
  flat vec4          cornerCross;
  flat vec3          P[4];
  vec4               bary;
  vec2               triUV;
  flat vec4          clip;
  flat uvec3         data;
} fs_in;

#define fsClip fs_in.clip
#define fsData fs_in.data
vec3 fsP;

// 1/z, u/z, v/z: the 4 corners weighed (R3DShaderQuads.h's QuadraticInterpolation)
vec3 QuadP()
{
  const float hpFMin = 0.00006103515625;    // half precision FLT_MIN
  if (fs_in.bary.w > 0.5 || fs_in.bary.x <= hpFMin || fs_in.bary.z <= hpFMin)
    return vec3(gl_FragCoord.w, fs_in.triUV * gl_FragCoord.w);

  vec2 pixel = (FragCoordGL() - pc.viewport.xy) / pc.viewport.zw * pc.screenSize - pc.screenSize * 0.5;
  vec2 v[4];
  for (int i = 0; i < 4; i++)
    v[i] = fs_in.corner[i] - pixel;
  float area[4];
  for (int i = 0; i < 4; i++)
  {
    vec2 edge = fs_in.corner[i] - fs_in.corner[(i + 1) % 4];
    area[i] = fs_in.cornerCross[i] + (pixel.x * edge.y - pixel.y * edge.x);
  }

  float u[4];
  for (int i = 0; i < 4; i++)
    u[i] = length(v[i]) * sign(fs_in.P[i].x);

  float t[4];
  for (int i = 0; i < 4; i++)
  {
    int iNext = (i + 1) % 4;
    precise float ti = area[i] == 0.0 ? 0.0 : fma(u[i], u[iNext], -dot(v[i], v[iNext])) / area[i];
    t[i] = ti;
  }

  int signCount = 0;
  for (int i = 0; i < 4; i++)
  {
    int iPrev = (i + 3) % 4;
    u[i] = (t[iPrev] + t[i]) / u[i];
    signCount += (t[iPrev] < -t[i]) ? -1 : 1;
  }
  if (signCount == 0)
    discard;

  vec3 p = vec3(0.0);
  float sum = 0.0;
  for (int i = 0; i < 4; i++)
  {
    p = fma(fs_in.P[i], vec3(u[i]), p);
    sum += u[i];
  }
  return p / sum;
}
#else
layout(location = 0) in vec2 fsUV;
layout(location = 1) flat in vec4 fsClip;
layout(location = 2) flat in uvec3 fsData;
vec3 fsP;                                 // 1/z, u/z, v/z
#endif

int fastLog2(float value)
{
  if (value < 0.0)
    return 0;
  uint ival = floatBitsToUint(value) >> 16;
  int e = int(ival >> 7) - 127;
  uint i = ival & 127u;
  return e * 256 + int(log2Table[i >> 2][i & 3u]);
}

uint LERP(uint x, uint y, uint a)
{
  return (x + (((y - x) * a) >> 8)) & 0x00ff00ffu;
}

uint sheetBlock(uint sheet, ivec2 p, int level)
{
  if (sheet == 0u)
    return texelFetch(texRAM0, p, level).r;
  return texelFetch(texRAM1, p, level).r;
}

uint getTexel(uint baseX, uint baseY, int x, int y, uint sheet, int level)
{
  int x2 = int(baseX) + x;
  int y2 = int(baseY) + y;
  uint texel = 0u;
  int lx = 2048 - (2048 >> level);
  int ly = 1024 - (1024 >> level);
  if (level <= 9 && x2 >= lx && x2 < 2048 && y2 >= ly && y2 < 1024)
    texel = sheetBlock(sheet, ivec2((x2 - lx) >> 1, (y2 - ly) >> 1), level);
  else
  {
    if (x2 >= 1024)
    {
      x2 -= 1024;
      y2 ^= 1024;
    }
    int offset = (y2 / 2) * 512 + (x2 / 2);
    if (offset >= 0 && offset < 512 * 1024)
    {
      int bx = offset & 511, by = offset >> 9;
      texel = sheetBlock(sheet, by < 512 ? ivec2(bx, by) : ivec2(bx + 512, by - 512), 0);
    }
  }
  if ((y & 1) == 0)
    texel >>= 8;
  if ((x & 1) == 0)
    texel >>= 4;
  return texel & 0x0fu;
}

uint fetchTexel(bool translucent, uint th0, uint th2, int miplevel, int u, int v)
{
  uint mirrX = (th0 >> 8) & 1u;
  uint mirrY = (th0 >> 9) & 1u;
  uint wrapX = (th0 >> 6) & 1u & ~mirrX;
  uint wrapY = (th0 >> 7) & 1u & ~mirrY;
  uint texSwap = (th2 >> 12) & 1u;
  uint texW, texH, texX, texY, sheet;

  if (miplevel == -1)
  {
    uint minlod = (th0 >> 10) & 3u;
    texW = 128u;
    texH = 128u;
    texX = ((th2 >> 13) & 1u) * 128u;
    texY = ((th2 >> 14) & 3u) * 128u;
    sheet = texSwap ^ 1u;
    u <<= (1 << minlod);
    v <<= (1 << minlod);
  }
  else
  {
    texW = (32u << (th0 & 7u)) >> uint(miplevel);
    texH = (32u << ((th0 >> 3) & 7u)) >> uint(miplevel);
    texX = ((32u * (th2 & 0x3fu) - 2048u) >> uint(miplevel)) & 2047u;
    texY = ((32u * ((th2 >> 6) & 0x1fu) - 1024u) >> uint(miplevel)) & 1023u;
    sheet = texSwap ^ uint(miplevel & 1);
    u >>= miplevel;
    v >>= miplevel;
  }

  if (mirrX != 0u && (uint(u) & (texW << 8)) != 0u)
    u = ~u;
  if (mirrY != 0u && (uint(v) & (texH << 8)) != 0u)
    v = ~v;

  u -= 0x80;
  v -= 0x80;

  uint ufrac = uint(u) & 0xffu;
  uint vfrac = uint(v) & 0xffu;

  uint u0 = uint(u >> 8) & (texW - 1u);
  uint u1 = (u0 + 1u) & (texW - 1u);
  uint v0 = uint(v >> 8) & (texH - 1u);
  uint v1 = (v0 + 1u) & (texH - 1u);

  if (wrapX == 0u && u1 == 0u)
  {
    if (ufrac >= 0x80u) { u0 = u1; u1++; ufrac = 0u; }
    else                { u1 = u0; u0--; ufrac = 0x100u; }
  }
  if (wrapY == 0u && v1 == 0u)
  {
    if (vfrac >= 0x80u) { v0 = 0u; v1++; vfrac = 0u; }
    else                { v1 = v0; v0--; vfrac = 0x100u; }
  }

  uint tex00 = getTexel(texX, texY, int(u0), int(v0), sheet, max(miplevel, 0)) << 4;
  uint tex01 = getTexel(texX, texY, int(u1), int(v0), sheet, max(miplevel, 0)) << 4;
  uint tex10 = getTexel(texX, texY, int(u0), int(v1), sheet, max(miplevel, 0)) << 4;
  uint tex11 = getTexel(texX, texY, int(u1), int(v1), sheet, max(miplevel, 0)) << 4;

  if (translucent)
  {
    if (tex00 != 0xf0u) tex00 |= 0x00800000u;
    if (tex01 != 0xf0u) tex01 |= 0x00800000u;
    if (tex10 != 0xf0u) tex10 |= 0x00800000u;
    if (tex11 != 0xf0u) tex11 |= 0x00800000u;

    if (tex00 == 0x000000f0u) tex00 = tex01 & 0xffu;
    if (tex01 == 0x000000f0u) tex01 = tex00 & 0xffu;
    if (tex10 == 0x000000f0u) tex10 = tex11 & 0xffu;
    if (tex11 == 0x000000f0u) tex11 = tex10 & 0xffu;
  }

  uint tex0x = LERP(tex00, tex01, ufrac);
  uint tex1x = LERP(tex10, tex11, ufrac);

  if (translucent)
  {
    if (tex0x == 0x000000f0u) tex0x = tex1x & 0xffu;
    if (tex1x == 0x000000f0u) tex1x = tex0x & 0xffu;
  }

  return LERP(tex0x, tex1x, vfrac);
}

uint xlat(uint i)   { return texelFetch(colorXlat, int(i)).r & 0xffu; }
uint gammaOf(uint i) { return texelFetch(gammaTable, int(i)).r; }

float outAlpha = 1.0;                     // 0.5: a checkerboard polygon, blended

vec4 shade(uint color, uint luma)
{
  uint r = gammaOf(xlat(0x0000u + (((color >>  0) & 0x1fu) << 8) + luma));
  uint g = gammaOf(xlat(0x2000u + (((color >>  5) & 0x1fu) << 8) + luma));
  uint b = gammaOf(xlat(0x4000u + (((color >> 10) & 0x1fu) << 8) + luma));
  return vec4(vec3(float(r), float(g), float(b)) / 255.0, outAlpha);
}

void main(void)
{
#ifdef QUADS
  fsP = QuadP();
#else
  fsP = vec3(gl_FragCoord.w, fsUV * gl_FragCoord.w);   // gl_FragCoord.w = 1/w = 1/z
#endif
  vec2 fragCoord = FragCoordGL();
  ivec2 p = ivec2(floor((fragCoord - pc.viewport.xy) * pc.screenSize / pc.viewport.zw));
  int x = p.x;
  int y = int(pc.screenSize.y) - 1 - p.y;
  if (float(x) < fsClip.x || float(x) > fsClip.z || float(y) < fsClip.y || float(y) > fsClip.w)
    discard;

  uint th0 = fsData.x & 0xffffu;
  uint th1 = fsData.x >> 16;
  uint th2 = fsData.y & 0xffffu;
  uint th3 = fsData.y >> 16;
  uint lumaValue = fsData.z & 0xffu;
  int  texlod = int(fsData.z) >> 16;
  uint renderer = (th0 >> 13) & 3u;
  bool translucent = (renderer & 1u) != 0u;

  if (((th0 >> 15) & 1u) != 0u)
  {
    if (pc.transparency >= 2)
      outAlpha = 0.5;
    else
    {
      int cx = x, cy = y;
      if (pc.transparency == 0)
      {
        cx = int(floor(fragCoord.x - pc.viewport.x));
        cy = int(pc.viewport.w) - 1 - int(floor(fragCoord.y - pc.viewport.y));
      }
      if (((cx ^ cy) & 1) == 0)
        discard;
    }
  }

  uint colorbase = (th3 >> 6) & 0x3ffu;
  if ((renderer & 2u) == 0u)
  {
    if (translucent)
      discard;
    uint color = texelFetch(palRAM, int(colorbase + 0x1000u)).r & 0xffffu;
    fragColor = shade(color, lumaValue >> 2);
    return;
  }

  uint lumabase = (th1 & 0xffu) << 7;
  uint texW = 32u << (th0 & 7u), texH = 32u << ((th0 >> 3) & 7u);
  int maxLevel = findMSB(min(texW, texH)) - 1;
  bool utex = ((th0 >> 12) & 1u) != 0u;
  int utexminlod = int((th0 >> 10) & 3u);

  float z = 1.0 / fsP.x;
  int mml = -texlod + fastLog2(z);
  int level = clamp(mml >> 7, 0, maxLevel);
  int u = int(fsP.y * z * 256.0);
  int v = int(fsP.z * z * 256.0);

  uint t = fetchTexel(translucent, th0, th2, level, u, v);
  if (mml > 0 && level < maxLevel)
  {
    uint w = uint((mml & 127) << 1);
    if (w != 0u)
      t = LERP(t, fetchTexel(translucent, th0, th2, level + 1, u, v), w);
  }
  else if (utex && mml < 0)
  {
    uint w = uint(min(-mml >> utexminlod, 127));
    if (w != 0u)
      t = LERP(t, fetchTexel(translucent, th0, th2, -1, u, v), w);
  }

  if (translucent)
  {
    if (t < 0x00400000u)
      discard;
    t &= 0xffu;
  }

  uint luma = (texelFetch(lumaRAM, int(lumabase + (t >> 1))).r * lumaValue / 256u) & 0xffu;
  luma = min(luma, 0x3fu);
  uint color = texelFetch(palRAM, int(colorbase + 0x1000u)).r & 0x7fffu;
  fragColor = shade(color, luma);
}
