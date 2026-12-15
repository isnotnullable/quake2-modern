// ref_vk fragment shader: GL 1.1 texture environment (two units) and
// alpha test, chosen per draw by pc.flags (see PF_* in vk_local.h).
// Rebuild the .h files with ref_vk/shaders/compile.sh after changing it.
#version 450

layout(set = 0, binding = 0) uniform sampler2D tex0;
layout(set = 1, binding = 0) uniform sampler2D tex1;

layout(push_constant) uniform PC {
	mat4	mvp;
	uint	flags;
	float	alpharef;
	vec4	clip;
} pc;

layout(location = 0) in vec3 v_st0;	// s, t, q: projective for glTexCoord4f
layout(location = 1) in vec2 v_st1;
layout(location = 2) in vec4 v_color;

layout(location = 0) out vec4 out_color;

// GL_REPLACE, GL_MODULATE, GL_ADD, GL_DECAL.  A texture without alpha
// (GL_RGB internal format) reads alpha 1 and REPLACE keeps the incoming alpha.
vec4 texenv(vec4 c, vec4 t, uint mode, bool noalpha)
{
	if (noalpha)
		t.a = 1.0;
	if (mode == 0u)
		return vec4(t.rgb, noalpha ? c.a : t.a);
	if (mode == 1u)
		return c * t;
	if (mode == 2u)
		return vec4(c.rgb + t.rgb, c.a * t.a);
	return vec4(mix(c.rgb, t.rgb, t.a), c.a);
}

void main()
{
	vec4 c = v_color;

	if ((pc.flags & 0x1u) != 0u)
		c = texenv(c, texture(tex0, v_st0.xy / v_st0.z), (pc.flags >> 1) & 3u, (pc.flags & 0x8u) != 0u);
	if ((pc.flags & 0x10u) != 0u)
		c = texenv(c, texture(tex1, v_st1), (pc.flags >> 5) & 3u, (pc.flags & 0x80u) != 0u);

	if ((pc.flags & 0x100u) != 0u)
	{
		// GL alpha functions, GL_NEVER .. GL_ALWAYS
		uint	f = (pc.flags >> 9) & 7u;
		float	a = c.a, r = pc.alpharef;
		bool	pass =
			f == 0u ? false :
			f == 1u ? a < r :
			f == 2u ? a == r :
			f == 3u ? a <= r :
			f == 4u ? a > r :
			f == 5u ? a != r :
			f == 6u ? a >= r : true;
		if (!pass)
			discard;
	}
	out_color = c;
}
