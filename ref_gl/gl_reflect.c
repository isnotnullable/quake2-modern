/*
** gl_reflect.c: ref_gl's back end for water reflections (see r_reflect.h)
**
** Fixed function, so it runs on any GL the renderer runs on.  The mirrored
** view is drawn into the back buffer at the bottom left of the 3D view, then
** copied into a texture (glCopyTexSubImage2D); the main view draws over that
** spot afterwards.  The water samples the texture with projective
** coordinates (glTexCoord4f with q), so no per-pixel work is needed.
*/
#include "gl_local.h"

static int	target_x, target_y, target_w, target_h;	// in the back buffer
static int	tex_w, tex_h;							// the texture's size

void GL_Reflect_BeginTarget (int w, int h)
{
	target_x = r_newrefdef.x;
	target_y = vid.height - (r_newrefdef.y + r_newrefdef.height);
	target_w = w;
	target_h = h;

	qglDepthRange (0, 1);
	qglDepthFunc (GL_LEQUAL);
	qglEnable (GL_SCISSOR_TEST);
	qglScissor (target_x, target_y, w, h);
	qglClearColor (0, 0, 0, 1);		// what shows where the mirrored view sees nothing
	qglClear (GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	qglClearColor (1, 0, 0.5, 0.5);	// ref_gl's usual clear colour
	qglDisable (GL_SCISSOR_TEST);
}

void GL_Reflect_EndTarget (void)
{
	GL_SelectTexture (QGL_TEXTURE0);
	GL_Bind (TEXNUM_REFLECT);
	if (tex_w != target_w || tex_h != target_h)
	{
		tex_w = target_w;
		tex_h = target_h;
		qglTexImage2D (GL_TEXTURE_2D, 0, GL_RGB, tex_w, tex_h, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);
		qglTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
		qglTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		qglTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP);
		qglTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP);
	}
	qglCopyTexSubImage2D (GL_TEXTURE_2D, 0, 0, 0, target_x, target_y, target_w, target_h);

	// the main view draws over the spot; give it a clean depth buffer there
	qglEnable (GL_SCISSOR_TEST);
	qglScissor (target_x, target_y, target_w, target_h);
	qglClear (GL_DEPTH_BUFFER_BIT);
	qglDisable (GL_SCISSOR_TEST);
	qglDepthRange (gldepthmin, gldepthmax);
}

void GL_Reflect_SetClipPlane (const reflect_plane_t *p)
{
	double	eq[4];

	if (!p)
	{
		qglDisable (GL_CLIP_PLANE0);
		return;
	}
	// given in world space: the current modelview is the view's world matrix
	R_Reflect_ClipEquation (p, eq);
	qglClipPlane (GL_CLIP_PLANE0, eq);
	qglEnable (GL_CLIP_PLANE0);
}

void GL_Reflect_BindForWater (int unit)
{
	GL_SelectTexture (unit ? QGL_TEXTURE1 : QGL_TEXTURE0);
	GL_Bind (TEXNUM_REFLECT);
	GL_TexEnv (GL_MODULATE);
	qglEnable (GL_BLEND);
	qglBlendFunc (GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	qglDepthMask (0);
}

void GL_Reflect_DrawWaterPoly (glpoly_t *p, float alpha, const reflect_plane_t *plane)
{
	float	*v, stq[3];
	int		i;

	qglBegin (GL_TRIANGLE_FAN);
	for (i = 0, v = p->verts[0]; i < p->numverts; i++, v += VERTEXSIZE)
	{
		R_Reflect_WaterST (&r_reflect_view, v, r_newrefdef.time, stq);
		qglColor4f (1, 1, 1, alpha * R_Reflect_Fresnel (&r_reflect_view, plane, v));
		qglTexCoord4f (stq[0], stq[1], 0, stq[2]);
		qglVertex3fv (v);
	}
	qglEnd ();
}
