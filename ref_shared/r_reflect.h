/*
** r_reflect.h: water reflections (r_reflect cvar), shared by the renderers
**
** One reflection plane a frame: the level of the water that matters most in
** the view.  The scene is drawn a second time, from the eye mirrored through
** that plane, into a smaller target (r_reflect_scale of the view), with
** everything below the plane clipped away.  The water at that level then
** blends the target over its own texture, more at grazing angles.
**
** A camera at the mirrored eye with mirrored pitch and roll sees the
** reflection upside down, so the screen position of a point on the water,
** taken from the real eye, is where it lies in the target with t flipped.
** R_Reflect_WaterST gives that position as projective coordinates (s*q, t*q,
** q), which stay correct across a large polygon; divide by q per pixel.
**
** This file is plain math with no renderer types, so ref_gl, ref_vk and
** ref_soft give the same result for the same view.
*/
#ifndef R_REFLECT_H
#define R_REFLECT_H

typedef struct
{
	float	normal[3];		// unit normal, pointing up out of the water
	float	dist;			// DotProduct (normal, point on plane)
} reflect_plane_t;

/* the view the reflection is seen from: same fields as refdef_t */
typedef struct
{
	float	org[3];
	float	forward[3], right[3], up[3];
	float	tan_x, tan_y;	// tan (fov_x / 2), tan (fov_y / 2)
} reflect_view_t;

#define REFLECT_MAX_CANDIDATES	8

/*
** Choosing the plane.  Call R_Reflect_BeginChoose, then
** R_Reflect_AddCandidate once for each visible water surface that faces up
** and lies below the eye (weight: its rough on-screen size, for example
** area / distance squared), then R_Reflect_ChoosePlane.  Surfaces less than
** a unit apart in height count as one level.  Returns 0 when there is
** nothing worth reflecting.
*/
void	R_Reflect_BeginChoose (void);
void	R_Reflect_AddCandidate (const float normal[3], float dist, float weight);
int		R_Reflect_ChoosePlane (reflect_plane_t *out);

/* does a surface plane lie on the chosen plane */
int		R_Reflect_SamePlane (const reflect_plane_t *p, const float normal[3], float dist);

/*
** The mirrored camera: the eye mirrored through the plane, pitch and roll
** negated (yaw kept; the plane is level).  Draw the scene from it into the
** target as an ordinary view, with the same fov and aspect as the main view.
*/
void	R_Reflect_MirrorView (const reflect_plane_t *p,
			const float org[3], const float angles[3],
			float out_org[3], float out_angles[3]);

/* the clip plane for the mirrored pass: keep a*x + b*y + c*z + d >= 0 */
void	R_Reflect_ClipEquation (const reflect_plane_t *p, double eq[4]);

/*
** Per water vertex: projective target coordinates (s*q, t*q, q) for point,
** in 0..1 of the target with t = 0 at the bottom row (GL's convention; flip
** for a target stored top down), with the ripple added; and the blend
** weight (fresnel): 0.2 looking straight down, 0.6 at grazing angles.
*/
void	R_Reflect_WaterST (const reflect_view_t *v, const float point[3],
			float time, float stq[3]);
float	R_Reflect_Fresnel (const reflect_view_t *v, const reflect_plane_t *p,
			const float point[3]);

#endif
