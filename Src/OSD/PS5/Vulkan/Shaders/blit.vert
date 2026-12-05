#version 450
// Supermodel PS5 (Vulkan): a textured rectangle, its corners from the push
// constants (dst: x0, y0, x1, y1 in normalized device coordinates).
layout(push_constant) uniform Push { vec4 dst; vec4 uv; } pc;
layout(location = 0) out vec2 v_uv;
void main()
{
  vec2 corner = vec2(float(gl_VertexIndex & 1), float((gl_VertexIndex >> 1) & 1));
  gl_Position = vec4(mix(pc.dst.xy, pc.dst.zw, corner), 0.0, 1.0);
  v_uv = mix(pc.uv.xy, pc.uv.zw, corner);
}
