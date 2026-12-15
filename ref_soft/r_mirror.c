/*
** r_mirror.c: water reflections in the software renderer (r_reflect)
**
** The same reflection as OpenGL and Vulkan (ref_shared/r_reflect.h): one
** water level a frame, the scene drawn again from the eye mirrored through
** it, everything below the level clipped away, blended into the water on
** that level more at grazing angles (0.2 looking down, 0.6 along it, times
** the water's own opacity), with a small ripple.
**
** The mirrored view is drawn by the ordinary renderer into the top left of
** the view (r_reflect_scale of its size) before the main view, which then
** draws over it.  In between, its true-colour pixels are kept in refl_buf.
** The edge clipper gets the water plane as a fifth clip plane
** (r_reflect_clip), with an edge along the cut like the screen sides get.
** The water spans look the reflection up per pixel; the view ray, the ripple
** and the blend weight are worked out every 16 pixels and stepped between.
**
** True colour only (sw_texfilter 1): the 8-bit renderer has no reflection.
*/
#include "r_local.h"

cvar_t			*r_reflect;
cvar_t			*r_reflect_scale;
qboolean		r_reflect_pass;
qboolean		r_reflect_active;
reflect_plane_t	r_reflect_plane;
clipplane_t		r_reflect_clip;

static unsigned	*refl_buf;			// the mirrored view, 0x00RRGGBB
static int		refl_size;
static int		refl_w, refl_h;

// the main view, for the water spans
static vrect_t	view;
static vec3_t	view_org, view_fwd, view_right, view_up;
static float	view_xcenter, view_ycenter, view_xscaleinv, view_yscaleinv;
static float	view_time;

static int		ripple_sin[256];	// sin, of 65536
static int		ripple_ready;

/*
================
R_Reflect_SurfOnPlane

A world surface (not a door's or other bmodel's) on this frame's plane.
================
*/
qboolean R_Reflect_SurfOnPlane (msurface_t *fa)
{
	vec3_t	n;
	float	dist;

	if (fa < r_worldmodel->surfaces || fa >= r_worldmodel->surfaces + r_worldmodel->nummodelsurfaces)
		return false;
	VectorCopy (fa->plane->normal, n);
	dist = fa->plane->dist;
	if (fa->flags & SURF_PLANEBACK)
	{
		VectorNegate (n, n);
		dist = -dist;
	}
	if (R_Reflect_SamePlane (&r_reflect_plane, n, dist))
		return true;
	// the same water seen from below (the mirrored eye is under it)
	VectorNegate (n, n);
	return R_Reflect_SamePlane (&r_reflect_plane, n, -dist);
}

qboolean R_Reflect_PointBelow (const vec3_t p)
{
	return DotProduct (p, r_reflect_plane.normal) - r_reflect_plane.dist < 0;
}

static float *SurfVertex (msurface_t *surf, int i)
{
	int		e = r_worldmodel->surfedges[surf->firstedge + i];

	if (e >= 0)
		return r_worldmodel->vertexes[r_worldmodel->edges[e].v[0]].position;
	return r_worldmodel->vertexes[r_worldmodel->edges[-e].v[1]].position;
}

static qboolean BoxOutsideView (const short *minmaxs)
{
	int		i, j;
	vec3_t	p;

	for (i = 0; i < 4; i++)
	{
		// the box corner furthest along the plane's normal
		for (j = 0; j < 3; j++)
			p[j] = view_clipplanes[i].normal[j] >= 0 ? minmaxs[3+j] : minmaxs[j];
		if (DotProduct (p, view_clipplanes[i].normal) - view_clipplanes[i].dist < 0)
			return true;
	}
	return false;
}

/*
================
R_Reflect_FindPlane

After R_MarkLeaves for the main view, as ref_gl's: the level of the water
that covers the most of the view, among the world's water that faces up and
lies below the eye.  Lava and slime don't reflect.
================
*/
static qboolean R_Reflect_FindPlane (reflect_plane_t *out)
{
	int			i, j, k, i2;
	mleaf_t		*leaf;
	msurface_t	*surf, **mark;
	float		*v, n[3], dist, eye, d2, mins[2], maxs[2], area;
	vec3_t		below;
	float		checked[REFLECT_MAX_CANDIDATES];
	qboolean	checked_ok[REFLECT_MAX_CANDIDATES];
	int			numchecked = 0;

	R_Reflect_BeginChoose ();

	for (i = 0, leaf = r_worldmodel->leafs; i < r_worldmodel->numleafs; i++, leaf++)
	{
		if (leaf->visframe != r_visframecount || leaf->contents == CONTENTS_SOLID)
			continue;
		if (r_newrefdef.areabits && !(r_newrefdef.areabits[leaf->area>>3] & (1<<(leaf->area&7))))
			continue;
		if (BoxOutsideView (leaf->minmaxs))
			continue;

		for (j = 0, mark = leaf->firstmarksurface; j < leaf->nummarksurfaces; j++, mark++)
		{
			surf = *mark;
			if (!(surf->flags & SURF_DRAWTURB) || surf->numedges < 3)
				continue;

			VectorCopy (surf->plane->normal, n);
			dist = surf->plane->dist;
			if (surf->flags & SURF_PLANEBACK)
			{
				VectorNegate (n, n);
				dist = -dist;
			}
			if (n[2] < 0.99f)
				continue;			// not level, or faces down
			eye = DotProduct (r_origin, n) - dist;
			if (eye < 1)
				continue;			// the eye is under it

			// water only: look just below the surface once per level
			for (k = 0; k < numchecked; k++)
				if (fabs (checked[k] - dist) < 1)
					break;
			if (k == numchecked)
			{
				if (numchecked == REFLECT_MAX_CANDIDATES)
					continue;
				// the middle of the face: a corner can sit against the bank
				VectorClear (below);
				for (i2 = 0; i2 < surf->numedges; i2++)
					VectorAdd (below, SurfVertex (surf, i2), below);
				VectorScale (below, 1.0f / surf->numedges, below);
				VectorMA (below, -4, n, below);
				checked[k] = dist;
				checked_ok[k] = (Mod_PointInLeaf (below, r_worldmodel)->contents & CONTENTS_WATER) != 0;
				numchecked++;
			}
			if (!checked_ok[k])
				continue;

			// weight: its area over the square of its distance
			mins[0] = mins[1] = 999999;
			maxs[0] = maxs[1] = -999999;
			for (k = 0; k < surf->numedges; k++)
			{
				v = SurfVertex (surf, k);
				if (v[0] < mins[0]) mins[0] = v[0];
				if (v[1] < mins[1]) mins[1] = v[1];
				if (v[0] > maxs[0]) maxs[0] = v[0];
				if (v[1] > maxs[1]) maxs[1] = v[1];
			}
			area = (maxs[0] - mins[0]) * (maxs[1] - mins[1]);
			v = SurfVertex (surf, 0);
			d2 = (v[0]-r_origin[0])*(v[0]-r_origin[0]) + (v[1]-r_origin[1])*(v[1]-r_origin[1])
				+ eye*eye;
			if (d2 < 64*64)
				d2 = 64*64;
			R_Reflect_AddCandidate (n, dist, area / d2);
		}
	}

	return R_Reflect_ChoosePlane (out);
}

/*
================
R_Reflect_KeepBand

Copies the finished mirrored view out of the view buffer.
================
*/
static void R_Reflect_KeepBand (int band, void *arg)
{
	int		nb = (int)(size_t)arg;
	int		y0 = refl_h * band / nb, y1 = refl_h * (band + 1) / nb;
	int		x, y, ofs;

	for (y = y0; y < y1; y++)
	{
		unsigned *out = refl_buf + y * refl_w;
		ofs = (view.y + y) * vid.width + view.x;
		for (x = 0; x < refl_w; x++, ofs++)
			out[x] = TC_CURRENT (ofs);
	}
}

/*
================
R_Reflect_Frame

Called after R_MarkLeaves for the main view.  When there is water to
reflect, draws the mirrored view, keeps it, and sets the main view up again.
================
*/
void R_Reflect_Frame (void)
{
	refdef_t	saved;
	vec3_t		savedorg, savedangles;
	mleaf_t		*viewleaf = r_viewleaf;
	int			viewcluster = r_viewcluster;
	float		scale;
	int			i, nb;

	r_reflect_active = false;
	if (!r_reflect->value || !r_tc_frame || r_dowarp || !r_worldmodel
		|| (r_newrefdef.rdflags & (RDF_NOWORLDMODEL|RDF_UNDERWATER)))
		return;
	if (!R_Reflect_FindPlane (&r_reflect_plane))
		return;

	scale = r_reflect_scale->value;
	if (scale < 0.125f)
		scale = 0.125f;
	else if (scale > 1)
		scale = 1;
	refl_w = (int)(r_newrefdef.width * scale);
	refl_h = (int)(r_newrefdef.height * scale);
	if (refl_w < 16 || refl_h < 16)
		return;
	if (refl_w * refl_h > refl_size)
	{
		free (refl_buf);
		refl_size = refl_w * refl_h;
		refl_buf = malloc (refl_size * 4);
		if (!refl_buf)
		{
			refl_size = 0;
			return;
		}
	}

	if (!ripple_ready)
	{
		for (i = 0; i < 256; i++)
			ripple_sin[i] = (int)(65536 * sin (i * 2 * M_PI / 256));
		ripple_ready = 1;
	}

	// the main view, which the water spans are worked out from
	view = r_refdef.vrect;
	VectorCopy (r_origin, view_org);
	VectorCopy (vpn, view_fwd);
	VectorCopy (vright, view_right);
	VectorCopy (vup, view_up);
	view_xcenter = xcenter;
	view_ycenter = ycenter;
	view_xscaleinv = xscaleinv;
	view_yscaleinv = yscaleinv;
	view_time = r_newrefdef.time;

	// the mirrored view: same shape, at the top left of the view
	saved = r_newrefdef;
	VectorCopy (r_refdef.vieworg, savedorg);
	VectorCopy (r_refdef.viewangles, savedangles);
	R_Reflect_MirrorView (&r_reflect_plane, saved.vieworg, saved.viewangles,
		r_newrefdef.vieworg, r_newrefdef.viewangles);
	r_newrefdef.width = refl_w;
	r_newrefdef.height = refl_h;
	VectorCopy (r_newrefdef.vieworg, r_refdef.vieworg);
	VectorCopy (r_newrefdef.viewangles, r_refdef.viewangles);

	VectorCopy (r_reflect_plane.normal, r_reflect_clip.normal);
	r_reflect_clip.dist = r_reflect_plane.dist;
	r_reflect_clip.next = NULL;
	r_reflect_clip.leftedge = r_reflect_clip.rightedge = false;
	r_reflect_clip.reserved[0] = 1;		// R_ClipEdge: make the edge along it

	r_reflect_pass = true;

	R_SetupFrame ();
	// keep the main view's PVS: the mirrored eye is often inside the floor
	r_viewleaf = viewleaf;
	r_viewcluster = viewcluster;
	R_TC_SetupFrame ();
	R_MarkLeaves ();
	R_PushDlights (r_worldmodel);
	R_EdgeDrawing ();
	R_TC_WorldDone ();
	R_DrawEntitiesOnList ();
	R_FlushAliasJobs ();
	R_DrawParticles ();
	R_DrawAlphaSurfaces ();

	nb = r_numthreads * 2;
	R_RunJobs (R_Reflect_KeepBand, nb, (void *)(size_t)nb);

	r_reflect_pass = false;

	// the main view again
	r_newrefdef = saved;
	VectorCopy (savedorg, r_refdef.vieworg);
	VectorCopy (savedangles, r_refdef.viewangles);
	R_SetupFrame ();
	R_TC_SetupFrame ();
	R_MarkLeaves ();

	r_reflect_active = r_tc_frame;
}

/*
================
Water spans

For a pixel of the main view: the point of the water plane it shows, the
blend weight there (fresnel times the water's opacity) and the ripple, as
R_Reflect_WaterST and R_Reflect_Fresnel give them for ref_gl.
================
*/
typedef struct
{
	float	w;			// blend weight, of 1
	float	p1, p2;		// ripple phases, of a turn
} reflpoint_t;

static void R_Reflect_Point (float x, float y, float alpha, reflpoint_t *out)
{
	vec3_t	d, p;
	float	dx = (x - view_xcenter) * view_xscaleinv;
	float	dy = (y - view_ycenter) * view_yscaleinv;
	float	dn, len, t, c;
	int		j;

	for (j = 0; j < 3; j++)
		d[j] = view_fwd[j] + dx * view_right[j] - dy * view_up[j];
	dn = DotProduct (d, r_reflect_plane.normal);
	len = sqrt (DotProduct (d, d));
	c = len > 0 ? fabs (dn) / len : 1;
	if (c > 1)
		c = 1;
	out->w = (0.2f + 0.4f * (1 - c)) * alpha;

	if (dn > -0.0001f)
		dn = -0.0001f;		// looking up: the span is only just on the water
	t = (r_reflect_plane.dist - DotProduct (view_org, r_reflect_plane.normal)) / dn;
	for (j = 0; j < 3; j++)
		p[j] = view_org[j] + d[j] * t;

	// as R_Reflect_WaterST: sin (time * 1.7 + x * 0.031 + y * 0.017) ...
	out->p1 = (view_time * 1.7f + p[0] * 0.031f + p[1] * 0.017f) / (2 * M_PI);
	out->p2 = (view_time * 1.3f + p[1] * 0.029f - p[0] * 0.013f) / (2 * M_PI);
}

static unsigned PhaseFixed (float turns)
{
	turns -= floor (turns);
	return (unsigned)(turns * 256 * 65536);
}

// a 16th of a phase change, wrapped (far off, it turns many times a pixel)
static unsigned PhaseStep (float turns)
{
	turns /= 16;
	turns -= floor (turns);
	return (unsigned)(turns * 256 * 65536);
}

void R_Reflect_SpanBegin (reflspan_t *r, int ofs, float alpha)
{
	r->y = ofs / vid.width;
	r->x = ofs - r->y * vid.width;
	r->alpha = alpha;
	r->left = 0;

	// target column and row (the target is upside down), 16.16 pixels
	r->ustep = (int)((float)refl_w / view.width * 65536);
	r->u = (int)(((r->x - view.x + 0.5f) * refl_w / view.width - 0.5f) * 65536);
	r->v = (int)(((1 - (r->y - view.y + 0.5f) / view.height) * refl_h - 0.5f) * 65536);
}

void R_Reflect_SpanRun (reflspan_t *r)
{
	reflpoint_t	a, b;

	R_Reflect_Point (r->x, r->y, r->alpha, &a);
	R_Reflect_Point (r->x + 16, r->y, r->alpha, &b);
	r->left = 16;
	r->w = (int)(a.w * 256 * 65536);
	r->wstep = (int)((b.w - a.w) * 256 * 65536) / 16;
	r->p1 = PhaseFixed (a.p1);
	r->p1step = PhaseStep (b.p1 - a.p1);
	r->p2 = PhaseFixed (a.p2);
	r->p2step = PhaseStep (b.p2 - a.p2);
}

unsigned R_Reflect_Sample (const reflspan_t *r)
{
	// ripple: 0.006 of the view each way, as ref_gl
	int		u = r->u + (int)(((long long)ripple_sin[(r->p1 >> 16) & 255] * refl_w * 393) >> 16);
	int		v = r->v - (int)(((long long)ripple_sin[(r->p2 >> 16) & 255] * refl_h * 393) >> 16);
	int		x0, y0, x1, y1, fx, fy;
	const unsigned	*row0, *row1;

	if (u < 0) u = 0;
	if (v < 0) v = 0;
	x0 = u >> 16;
	y0 = v >> 16;
	fx = (u >> 8) & 255;
	fy = (v >> 8) & 255;
	if (x0 >= refl_w - 1) { x0 = refl_w - 1; fx = 0; }
	if (y0 >= refl_h - 1) { y0 = refl_h - 1; fy = 0; }
	x1 = (x0 + 1 < refl_w) ? x0 + 1 : x0;
	y1 = (y0 + 1 < refl_h) ? y0 + 1 : y0;
	row0 = refl_buf + y0 * refl_w;
	row1 = refl_buf + y1 * refl_w;
	return TC_Bilerp (row0[x0], row0[x1], row1[x0], row1[x1], fx, fy) & 0xFFFFFF;
}
