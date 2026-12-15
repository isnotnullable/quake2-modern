// ref_vk vertex shader: GL fixed-function transform.
// Built twice by compile.sh: with CLIP defined (q2_vert_clip.h) it also
// does GL_CLIP_PLANE0, which needs the device's shaderClipDistance feature.
// Rebuild the .h files with ref_vk/shaders/compile.sh after changing it.
#version 450

layout(push_constant) uniform PC {
	mat4	mvp;		// clip fix * projection * modelview
	uint	flags;
	float	alpharef;
	vec4	clip;		// GL_CLIP_PLANE0 in object space (flags & 0x1000)
} pc;

layout(location = 0) in vec3 in_pos;
layout(location = 1) in vec3 in_st0;	// s, t, q
layout(location = 2) in vec2 in_st1;
layout(location = 3) in vec4 in_color;

layout(location = 0) out vec3 v_st0;
layout(location = 1) out vec2 v_st1;
layout(location = 2) out vec4 v_color;

#ifdef CLIP
out gl_PerVertex {
	vec4	gl_Position;
	float	gl_ClipDistance[1];
};
#endif

void main()
{
	gl_Position = pc.mvp * vec4(in_pos, 1.0);
#ifdef CLIP
	gl_ClipDistance[0] = (pc.flags & 0x1000u) != 0u ? dot(pc.clip, vec4(in_pos, 1.0)) : 1.0;
#endif
	v_st0 = in_st0;
	v_st1 = in_st1;
	v_color = in_color;
}
