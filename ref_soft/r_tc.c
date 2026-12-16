/*
** r_tc.c - true-colour world surfaces for the software renderer
**
** sw_texfilter 1 makes walls and floors look like the GL renderer: RGB
** lightmaps (coloured light), a 32-bit surface cache and bilinear texture
** filtering.  Everything else (models, sprites, particles, water, sky, 2D)
** stays in the classic 8-bit pipeline.
**
** How it fits together:
**   - each surface cache entry gets a second, 32-bit plane next to the
**     8-bit one (R_TC_DrawSurface), built from the base palette and an RGB
**     lightmap whose brightness curve is measured from colormap.pcx, so the
**     overall brightness matches the 8-bit renderer and its models;
**   - D_DrawSpans16_TC draws the normal 8-bit pixel (translucent effects,
**     water and the HUD still blend against it) and also writes a bilinear
**     32-bit pixel, tagged with the frame number, to tc_buffer;
**   - every true-colour writer (world spans, alias models) also records the
**     8-bit value it wrote in tc_index8; at present time a pixel shows the
**     32-bit colour only if its tag is current and the 8-bit frame still
**     holds that value, i.e. nothing 8-bit (particles, translucency, HUD)
**     was drawn over it since.
**
** Only the 32-bit DIB presenter (windowed / borderless) composes; exclusive
** DirectDraw 8-bit modes fall back to the classic look.  The underwater
** warp also falls back for that frame.
*/

#include "r_local.h"
#include "../ref_shared/r_upscaled.h"

int			sw_tc_supported;
int			r_aliastint[3] = {256, 256, 256};
int			r_alias_tcalpha = 170;	// set by the presenter when it can compose
int			r_tc_cachemode;		// surface caches carry a 32-bit plane
int			r_tc_upmode;		// and r_upscaled: nearby ones at 2x (latched with it)
qboolean	r_tc_frame;			// the world of this frame is drawn in true colour
qboolean	r_tc_present;		// compose at present time
int			tc2d_x0, tc2d_y0, tc2d_x1, tc2d_y1;	// r_upscaled_pics: where this frame's 2D pixels are (x1 <= x0: none)

unsigned	*tc_buffer;
byte		*tc_index8;		// the 8-bit value written beside each 32-bit pixel
static int		tc_size;
unsigned	tc_tag;

int			tc_fac[1024];		// light "t" >> 4 -> brightness, 8.8
byte		tc_fullbright[256+4];	// +4: the AVX2 fill reads it four bytes at a time
unsigned	tc_wallpal[256];
byte		tc_wallfb[256+4];
static int		tc_glcurve;			// the tables are for sw_lightcurve 1
int			tc_lightcap = 1 << 24;	// see r_local.h
int			r_alias_gllight;

// OpenGL's intensity 2 (gl_image.c intensitytable): every colour channel
// doubled and clamped, alpha kept, for skins drawn as OpenGL draws them
static void TC_Intensity2 (unsigned *p, int n)
{
	int i;
	for (i=0 ; i<n ; i++)
	{
		unsigned	c = p[i];
		int			r = ((c >> 16) & 0xFF) * 2, g = ((c >> 8) & 0xFF) * 2, b = (c & 0xFF) * 2;
		if (r > 255) r = 255;
		if (g > 255) g = 255;
		if (b > 255) b = 255;
		p[i] = (c & 0xFF000000u) | (r << 16) | (g << 8) | b;
	}
}
static float	tc_glmodulate;		// and this gl_modulate
unsigned	*r_aliasskin32;		// skin of the alias model being drawn, or NULL
unsigned	*r_aliasskingl;
int			r_aliasskinglw, r_aliasskinglh;
unsigned	*r_aliasskinup;		// its upscaled copy at 2x or 4x, or NULL
int			r_aliasskinupshift;
unsigned	tc_pal[256];
unsigned	*r_turb_pbase32;		// true-colour water texture for D_DrawTurbulent8Span, or NULL
qboolean	r_turb_reflect;		// that water is on the reflection plane (r_mirror.c)
static qboolean	tc_tables_ok;

static int		tc_bl[3][1024];		// per-channel brightness factors, 8.8

/*
=================
R_TC_InitTables

Measure how bright each colormap row is relative to the base palette, so
the 32-bit surfaces get exactly the 8-bit renderer's light response.
=================
*/
static int TC_Lum (unsigned c)
{
	return (c & 0xFF) * 77 + ((c >> 8) & 0xFF) * 150 + ((c >> 16) & 0xFF) * 29;
}

void R_TC_InitTables (void)
{
	int		r, i, k;
	double	bright[64];
	byte	*cmap = (byte *)vid.colormap;

	if (!cmap)
		return;

	for (i=0 ; i<256 ; i++)
	{
		unsigned p = d_8to24table[i];
		tc_pal[i] = ((p & 0xFF) << 16) | (p & 0xFF00) | ((p >> 16) & 0xFF);
	}

	for (i=0 ; i<256 ; i++)
	{
		tc_fullbright[i] = 1;
		for (r=0 ; r<64 ; r++)
			if (cmap[r*256+i] != i)
			{
				tc_fullbright[i] = 0;
				break;
			}
	}

	for (r=0 ; r<64 ; r++)
	{
		double num = 0, den = 0;
		for (i=0 ; i<256 ; i++)
		{
			if (tc_fullbright[i])
				continue;
			num += TC_Lum (d_8to24table[cmap[r*256+i]]);
			den += TC_Lum (d_8to24table[i]);
		}
		bright[r] = den > 0 ? num / den : 1.0;
	}

	for (k=0 ; k<1024 ; k++)
	{
		int		t = k << 4;
		int		row;
		double	f, b;

		if (t < 64)
			t = 64;
		row = t >> 8;
		if (row > 63)
			row = 63;
		f = (t & 0xFF) / 256.0;
		b = bright[row] * (1 - f) + bright[row < 63 ? row+1 : 63] * f;
		tc_fac[k] = (int)(b * 256 + 0.5);
	}

	// models (sw_lightcurve 1): a vertex's light is OpenGL's shadedot,
	// 0 to 2, stored as llight = shadedot * 512 << 4; the factor is it * 256,
	// times the model's shadelight (the tint), capped at 1 as OpenGL
	// clamps vertex colours
	tc_lightcap = (sw_lightcurve->value != 0) ? 256 : 1 << 24;
	if (sw_lightcurve->value != 0)
		for (k=0 ; k<1024 ; k++)
			tc_fac[k] = (k + 1) >> 1;

	// walls: OpenGL uploads them through intensitytable (intensity 2,
	// clamped) and lights every texel, fullbright colours included
	tc_glcurve = sw_lightcurve->value != 0;
	tc_glmodulate = gl_modulate_sw->value;
	for (i=0 ; i<256 ; i++)
	{
		unsigned p = d_8to24table[i];
		if (tc_glcurve)
		{
			int c0 = (p & 0xFF) * 2, c1 = ((p >> 8) & 0xFF) * 2, c2 = ((p >> 16) & 0xFF) * 2;
			if (c0 > 255) c0 = 255;
			if (c1 > 255) c1 = 255;
			if (c2 > 255) c2 = 255;
			tc_wallpal[i] = (p & 0xFF000000u) | (c2 << 16) | (c1 << 8) | c0;
			tc_wallfb[i] = 0;
		}
		else
		{
			tc_wallpal[i] = p;
			tc_wallfb[i] = tc_fullbright[i];
		}
	}

	tc_tables_ok = true;
}

/*
=================
R_TC_BuildLightMapGL

sw_lightcurve 1: the light factors OpenGL's lightmap gives (gl_light.c
R_BuildLightMap and R_AddDynamicLights, same float maths): samples times
gl_modulate and the style's colour, dynamic lights added, a sample whose
brightest channel passes 255 scaled down to it, truncated to bytes.  The
wall texel (intensity 2, tc_wallpal) is multiplied by that over 255, which
the fill's 8.8 factor does as lm * 256 / 255.
=================
*/
#define TC_GL_DLIGHT_CUTOFF	64

static void R_TC_BuildLightMapGL (msurface_t *surf, int smax, int tmax, int size)
{
	static float	bl[3*1024];
	int				i, c, maps, nummaps;

	if (r_fullbright->value || !r_worldmodel->lightdata_rgb || !surf->samples_rgb)
	{
		for (i=0 ; i<size*3 ; i++)
			bl[i] = 255;
	}
	else
	{
		const byte	*lightmap = surf->samples_rgb;
		float		scale[3];

		for (nummaps = 0 ; nummaps < MAXLIGHTMAPS && surf->styles[nummaps] != 255 ; nummaps++)
			;
		if (nummaps != 1)
			memset (bl, 0, sizeof(bl[0]) * size * 3);
		for (maps = 0 ; maps < nummaps ; maps++)
		{
			for (c=0 ; c<3 ; c++)
				scale[c] = tc_glmodulate * r_newrefdef.lightstyles[surf->styles[maps]].rgb[c];
			if (nummaps == 1)
				for (i=0 ; i<size*3 ; i++)
					bl[i] = lightmap[i] * scale[i % 3];
			else
				for (i=0 ; i<size*3 ; i++)
					bl[i] += lightmap[i] * scale[i % 3];
			lightmap += size*3;
		}

		if (surf->dlightframe == r_framecount)
		{
			int			lnum, s, t, sd, td;
			float		fdist, frad, fminlight, fsacc, ftacc;
			vec3_t		impact, local;
			mtexinfo_t	*tex = surf->texinfo;
			dlight_t	*dl;
			float		*pfBL;

			for (lnum=0 ; lnum<r_newrefdef.num_dlights ; lnum++)
			{
				if (!(surf->dlightbits & (1<<lnum)))
					continue;
				dl = &r_newrefdef.dlights[lnum];
				frad = dl->intensity;
				fdist = DotProduct (dl->origin, surf->plane->normal) - surf->plane->dist;
				frad -= fabs(fdist);
				fminlight = TC_GL_DLIGHT_CUTOFF;
				if (frad < fminlight)
					continue;
				fminlight = frad - fminlight;
				for (i=0 ; i<3 ; i++)
					impact[i] = dl->origin[i] - surf->plane->normal[i]*fdist;
				local[0] = DotProduct (impact, tex->vecs[0]) + tex->vecs[0][3] - surf->texturemins[0];
				local[1] = DotProduct (impact, tex->vecs[1]) + tex->vecs[1][3] - surf->texturemins[1];

				pfBL = bl;
				for (t = 0, ftacc = 0 ; t<tmax ; t++, ftacc += 16)
				{
					td = local[1] - ftacc;
					if (td < 0)
						td = -td;
					for (s=0, fsacc = 0 ; s<smax ; s++, fsacc += 16, pfBL += 3)
					{
						if (pfBL >= bl + 3*1024)
							break;
						sd = (int)(local[0] - fsacc);
						if (sd < 0)
							sd = -sd;
						if (sd > td)
							fdist = sd + (td>>1);
						else
							fdist = td + (sd>>1);
						if (fdist < fminlight)
						{
							pfBL[0] += (frad - fdist) * dl->color[0];
							pfBL[1] += (frad - fdist) * dl->color[1];
							pfBL[2] += (frad - fdist) * dl->color[2];
						}
					}
				}
			}
		}
	}

	for (i=0 ; i<size ; i++)
	{
		int r = (int)bl[i*3+0], g = (int)bl[i*3+1], b = (int)bl[i*3+2], max;

		if (r < 0) r = 0;
		if (g < 0) g = 0;
		if (b < 0) b = 0;
		max = r > g ? r : g;
		if (b > max)
			max = b;
		if (max > 255)
		{
			float t = 255.0F / max;
			r = r*t;
			g = g*t;
			b = b*t;
		}
		tc_bl[0][i] = (r * 256 + 127) / 255;
		tc_bl[1][i] = (g * 256 + 127) / 255;
		tc_bl[2][i] = (b * 256 + 127) / 255;
	}
}

/*
=================
R_TC_BuildLightMap

Same as R_BuildLightMap, per colour channel, ending in brightness factors.
=================
*/
void R_TC_BuildLightMap (void)
{
	int			smax, tmax, size, i, c, maps;
	msurface_t	*surf = r_drawsurf.surf;
	byte		*lightmap;
	unsigned	scale;
	int			bl[3][1024];

	smax = (surf->extents[0]>>4)+1;
	tmax = (surf->extents[1]>>4)+1;
	size = smax*tmax;
	if (size > 1024)
		size = 1024;

	// translucent surfaces (glass) aren't lit in GL: the texture shows at
	// its own brightness, so what's behind it shows through the same way
	if (surf->texinfo->flags & (SURF_TRANS33|SURF_TRANS66))
	{
		// (OpenGL: the intensity-2 texture times 1/intensity)
		for (c=0 ; c<3 ; c++)
			for (i=0 ; i<size ; i++)
				tc_bl[c][i] = tc_glcurve ? 128 : 256;
		return;
	}

	if (tc_glcurve)
	{
		R_TC_BuildLightMapGL (surf, smax, tmax, size);
		return;
	}

	memset (bl, 0, sizeof(bl[0][0])*3*1024);

	if (r_fullbright->value || !r_worldmodel->lightdata_rgb)
	{
		for (c=0 ; c<3 ; c++)
			for (i=0 ; i<size ; i++)
				bl[c][i] = 255*256;	// fully lit
	}
	else
	{
		lightmap = surf->samples_rgb;
		if (lightmap)
			for (maps = 0 ; maps < MAXLIGHTMAPS && surf->styles[maps] != 255 ; maps++)
			{
				scale = r_drawsurf.lightadj[maps];
				for (i=0 ; i<size ; i++)
				{
					bl[0][i] += lightmap[i*3+0] * scale;
					bl[1][i] += lightmap[i*3+1] * scale;
					bl[2][i] += lightmap[i*3+2] * scale;
				}
				lightmap += size*3;
			}

		// dynamic lights, coloured
		if (surf->dlightframe == r_framecount)
		{
			int			lnum, sd, td, s, t, neg;
			float		dist, rad, minlight;
			vec3_t		impact, local;
			mtexinfo_t	*tex = surf->texinfo;
			dlight_t	*dl;

			for (lnum=0 ; lnum<r_newrefdef.num_dlights ; lnum++)
			{
				if (!(surf->dlightbits & (1<<lnum)))
					continue;
				dl = &r_newrefdef.dlights[lnum];
				rad = dl->intensity;
				neg = 0;
				if (rad < 0)
				{
					neg = 1;
					rad = -rad;
				}
				dist = DotProduct (dl->origin, surf->plane->normal) - surf->plane->dist;
				rad -= fabs(dist);
				minlight = 32;
				if (rad < minlight)
					continue;
				minlight = rad - minlight;
				for (i=0 ; i<3 ; i++)
					impact[i] = dl->origin[i] - surf->plane->normal[i]*dist;
				local[0] = DotProduct (impact, tex->vecs[0]) + tex->vecs[0][3] - surf->texturemins[0];
				local[1] = DotProduct (impact, tex->vecs[1]) + tex->vecs[1][3] - surf->texturemins[1];

				for (t = 0 ; t<tmax ; t++)
				{
					td = local[1] - t*16;
					if (td < 0)
						td = -td;
					for (s=0 ; s<smax ; s++)
					{
						int idx = t*smax + s;
						sd = local[0] - s*16;
						if (sd < 0)
							sd = -sd;
						if (sd > td)
							dist = sd + (td>>1);
						else
							dist = td + (sd>>1);
						if (dist >= minlight || idx >= 1024)
							continue;
						for (c=0 ; c<3 ; c++)
						{
							int add = (int)((rad - dist) * 256 * dl->color[c]);
							if (neg)
							{
								bl[c][idx] -= add;
								if (bl[c][idx] < minlight)
									bl[c][idx] = minlight;
							}
							else
								bl[c][idx] += add;
						}
					}
				}
			}
		}
	}

	// to brightness factors, through the same curve as the 8-bit colormap
	for (c=0 ; c<3 ; c++)
		for (i=0 ; i<size ; i++)
		{
			int t = bl[c][i];
			if (t < 0)
				t = 0;
			t = (255*256 - t) >> (8 - VID_CBITS);
			if (t < (1 << 6))
				t = (1 << 6);
			if (t > 16383)
				t = 16383;
			tc_bl[c][i] = tc_fac[t >> 4];
		}
}

/*
=================
R_TC_DrawSurface

Fill the 32-bit plane of a surface cache entry: texture * smooth RGB light.
=================
*/
const int *R_TC_LightFactors (void)
{
	if (!tc_tables_ok)
		R_TC_InitTables ();
	R_TC_BuildLightMap ();
	return &tc_bl[0][0];
}

void R_TC_DrawSurface (surfcache_t *cache)
{
	const int *bl = R_TC_LightFactors ();
	R_TC_FillSurface (cache, r_drawsurf.surf, r_drawsurf.image, r_drawsurf.surfmip,
		r_drawsurf.surfwidth, r_drawsurf.surfheight, bl, 1024);
}

/*
=================
R_TC_UpscaledPixels

r_upscaled: the image's AI-upscaled replacement (upscaled/<name>.png),
area-averaged to twice the size of mip 0 (walls: the surface cache's 2x
planes), or kept at up to 4x for model skins (sampled directly, and a view
weapon fills much of the screen), as 0xAARRGGBB like pixels32;
image->upshift says which.
Loaded once, on first use (main thread only); NULL when there is none.
=================
*/
unsigned *R_TC_UpscaledPixels (image_t *image)
{
	byte		*pic;
	int			pw, ph, w2, h2, x, y, sh = 1;

	// a skin built for the other light curve: load it again
	if (image->type == it_skin && image->uptried && image->upgl != tc_glcurve)
	{
		free (image->up32);
		image->up32 = NULL;
		image->uptried = 0;
	}

	if (image->up32 || image->uptried)
		return image->up32;
	image->uptried = 1;
	image->upgl = tc_glcurve;
	if (!image->pixels[0] || image->width < 1 || image->height < 1)
		return NULL;

	pic = Upscaled_Load (image->name, &pw, &ph);
	if (!pic)
		return NULL;
	if (image->type == it_skin && pw >= image->width * 4)
		sh = 2;
	w2 = image->width << sh;
	h2 = image->height << sh;
	// a replacement smaller than 2x, or of another shape, is not worth it
	if (pw < w2 || ph < h2 || pw * image->height != ph * image->width)
	{
		Upscaled_Free (pic);
		return NULL;
	}
	image->up32 = malloc (w2 * h2 * 4);
	image->upshift = sh;
	if (image->up32)
	{
		for (y=0 ; y<h2 ; y++)
		{
			int y0 = y * ph / h2, y1 = (y + 1) * ph / h2;
			for (x=0 ; x<w2 ; x++)
			{
				int			x0 = x * pw / w2, x1 = (x + 1) * pw / w2, i, j, n;
				unsigned	sum[4] = {0, 0, 0, 0};

				for (j=y0 ; j<y1 ; j++)
					for (i=x0 ; i<x1 ; i++)
					{
						const byte *q = pic + (j*pw + i)*4;
						sum[0] += q[0]; sum[1] += q[1]; sum[2] += q[2]; sum[3] += q[3];
					}
				n = (x1 - x0) * (y1 - y0);
				image->up32[y*w2 + x] = ((sum[3] + n/2) / n << 24) | ((sum[0] + n/2) / n << 16)
					| ((sum[1] + n/2) / n << 8) | ((sum[2] + n/2) / n);
			}
		}
	}
	Upscaled_Free (pic);
	if (image->up32 && image->type == it_skin && tc_glcurve)
		TC_Intensity2 (image->up32, w2 * h2);
	return image->up32;
}

/*
=================
R_TC_PreloadUpscaled

At the end of map loading: load the upscaled copies of the map's walls and
the registered skins now, so the first look at each doesn't hitch (the PC
benchmark's p99 frame time tripled when they loaded during play).
=================
*/
void R_TC_PreloadUpscaled (void)
{
	extern image_t	r_images[];
	extern int		numr_images;
	extern int		registration_sequence;
	image_t			*image;
	int				i, n = 0;

	if (!r_upscaled->value || sw_texfilter->value != 1)
		return;
	for (i=0, image=r_images ; i<numr_images ; i++, image++)
		if (image->registration_sequence == registration_sequence
			&& (image->type == it_wall || image->type == it_skin)
			&& R_TC_UpscaledPixels (image))
			n++;
	ri.Con_Printf (PRINT_DEVELOPER, "%i upscaled textures loaded\n", n);
}

/*
=================
R_TC_FillSurfaceUp

R_TC_FillSurface for a 2x plane (cache->tcshift 1, mip 0 only): colour
from the upscaled image, light interpolated at the finer step, and
fullbright decided by the 8-bit texel underneath.  An animated texture
keeps its 2x block from frame to frame; a frame without an upscaled copy
fills it from its 8-bit texels.
=================
*/
static void R_TC_FillSurfaceUp (surfcache_t *cache, image_t *mt, int w, int h,
	int soff, int toff, const int *bl, int chanstride, int lw)
{
	const int	sh = cache->tcshift;
	const int	bshift = 4 + sh, bs = 1 << bshift;		// light: 16 texels at mip 0
	const int	smax = mt->width, tmax = mt->height;
	const int	smax2 = smax << sh, tmax2 = tmax << sh;
	const int	w2 = w << sh, h2 = h << sh;
	const unsigned *up = mt->up32;
	unsigned	*dest = (unsigned *)(cache->data + cache->tcoffset);
	int			rowl[3][64+2];
	int			x, y, c;

	for (y=0 ; y<h2 ; y++)
	{
		int			ly = y >> bshift, fy = y & (bs-1);
		int			ty = (toff << sh) + y;
		const byte	*srow = mt->pixels[0] + (((ty >> sh)) % tmax) * smax;
		const unsigned *urow = up ? up + (ty % tmax2) * smax2 : NULL;
		int			ncols = (w >> 4) + 1;
		int			sx = (soff << sh) % smax2;

		if (ncols > 64+2)
			ncols = 64+2;
		for (c=0 ; c<3 ; c++)
		{
			const int *g0 = bl + c*chanstride + ly*lw, *g1 = bl + c*chanstride + (ly+1)*lw;
			for (x=0 ; x<ncols ; x++)
				rowl[c][x] = g0[x] + (((g1[x] - g0[x]) * (2*fy + 1) + (1 << bshift)) >> (bshift + 1));
		}

		for (x=0 ; x<w2 ; x++)
		{
			int			lx = x >> bshift, fx = x & (bs-1);
			unsigned	p = urow ? urow[sx] : tc_pal[srow[sx >> sh]];
			int			r = (p >> 16) & 0xFF, g = (p >> 8) & 0xFF, b = p & 0xFF;

			if (tc_glcurve)
			{
				// OpenGL's intensity 2, on the upscaled texture too
				r = r * 2 > 255 ? 255 : r * 2;
				g = g * 2 > 255 ? 255 : g * 2;
				b = b * 2 > 255 ? 255 : b * 2;
			}
			if (!tc_wallfb[srow[sx >> sh]])
			{
				int lr = rowl[0][lx] + (((rowl[0][lx+1] - rowl[0][lx]) * (2*fx + 1) + (1 << bshift)) >> (bshift + 1));
				int lg = rowl[1][lx] + (((rowl[1][lx+1] - rowl[1][lx]) * (2*fx + 1) + (1 << bshift)) >> (bshift + 1));
				int lb = rowl[2][lx] + (((rowl[2][lx+1] - rowl[2][lx]) * (2*fx + 1) + (1 << bshift)) >> (bshift + 1));
				r = (r * lr + 128) >> 8;	if (r > 255) r = 255;
				g = (g * lg + 128) >> 8;	if (g > 255) g = 255;
				b = (b * lb + 128) >> 8;	if (b > 255) b = 255;
			}
			dest[y*w2 + x] = (r << 16) | (g << 8) | b;
			if (++sx >= smax2)
				sx = 0;
		}
	}
}

/*
=================
R_TC_FillSurface

Thread-safe: everything comes in through the arguments.  bl holds the
three channels' factors, chanstride ints apart.
=================
*/
void R_TC_FillSurface (surfcache_t *cache, msurface_t *surf, image_t *mt, int mip,
	int w, int h, const int *bl, int chanstride)
{
	byte		*src = mt->pixels[mip];
	int			smax = mt->width >> mip, tmax = mt->height >> mip;
	int			bshift = 4 - mip, bs = 1 << bshift;
	int			lw = (surf->extents[0]>>4)+1;
	int			soff, toff, x, y, c, sx;
	unsigned	*dest = (unsigned *)(cache->data + cache->tcoffset);
	int			rowl[3][64+2];

	soff = ((surf->texturemins[0] >> mip) + (smax << 16)) % smax;
	toff = ((surf->texturemins[1] >> mip) + (tmax << 16)) % tmax;

	if (cache->tcshift)
	{
		R_TC_FillSurfaceUp (cache, mt, w, h, soff, toff, bl, chanstride, lw);
		return;
	}

	for (y=0 ; y<h ; y++)
	{
		int		ly = y >> bshift, fy = y & (bs-1);
		byte	*srow = src + ((toff + y) % tmax) * smax;
		int		ncols = (w >> bshift) + 1;

		if (ncols > 64+2)
			ncols = 64+2;
		// light down this texel row at every lightmap column
		for (c=0 ; c<3 ; c++)
		{
			const int *g0 = bl + c*chanstride + ly*lw, *g1 = bl + c*chanstride + (ly+1)*lw;
			for (x=0 ; x<ncols ; x++)
				rowl[c][x] = g0[x] + (((g1[x] - g0[x]) * (2*fy + 1) + (1 << bshift)) >> (bshift + 1));
		}

		if (tc_fill_row && smax >= 8 && ncols == (w >> bshift) + 1)
		{
			// AVX2 (r_simd.c): the same pixels as the loop below
			tc_fill_row (dest + y*w, srow, smax, soff, w, bshift, rowl[0], rowl[1], rowl[2]);
			continue;
		}

		for (x=0, sx=soff ; x<w ; x++)
		{
			int			lx = x >> bshift, fx = x & (bs-1);
			int			tex = srow[sx];
			unsigned	p = tc_wallpal[tex];
			int			r = p & 0xFF, g = (p >> 8) & 0xFF, b = (p >> 16) & 0xFF;

			if (!tc_wallfb[tex])
			{
				int lr = rowl[0][lx] + (((rowl[0][lx+1] - rowl[0][lx]) * (2*fx + 1) + (1 << bshift)) >> (bshift + 1));
				int lg = rowl[1][lx] + (((rowl[1][lx+1] - rowl[1][lx]) * (2*fx + 1) + (1 << bshift)) >> (bshift + 1));
				int lb = rowl[2][lx] + (((rowl[2][lx+1] - rowl[2][lx]) * (2*fx + 1) + (1 << bshift)) >> (bshift + 1));
				r = (r * lr + 128) >> 8;	if (r > 255) r = 255;
				g = (g * lg + 128) >> 8;	if (g > 255) g = 255;
				b = (b * lb + 128) >> 8;	if (b > 255) b = 255;
			}
			dest[y*w + x] = (r << 16) | (g << 8) | b;
			if (++sx >= smax)
				sx = 0;
		}
	}
}

/*
=================
D_DrawSpans16_TC

D_DrawSpans16 plus a bilinear 32-bit pixel into tc_buffer.
=================
*/
#if defined(__GNUC__)
#define TC_INLINE static inline __attribute__((always_inline))
#elif defined(_MSC_VER)
#define TC_INLINE static __forceinline
#else
#define TC_INLINE static inline
#endif

// sh is a constant in each caller, so the 8-bit-sized path is unchanged
TC_INLINE void D_DrawSpans16_TC_Sh (espan_t *pspan, const spanparams_t *p, int v0, int v1, const int sh)
{
	surfcache_t		*cache = p->cache;
	int				count, spancount;
	unsigned char	*pbase, *pdest;
	unsigned		*pbase32, *pdest32;
	byte			*pindex8;
	fixed16_t		s, t, snext, tnext, sstep, tstep;
	float			sdivz, tdivz, zi, z, du, dv, spancountminus1;
	float			sdivz16stepu, tdivz16stepu, zi16stepu;
	const int		cw = p->cachewidth;
	const int		maxs = p->bbextents, maxt = p->bbextentt;
	// the 32-bit plane may have 1 << sh texels per 8-bit one (r_upscaled)
	const int		cw32 = cw << sh;
	const int		maxx = (((p->bbextents >> 16) + 1) << sh) - 1;
	const int		maxy = (((p->bbextentt >> 16) + 1) << sh) - 1;
	const int		sadj = p->sadjust, tadj = p->tadjust;
	const unsigned	tag = tc_tag << 24;
	byte			*viewbuffer = (byte *)d_viewbuffer;
	const int		screenwidth = r_screenwidth;

	sstep = 0;
	tstep = 0;

	pbase = (unsigned char *)p->cacheblock;
	pbase32 = p->cacheblock32 ? p->cacheblock32 : (unsigned *)(cache->data + cache->tcoffset);

	sdivz16stepu = p->sdivzstepu * 16;
	tdivz16stepu = p->tdivzstepu * 16;
	zi16stepu = p->zistepu * 16;

	do
	{
		int ofs;
		if (pspan->v >= v1)
			continue;
		if (pspan->v < v0)
			break;		// spans are linked bottom row first
		ofs = (screenwidth * pspan->v) + pspan->u;
		pdest = viewbuffer + ofs;
		pdest32 = tc_buffer + ofs;
		pindex8 = tc_index8 + ofs;

		count = pspan->count;

		du = (float)pspan->u;
		dv = (float)pspan->v;

		sdivz = p->sdivzorigin + dv*p->sdivzstepv + du*p->sdivzstepu;
		tdivz = p->tdivzorigin + dv*p->tdivzstepv + du*p->tdivzstepu;
		zi = p->ziorigin + dv*p->zistepv + du*p->zistepu;
		z = (float)0x10000 / zi;

		s = (int)(sdivz * z) + sadj;
		if (s > maxs) s = maxs; else if (s < 0) s = 0;
		t = (int)(tdivz * z) + tadj;
		if (t > maxt) t = maxt; else if (t < 0) t = 0;

		do
		{
			spancount = count >= 16 ? 16 : count;
			count -= spancount;

			if (count)
			{
				sdivz += sdivz16stepu;
				tdivz += tdivz16stepu;
				zi += zi16stepu;
				z = (float)0x10000 / zi;

				snext = (int)(sdivz * z) + sadj;
				if (snext > maxs) snext = maxs; else if (snext < 16) snext = 16;
				tnext = (int)(tdivz * z) + tadj;
				if (tnext > maxt) tnext = maxt; else if (tnext < 16) tnext = 16;

				sstep = (snext - s) >> 4;
				tstep = (tnext - t) >> 4;
			}
			else
			{
				spancountminus1 = (float)(spancount - 1);
				sdivz += p->sdivzstepu * spancountminus1;
				tdivz += p->tdivzstepu * spancountminus1;
				zi += p->zistepu * spancountminus1;
				z = (float)0x10000 / zi;
				snext = (int)(sdivz * z) + sadj;
				if (snext > maxs) snext = maxs; else if (snext < 16) snext = 16;
				tnext = (int)(tdivz * z) + tadj;
				if (tnext > maxt) tnext = maxt; else if (tnext < 16) tnext = 16;

				if (spancount > 1)
				{
					sstep = (snext - s) / (spancount - 1);
					tstep = (tnext - t) / (spancount - 1);
				}
			}

			if (tc_bilerp_run && !sh)	// the SIMD runs read a 1x plane
			{
				// SSE2 / AVX2 (r_simd.c): the same pixels as the loop below
				tc_bilerp_run (pbase, pbase32, cw, maxx, maxy, s, t, sstep, tstep,
					spancount, pdest, pindex8, pdest32, tag);
				pdest += spancount;
				pindex8 += spancount;
				pdest32 += spancount;
				s = snext;
				t = tnext;
				continue;
			}

			do
			{
				int			ss, tt, x0, y0, x1, y1, fx, fy;
				unsigned	c00, c01, c10, c11, rb0, g0, rb1, g1, rb, g;

				*pdest++ = *pindex8++ = pbase[(s >> 16) + (t >> 16) * cw];

				// bilinear: texel centres sit at +0.5
				ss = (s << sh) - 0x8000;	if (ss < 0) ss = 0;
				tt = (t << sh) - 0x8000;	if (tt < 0) tt = 0;
				x0 = ss >> 16;		y0 = tt >> 16;
				fx = (ss >> 8) & 0xFF;
				fy = (tt >> 8) & 0xFF;
				x1 = x0 < maxx ? x0 + 1 : x0;
				y1 = y0 < maxy ? y0 + 1 : y0;

				c00 = pbase32[y0*cw32 + x0];	c01 = pbase32[y0*cw32 + x1];
				c10 = pbase32[y1*cw32 + x0];	c11 = pbase32[y1*cw32 + x1];

				rb0 = (((c00 & 0xFF00FF) * (256 - fx) + (c01 & 0xFF00FF) * fx + 0x800080) >> 8) & 0xFF00FF;
				g0  = (((c00 & 0x00FF00) * (256 - fx) + (c01 & 0x00FF00) * fx + 0x008000) >> 8) & 0x00FF00;
				rb1 = (((c10 & 0xFF00FF) * (256 - fx) + (c11 & 0xFF00FF) * fx + 0x800080) >> 8) & 0xFF00FF;
				g1  = (((c10 & 0x00FF00) * (256 - fx) + (c11 & 0x00FF00) * fx + 0x008000) >> 8) & 0x00FF00;
				rb  = ((rb0 * (256 - fy) + rb1 * fy + 0x800080) >> 8) & 0xFF00FF;
				g   = ((g0  * (256 - fy) + g1  * fy + 0x008000) >> 8) & 0x00FF00;

				*pdest32++ = rb | g | tag;

				s += sstep;
				t += tstep;
			} while (--spancount > 0);

			s = snext;
			t = tnext;

		} while (count > 0);

	} while ((pspan = pspan->pnext) != NULL);
}

void D_DrawSpans16_TC_P (espan_t *pspan, const spanparams_t *p, int v0, int v1)
{
	if (p->tcshift && !p->cacheblock32)
		D_DrawSpans16_TC_Sh (pspan, p, v0, v1, 1);
	else
		D_DrawSpans16_TC_Sh (pspan, p, v0, v1, 0);
}

/*
=================
R_TC_BeginFrame / R_TC_SetupFrame / R_TC_WorldDone / R_TC_EndFrame
=================
*/
void R_TC_BeginFrame (void)
{
	int want = (sw_texfilter->value == 1) && sw_tc_supported;
	int wantup = want && r_upscaled->value;

	// sw_lightcurve or gl_modulate changed: new wall tables, relight every surface
	if (tc_tables_ok && ((sw_lightcurve->value != 0) != tc_glcurve || gl_modulate_sw->value != tc_glmodulate))
	{
		tc_tables_ok = false;
		if (sc_base)
			D_FlushCaches ();
	}

	r_tc_present = false;
	tc2d_x0 = tc2d_y0 = 0;
	tc2d_x1 = tc2d_y1 = 0;

	if (want != r_tc_cachemode || wantup != r_tc_upmode)
	{
		r_tc_cachemode = want;
		r_tc_upmode = wantup;
		if (sc_base)
		{
			D_FlushCaches ();
			free (sc_base);
			sc_base = NULL;
		}
		R_InitCaches ();
		// turned on during a map (the video menu): load this map's
		// upscaled textures now instead of at the next map
		if (wantup)
			R_TC_PreloadUpscaled ();
	}
}

void R_TC_SetupFrame (void)
{
	int size = vid.width * vid.height;

	// underwater the view is drawn into r_warpbuffer and warped onto the
	// screen by D_WarpScreen, which warps the true-colour plane with it; that
	// needs the view to fill the screen (it always does, as the status bar
	// is drawn over the view)
	r_tc_frame = r_tc_cachemode && vid.rowbytes == vid.width
		&& !(r_newrefdef.rdflags & RDF_NOWORLDMODEL)
		&& (!r_dowarp || (r_warpstride == vid.width && r_newrefdef.x == 0 && r_newrefdef.y == 0
			&& r_newrefdef.width == vid.width && r_newrefdef.height == vid.height));
	if (!r_tc_frame)
		return;
	if (!tc_tables_ok)
		R_TC_InitTables ();

	if (size != tc_size)
	{
		free (tc_buffer);
		free (tc_index8);
		tc_buffer = calloc (size, 4);
		tc_index8 = malloc (size);
		tc_size = size;
		tc_tag = 0;
		if (!tc_buffer || !tc_index8)
		{
			tc_size = 0;
			r_tc_frame = false;
			return;
		}
	}

	// tags 1-127 are the 3D view's; tag | 0x80 marks the frame's upscaled
	// 2D pixels (r_upscaled_pics), which the full-screen blend skips
	if (++tc_tag > 127)
	{
		tc_tag = 1;
		memset (tc_buffer, 0, size * 4);
	}
}

/*
=================
R_TC_Begin2D

Before an upscaled pic (r_upscaled_pics) is drawn into the true-colour
plane: a frame with no true-colour view gets the plane set up for it.
False when there is no true colour (8-bit look, or no plane).
=================
*/
qboolean R_TC_Begin2D (void)
{
	int size = vid.width * vid.height;

	if (!r_tc_cachemode || vid.rowbytes != vid.width)
		return false;
	if (r_tc_present)
		return true;
	if (!tc_tables_ok)
		R_TC_InitTables ();
	if (size != tc_size)
	{
		free (tc_buffer);
		free (tc_index8);
		tc_buffer = calloc (size, 4);
		tc_index8 = malloc (size);
		tc_size = size;
		tc_tag = 0;
		if (!tc_buffer || !tc_index8)
		{
			tc_size = 0;
			return false;
		}
	}
	if (++tc_tag > 127)
	{
		tc_tag = 1;
		memset (tc_buffer, 0, size * 4);
	}
	r_tc_present = true;
	return true;
}

void R_TC_WorldDone (void)
{
	if (!r_tc_frame)
		return;
	r_tc_present = true;
}

/*
** R_TC_ViewDone: the 3D view is finished.  Any view pixel still 8-bit
** (stippled translucency and the like) takes its palette colour into the
** true-colour plane, so the full-screen blend reaches the whole view and
** nothing else: the HUD and menus drawn after this stay unblended, as in GL.
*/
static void TC_ViewDoneBand (int band, void *arg)
{
	int			nb = r_numthreads * 2;
	int			y0 = r_refdef.vrect.y + r_refdef.vrect.height * band / nb;
	int			y1 = r_refdef.vrect.y + r_refdef.vrect.height * (band + 1) / nb;
	int			x0 = r_refdef.vrect.x, x1 = r_refdef.vrect.x + r_refdef.vrect.width;
	unsigned	tag = tc_tag;
	int			x, y;

	for (y=y0 ; y<y1 ; y++)
	{
		const byte	*s8 = (byte *)d_viewbuffer + y * vid.width;	// the warp buffer underwater
		byte		*i8 = tc_index8 + y * vid.width;
		unsigned	*tc = tc_buffer + y * vid.width;
		for (x=x0 ; x<x1 ; x++)
			if ((tc[x] >> 24) != tag || s8[x] != i8[x])
			{
				tc[x] = tc_pal[s8[x]] | (tag << 24);
				i8[x] = s8[x];
			}
	}
}

void R_TC_ViewDone (void)
{
	// only needed while a blend is on screen: otherwise the presenter's
	// palette is the plain one and 8-bit view pixels already look right
	if (!r_tc_present || r_newrefdef.blend[3] <= 0)
		return;
	R_RunJobs (TC_ViewDoneBand, r_numthreads * 2, NULL);
}

/*
=================
R_ComposeFrame32

Turn the finished 8-bit frame into 32 bits.  Returns false when there is
no true-colour world this frame and the caller should convert as usual.
pal32 is the presenter's (gamma-corrected) 0x00RRGGBB palette.
=================
*/
typedef struct
{
	unsigned		*dst;
	int				dstpitch;
	const unsigned	*pal32;
	qboolean		tc;
	unsigned		gr[256], gg[256], gb[256];
	unsigned		pal8[256];		// for the 8-bit pixels of a true-colour frame
	unsigned		g2r[256], g2g[256], g2b[256];	// the 2D pixels' (r_upscaled_pics): gamma, no blend
} compose_t;

static void TC_ComposeBand (int band, void *arg)
{
	compose_t		*c = arg;
	int				w = vid.width;
	int				y0 = vid.height * band / (r_numthreads * 2);
	int				y1 = vid.height * (band + 1) / (r_numthreads * 2);
	const unsigned	tag = tc_tag;
	const unsigned	*pal = c->pal32;
	int				x, y;

	for (y=y0 ; y<y1 ; y++)
	{
		const byte	*s8 = vid.buffer + y*vid.rowbytes;
		unsigned	*d = c->dst + y*c->dstpitch;

		if (!c->tc)
		{
			if (tc_pal_row)
			{
				tc_pal_row (d, s8, w, pal);
				continue;
			}
			for (x=0 ; x<w ; x++)
				d[x] = pal[s8[x]];
			continue;
		}
		else
		{
			const byte		*i8 = tc_index8 + y*w;
			const unsigned	*tc = tc_buffer + y*w;

			if (tc_compose_row)	// AVX2 (r_simd.c): the same pixels as the loop below
				tc_compose_row (d, s8, i8, tc, w, tag, c->gr, c->gg, c->gb, c->pal8);

			if (!tc_compose_row)
				for (x=0 ; x<w ; x++)
				{
					unsigned v = tc[x];
					if ((v >> 24) == tag && s8[x] == i8[x])
						d[x] = c->gr[(v >> 16) & 0xFF] | c->gg[(v >> 8) & 0xFF] | c->gb[v & 0xFF];
					else
						d[x] = c->pal8[s8[x]];
				}

			// the upscaled 2D pixels (r_upscaled_pics), drawn after the view:
			// the rows above took them for 8-bit ones
			if (y >= tc2d_y0 && y < tc2d_y1)
			{
				const unsigned tag2 = tag | 0x80;
				for (x=tc2d_x0 ; x<tc2d_x1 ; x++)
				{
					unsigned v = tc[x];
					if ((v >> 24) == tag2 && s8[x] == i8[x])
						d[x] = c->g2r[(v >> 16) & 0xFF] | c->g2g[(v >> 8) & 0xFF] | c->g2b[v & 0xFF];
				}
			}
		}
	}
}

/*
=================
R_ComposeFrame32

Turn the finished 8-bit frame into 32 bits, in parallel, compositing the
true-colour world in when this frame has one.  Returns false only if it
can't (the caller should then convert by itself).  pal32 is the
presenter's gamma-corrected 0x00RRGGBB palette.
=================
*/
qboolean R_ComposeFrame32 (unsigned *dst, int dstpitch, const unsigned *pal32)
{
	compose_t	c;
	int			x;

	if (!vid.buffer || vid.rowbytes < vid.width)
		return false;

	c.dst = dst;
	c.dstpitch = dstpitch;
	c.pal32 = pal32;
	c.tc = r_tc_present && tc_size == vid.width * vid.height && vid.rowbytes == vid.width;

	if (c.tc)
	{
		// 8-bit pixels left are the HUD, console and menus: the unblended
		// palette (the presenter's pal32 carries the blend, R_CalcPalette)
		for (x=0 ; x<256 ; x++)
		{
			const byte *p = (const byte *)&d_8to24table[x];
			c.pal8[x] = (sw_state.gammatable[p[0]] << 16) | (sw_state.gammatable[p[1]] << 8) | sw_state.gammatable[p[2]];
		}
		c.pal8[0] = pal32[0];
		c.pal8[255] = pal32[255];
		if (r_newrefdef.blend[3] <= 0)
			memcpy (c.pal8, pal32, sizeof(c.pal8));

		// the full-screen blend (damage, pickups, quad, underwater) the
		// 8-bit palette carries (R_CalcPalette), applied before gamma, as GL
		// draws it over the view
		float	a = r_newrefdef.blend[3], pre[3];
		int		j;
		if (a < 0) a = 0;
		if (a > 1) a = 1;
		for (j=0 ; j<3 ; j++)
			pre[j] = r_newrefdef.blend[j] * a * 255;
		for (x=0 ; x<256 ; x++)
		{
			int v[3];
			for (j=0 ; j<3 ; j++)
			{
				v[j] = (int)(pre[j] + (1 - a) * x);
				if (v[j] > 255) v[j] = 255;
				v[j] = sw_state.gammatable[v[j]];
			}
			c.gr[x] = v[0] << 16;
			c.gg[x] = v[1] << 8;
			c.gb[x] = v[2];
			c.g2r[x] = sw_state.gammatable[x] << 16;
			c.g2g[x] = sw_state.gammatable[x] << 8;
			c.g2b[x] = sw_state.gammatable[x];
		}
	}

	R_RunJobs (TC_ComposeBand, r_numthreads * 2, &c);
	return true;
}

/*
=================
R_TC_SkinPixels

Unlit 0x00RRGGBB copy of a model skin, made on first use.
=================
*/
/*
** TC_LoadSkyTGA: the 24-bit sky GL uses (env/<name>.tga), if it is there
** and the same size as the .pcx; the .pcx is a posterized copy of it
*/
static unsigned *TC_LoadSkyTGA (image_t *image)
{
	char		name[MAX_QPATH];
	byte		*buf, *p, *end;
	int			len, type, w, h, bpp, x, y, n, origin_top, count, i;
	unsigned	*out, c = 0;

	strncpy (name, image->name, sizeof(name) - 1);
	name[sizeof(name) - 1] = 0;
	len = strlen (name);
	if (len < 4 || Q_stricmp (name + len - 4, ".pcx"))
		return NULL;
	strcpy (name + len - 4, ".tga");
	len = ri.FS_LoadFile (name, (void **)&buf);
	if (!buf)
		return NULL;
	end = buf + len;
	type = buf[2];
	w = buf[12] | (buf[13] << 8);
	h = buf[14] | (buf[15] << 8);
	bpp = buf[16];
	origin_top = buf[17] & 0x20;
	if ((type != 2 && type != 10) || (bpp != 24 && bpp != 32) || w != image->width || h != image->height
		|| len < 18 + buf[0])
	{
		ri.FS_FreeFile (buf);
		return NULL;
	}
	out = malloc (w * h * 4);
	if (!out)
	{
		ri.FS_FreeFile (buf);
		return NULL;
	}
	p = buf + 18 + buf[0];
	bpp >>= 3;
	n = 0;
	count = 0;
	while (n < w * h)
	{
		if (type == 10 && !count)
		{
			if (p >= end) break;
			i = *p++;
			count = (i & 0x7F) + 1;
			if (i & 0x80)
			{
				if (p + bpp > end) break;
				c = 0xFF000000u | (p[2] << 16) | (p[1] << 8) | p[0];
				p += bpp;
				count = -count;		// repeat c
			}
		}
		if (count < 0)
		{
			count++;
		}
		else
		{
			if (p + bpp > end) break;
			c = 0xFF000000u | (p[2] << 16) | (p[1] << 8) | p[0];
			p += bpp;
			if (type == 10)
				count--;
		}
		y = n / w;
		x = n % w;
		out[(origin_top ? y : h - 1 - y) * w + x] = c;
		n++;
	}
	ri.FS_FreeFile (buf);
	if (n < w * h)
	{
		free (out);
		return NULL;
	}
	return out;
}

unsigned *R_TC_SkinPixels (image_t *image)
{
	int i, n;

	if (!tc_tables_ok)
		R_TC_InitTables ();
	// a skin built for the other light curve (intensity 2 or not): rebuild
	if (image->pixels32 && image->type == it_skin && image->pix32gl != tc_glcurve)
	{
		free (image->pixels32);
		image->pixels32 = NULL;
	}
	if (image->pixels32 || !image->pixels[0])
		return image->pixels32;
	image->pix32gl = tc_glcurve;

	if (image->type == it_sky && (image->pixels32 = TC_LoadSkyTGA (image)) != NULL)
		return image->pixels32;

	n = image->width * image->height;
	image->pixels32 = malloc (n * 4);
	if (!image->pixels32)
		return NULL;
	for (i=0 ; i<n ; i++)
	{
		byte idx = image->pixels[0][i];
		// alpha byte: 0 for the transparent index 255 (sprites, keyed pics)
		image->pixels32[i] = tc_pal[idx] | (idx == 255 ? 0 : 0xFF000000u);
	}
	if (image->type == it_skin && tc_glcurve)
		TC_Intensity2 (image->pixels32, n);
	return image->pixels32;
}

/*
R_TC_GLSkin: a skin as gl_image.c GL_Upload32 makes it, for sw_lightcurve 1:
its size rounded to a power of two and then down (gl_round_down 1), so a
264x180 skin is 256x128; GL_ResampleTexture's four-tap point resample; then
intensity 2.  Models then sample it as OpenGL does, at (s + 0.5) / width of
the skin it was made from.
*/
unsigned *R_TC_GLSkin (image_t *image)
{
	const unsigned	*in;
	unsigned		*out, *tmp, p1[4096], p2[4096], frac, fracstep;
	int				w, h, gw, gh, i, j, k;

	if (image->glskin)
		return image->glskin;
	in = R_TC_SkinPixels (image);
	if (!in)
		return NULL;
	w = image->width;
	h = image->height;
	for (gw = 1 ; gw < w ; gw <<= 1)
		;
	if (gw > w)
		gw >>= 1;
	for (gh = 1 ; gh < h ; gh <<= 1)
		;
	if (gh > h)
		gh >>= 1;
	if (gw > 4096 || gh > 4096)
		return NULL;
	out = malloc (gw * gh * 4);
	tmp = malloc (w * h * 4);
	if (!out || !tmp)
	{
		free (out);
		free (tmp);
		return NULL;
	}
	// from the unlit colours: OpenGL scales the light after resampling
	for (i=0 ; i<w*h ; i++)
	{
		byte idx = image->pixels[0][i];
		tmp[i] = tc_pal[idx] | (idx == 255 ? 0 : 0xFF000000u);
	}
	fracstep = w * 0x10000 / gw;
	frac = fracstep >> 2;
	for (i=0 ; i<gw ; i++, frac += fracstep)
		p1[i] = frac >> 16;
	frac = 3 * (fracstep >> 2);
	for (i=0 ; i<gw ; i++, frac += fracstep)
		p2[i] = frac >> 16;
	for (i=0 ; i<gh ; i++)
	{
		const unsigned	*r1 = tmp + w * (int)((i + 0.25) * h / gh);
		const unsigned	*r2 = tmp + w * (int)((i + 0.75) * h / gh);
		for (j=0 ; j<gw ; j++)
		{
			unsigned c = 0;
			for (k=0 ; k<32 ; k+=8)
			{
				unsigned v = ((r1[p1[j]] >> k) & 0xFF) + ((r1[p2[j]] >> k) & 0xFF)
					+ ((r2[p1[j]] >> k) & 0xFF) + ((r2[p2[j]] >> k) & 0xFF);
				c |= (v >> 2) << k;
			}
			out[i*gw + j] = c;
		}
	}
	free (tmp);
	TC_Intensity2 (out, gw * gh);
	image->glskin = out;
	image->glw = gw;
	image->glh = gh;
	return out;
}

void R_TC_Shutdown (void)
{
	free (tc_buffer);
	free (tc_index8);
	tc_buffer = NULL;
	tc_index8 = NULL;
	tc_size = 0;
	tc_tables_ok = false;
}

void D_DrawSpans16_TC (espan_t *pspan, surfcache_t *cache)
{
	spanparams_t p;
	D_SpanParamsFromGlobals (&p);
	p.cache = cache;
	p.tcshift = cache->tcshift;
	D_DrawSpans16_TC_P (pspan, &p, 0, 0x7FFFFFFF);
}
