// ref_vk vertex shader: GL fixed-function transform.
// Rebuild the .h files with ref_vk/shaders/compile.sh after changing it.
#version 450

layout(push_constant) uniform PC {
	mat4	mvp;		// clip fix * projection * modelview
	uint	flags;
	float	alpharef;
} pc;

layout(location = 0) in vec3 in_pos;
layout(location = 1) in vec2 in_st0;
layout(location = 2) in vec2 in_st1;
layout(location = 3) in vec4 in_color;

layout(location = 0) out vec2 v_st0;
layout(location = 1) out vec2 v_st1;
layout(location = 2) out vec4 v_color;

void main()
{
	gl_Position = pc.mvp * vec4(in_pos, 1.0);
	v_st0 = in_st0;
	v_st1 = in_st1;
	v_color = in_color;
}
