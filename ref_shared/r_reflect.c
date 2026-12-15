/*
** r_reflect.c: water reflection math shared by the renderers (see r_reflect.h)
*/
#include <math.h>
#include "r_reflect.h"

#define DOT(a,b)	((a)[0]*(b)[0]+(a)[1]*(b)[1]+(a)[2]*(b)[2])

static struct
{
	float	normal[3];
	float	dist;
	float	weight;
} cand[REFLECT_MAX_CANDIDATES];
static int	numcand;

void R_Reflect_BeginChoose (void)
{
	numcand = 0;
}

int R_Reflect_SamePlane (const reflect_plane_t *p, const float normal[3], float dist)
{
	return DOT (p->normal, normal) > 0.999f && fabs (p->dist - dist) < 1.0f;
}

void R_Reflect_AddCandidate (const float normal[3], float dist, float weight)
{
	int		i;

	for (i = 0; i < numcand; i++)
	{
		if (DOT (cand[i].normal, normal) > 0.999f && fabs (cand[i].dist - dist) < 1.0f)
		{
			cand[i].weight += weight;
			return;
		}
	}
	if (numcand == REFLECT_MAX_CANDIDATES)
		return;
	cand[numcand].normal[0] = normal[0];
	cand[numcand].normal[1] = normal[1];
	cand[numcand].normal[2] = normal[2];
	cand[numcand].dist = dist;
	cand[numcand].weight = weight;
	numcand++;
}

int R_Reflect_ChoosePlane (reflect_plane_t *out)
{
	int		i, best = -1;

	for (i = 0; i < numcand; i++)
		if (cand[i].weight > 0 && (best < 0 || cand[i].weight > cand[best].weight))
			best = i;
	if (best < 0)
		return 0;
	out->normal[0] = cand[best].normal[0];
	out->normal[1] = cand[best].normal[1];
	out->normal[2] = cand[best].normal[2];
	out->dist = cand[best].dist;
	return 1;
}

void R_Reflect_MirrorView (const reflect_plane_t *p,
	const float org[3], const float angles[3],
	float out_org[3], float out_angles[3])
{
	float	d = DOT (p->normal, org) - p->dist;

	out_org[0] = org[0] - 2 * d * p->normal[0];
	out_org[1] = org[1] - 2 * d * p->normal[1];
	out_org[2] = org[2] - 2 * d * p->normal[2];
	out_angles[0] = -angles[0];
	out_angles[1] = angles[1];
	out_angles[2] = -angles[2];
}

void R_Reflect_ClipEquation (const reflect_plane_t *p, double eq[4])
{
	eq[0] = p->normal[0];
	eq[1] = p->normal[1];
	eq[2] = p->normal[2];
	eq[3] = -p->dist;
}

void R_Reflect_WaterST (const reflect_view_t *v, const float point[3],
	float time, float stq[3])
{
	float	d[3], x, y, q;
	float	rs, rt;

	d[0] = point[0] - v->org[0];
	d[1] = point[1] - v->org[1];
	d[2] = point[2] - v->org[2];

	q = DOT (d, v->forward);
	if (q < 0.01f)
		q = 0.01f;				// behind the eye: clipped anyway
	x = DOT (d, v->right) / v->tan_x;	// ndc x * q
	y = DOT (d, v->up) / v->tan_y;		// ndc y * q

	// the ripple: a small sway of the reflected image, in screen units
	rs = 0.006f * sinf (time * 1.7f + point[0] * 0.031f + point[1] * 0.017f);
	rt = 0.006f * sinf (time * 1.3f + point[1] * 0.029f - point[0] * 0.013f);

	stq[0] = 0.5f * x + (0.5f + rs) * q;
	stq[1] = -0.5f * y + (0.5f + rt) * q;	// the target is upside down
	stq[2] = q;
}

float R_Reflect_Fresnel (const reflect_view_t *v, const reflect_plane_t *p,
	const float point[3])
{
	float	d[3], len, c;

	d[0] = v->org[0] - point[0];
	d[1] = v->org[1] - point[1];
	d[2] = v->org[2] - point[2];
	len = sqrtf (DOT (d, d));
	if (len < 0.001f)
		return 0.2f;
	c = fabsf (DOT (d, p->normal)) / len;
	if (c > 1)
		c = 1;
	return 0.2f + 0.4f * (1 - c);
}
