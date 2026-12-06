#version 450
// Model1Render.cpp's s_imageFragmentShader: the tilemap layers scaled with the
// Model 3 2D layers' filters. UPSCALEMODE and mode are push constants here.
layout(set = 0, binding = 0) uniform sampler2D tex;
layout(push_constant) uniform PC
{
  int mode;         // 0 = opaque, 1 = alpha blended
  int upscaleMode;  // 0 nearest, 1 biquintic, 2 bilinear, 3 bicubic
} pc;

layout(location = 0) in vec2 fsTexCoord;
layout(location = 0) out vec4 fragColor;

vec4 biquintic(vec2 uv)
{
  vec2 ts = vec2(textureSize(tex, 0));
  uv = uv * ts + 0.5;
  vec2 i = floor(uv);
  vec2 f = uv - i;
  f = f * f * f * (f * (f * 6.0 - 15.0) + 10.0) - 0.5;
  uv = (i + f) / ts;
  return texture(tex, uv);
}

vec4 cubic(float v)
{
  vec4 n = vec4(1.0, 2.0, 3.0, 4.0) - v;
  vec4 s = n * n * n;
  float x = s.x;
  float y = s.y - 4.0 * s.x;
  float z = s.z - 4.0 * s.y + 6.0 * s.x;
  float w = 6.0 - x - y - z;
  return vec4(x, y, z, w) * (1.0 / 6.0);
}

vec4 bicubic(vec2 uv)
{
  vec2 invTexSize = 1.0 / vec2(textureSize(tex, 0));
  uv = uv * vec2(textureSize(tex, 0)) - 0.5;
  vec2 uvi = floor(uv);
  vec2 fxy = uv - uvi;
  vec4 xcubic = cubic(fxy.x);
  vec4 ycubic = cubic(fxy.y);
  vec4 c = uvi.xxyy + vec2(-0.5, 1.5).xyxy;
  vec4 s = vec4(xcubic.xz + xcubic.yw, ycubic.xz + ycubic.yw);
  vec4 offset = c + vec4(xcubic.yw, ycubic.yw) / s;
  offset *= invTexSize.xxyy;
  vec4 sample0 = texture(tex, offset.xz);
  vec4 sample1 = texture(tex, offset.yz);
  vec4 sample2 = texture(tex, offset.xw);
  vec4 sample3 = texture(tex, offset.yw);
  float sx = s.x / (s.x + s.y);
  float sy = s.z / (s.z + s.w);
  return mix(mix(sample3, sample2, sx), mix(sample1, sample0, sx), sy);
}

vec4 Sample(vec2 uv)
{
  if (pc.upscaleMode == 3)
    return bicubic(uv);
  if (pc.upscaleMode == 1)
    return vec4(biquintic(uv).rgb, texture(tex, uv).a);
  return texture(tex, uv);
}

void main(void)
{
  vec4 c = Sample(fsTexCoord);
  if (pc.mode == 1)
  {
    if (c.a <= 0.0)
      discard;
    fragColor = c;
  }
  else
    fragColor = vec4(c.rgb, 1.0);
}
