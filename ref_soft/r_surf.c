/*
Copyright (C) 1997-2001 Id Software, Inc.

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  

See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software
Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.

*/
// r_surf.c: surface-related refresh code

#include "r_local.h"

drawsurf_t	r_drawsurf;

int				lightleft, sourcesstep, blocksize, sourcetstep;
int				lightdelta, lightdeltastep;
int				lightright, lightleftstep, lightrightstep, blockdivshift;
unsigned		blockdivmask;
void			*prowdestbase;
unsigned char	*pbasesource;
int				surfrowbytes;	// used by ASM files
unsigned		*r_lightptr;
int				r_stepback;
int				r_lightwidth;
int				r_numhblocks, r_numvblocks;
unsigned char	*r_source, *r_sourcemax;

void R_DrawSurfaceBlock8_mip0 (void);
void R_DrawSurfaceBlock8_mip1 (void);
void R_DrawSurfaceBlock8_mip2 (void);
void R_DrawSurfaceBlock8_mip3 (void);

static void	(*surfmiptable[4])(void) = {
	R_DrawSurfaceBlock8_mip0,
	R_DrawSurfaceBlock8_mip1,
	R_DrawSurfaceBlock8_mip2,
	R_DrawSurfaceBlock8_mip3
};

void R_BuildLightMap (void);
extern	unsigned		blocklights[1024];	// allow some very large lightmaps

float           surfscale;
qboolean        r_cache_thrash;         // set if surface cache is thrashing

int         sc_size;
surfcache_t	*sc_rover, *sc_base;

/*
===============
R_TextureAnimation

Returns the proper texture for a given time and base texture
===============
*/
image_t *R_TextureAnimation (mtexinfo_t *tex)
{
	int		c;

	if (!tex->next)
		return tex->image;

	c = currententity->frame % tex->numframes;
	while (c)
	{
		tex = tex->next;
		c--;
	}

	return tex->image;
}


/*
===============
R_DrawSurface
===============
*/
void R_DrawSurface (void)
{
	unsigned char	*basetptr;
	int				smax, tmax, twidth;
	int				u;
	int				soffset, basetoffset, texwidth;
	int				horzblockstep;
	unsigned char	*pcolumndest;
	void			(*pblockdrawer)(void);
	image_t			*mt;

	surfrowbytes = r_drawsurf.rowbytes;

	mt = r_drawsurf.image;
	
	r_source = mt->pixels[r_drawsurf.surfmip];
	
// the fractional light values should range from 0 to (VID_GRADES - 1) << 16
// from a source range of 0 - 255
	
	texwidth = mt->width >> r_drawsurf.surfmip;

	blocksize = 16 >> r_drawsurf.surfmip;
	blockdivshift = 4 - r_drawsurf.surfmip;
	blockdivmask = (1 << blockdivshift) - 1;
	
	r_lightwidth = (r_drawsurf.surf->extents[0]>>4)+1;

	r_numhblocks = r_drawsurf.surfwidth >> blockdivshift;
	r_numvblocks = r_drawsurf.surfheight >> blockdivshift;

//==============================

	pblockdrawer = surfmiptable[r_drawsurf.surfmip];
// TODO: only needs to be set when there is a display settings change
	horzblockstep = blocksize;

	smax = mt->width >> r_drawsurf.surfmip;
	twidth = texwidth;
	tmax = mt->height >> r_drawsurf.surfmip;
	sourcetstep = texwidth;
	r_stepback = tmax * twidth;

	r_sourcemax = r_source + (tmax * smax);

	soffset = r_drawsurf.surf->texturemins[0];
	basetoffset = r_drawsurf.surf->texturemins[1];

// << 16 components are to guarantee positive values for %
	soffset = ((soffset >> r_drawsurf.surfmip) + (smax << 16)) % smax;
	basetptr = &r_source[((((basetoffset >> r_drawsurf.surfmip) 
		+ (tmax << 16)) % tmax) * twidth)];

	pcolumndest = r_drawsurf.surfdat;

	for (u=0 ; u<r_numhblocks; u++)
	{
		r_lightptr = blocklights + u;

		prowdestbase = pcolumndest;

		pbasesource = basetptr + soffset;

		(*pblockdrawer)();

		soffset = soffset + blocksize;
		if (soffset >= smax)
			soffset = 0;

		pcolumndest += horzblockstep;
	}
}


//=============================================================================

#if	!id386

/*
================
R_DrawSurfaceBlock8_mip0..3

Light and texture a 16/8/4/2 texel block column of a surface cache entry.
Same arithmetic as id's version, but generated from one macro and run on
locals: the original stepped the lightleft/lightright globals and re-read
vid.colormap for every texel, because every byte store may alias them.
================
*/
#define SURFBLOCK_FUNC(name, shift)											\
void name (void)															\
{																			\
	int				v, i, b, lightstep, light;								\
	int				lleft, lright, lleftstep, lrightstep;					\
	unsigned char	*psource = pbasesource;									\
	unsigned char	*prowdest = (unsigned char *)prowdestbase;				\
	const unsigned char *colormap = (const unsigned char *)vid.colormap;	\
	unsigned		*lightptr = r_lightptr;									\
	const int		lightwidth = r_lightwidth;								\
	const int		srcstep = sourcetstep;									\
	const int		dststep = surfrowbytes;									\
	const int		numvblocks = r_numvblocks;								\
	unsigned char	*sourcemax = r_sourcemax;								\
	const int		stepback = r_stepback;									\
																			\
	for (v=0 ; v<numvblocks ; v++)											\
	{																		\
		lleft = lightptr[0];												\
		lright = lightptr[1];												\
		lightptr += lightwidth;												\
		lleftstep = (lightptr[0] - lleft) >> shift;							\
		lrightstep = (lightptr[1] - lright) >> shift;						\
																			\
		for (i=0 ; i<(1<<shift) ; i++)										\
		{																	\
			lightstep = (lleft - lright) >> shift;							\
			light = lright;													\
																			\
			for (b=(1<<shift)-1; b>=0; b--)									\
			{																\
				prowdest[b] = colormap[(light & 0xFF00) + psource[b]];		\
				light += lightstep;											\
			}																\
																			\
			psource += srcstep;												\
			lright += lrightstep;											\
			lleft += lleftstep;												\
			prowdest += dststep;											\
		}																	\
																			\
		if (psource >= sourcemax)											\
			psource -= stepback;											\
	}																		\
																			\
	r_lightptr = lightptr;													\
}

SURFBLOCK_FUNC(R_DrawSurfaceBlock8_mip0, 4)
SURFBLOCK_FUNC(R_DrawSurfaceBlock8_mip1, 3)
SURFBLOCK_FUNC(R_DrawSurfaceBlock8_mip2, 2)
SURFBLOCK_FUNC(R_DrawSurfaceBlock8_mip3, 1)

#endif


//============================================================================


/*
================
R_InitCaches

================
*/
void R_InitCaches (void)
{
	int		size;
	int		pix;

	// calculate size to allocate
	if (sw_surfcacheoverride->value)
	{
		size = sw_surfcacheoverride->value;
	}
	else
	{
		size = SURFCACHE_SIZE_AT_320X240;

		// The 1997 sizing (3 bytes per pixel above 320x200) was chosen for
		// 8-16 MB machines and thrashes at widescreen / HD resolutions:
		// every eviction means re-lighting and re-texturing a surface in
		// R_DrawSurface.  Budget 12 bytes per pixel instead (about 25 MB at
		// 1920x1080), which is nothing for a modern machine.
		pix = vid.width*vid.height;
		if (pix > 64000)
			size += (pix-64000)*(r_tc_upmode ? 80 : r_tc_cachemode ? 40 : 12);	// 32-bit planes are 4x bigger, 2x ones 16x
	}		

	// round up to page size
	size = (size + 8191) & ~8191;

	ri.Con_Printf (PRINT_ALL,"%ik surface cache\n", size/1024);

	sc_size = size;
	sc_base = (surfcache_t *)malloc(size);
	sc_rover = sc_base;
	
	sc_base->next = NULL;
	sc_base->owner = NULL;
	sc_base->size = sc_size;
	sc_base->batch = 0;
}


/*
==================
D_FlushCaches
==================
*/
void D_FlushCaches (void)
{
	surfcache_t     *c;
	
	if (!sc_base)
		return;

	for (c = sc_base ; c ; c = c->next)
	{
		if (c->owner)
			*c->owner = NULL;
	}
	
	sc_rover = sc_base;
	sc_base->next = NULL;
	sc_base->owner = NULL;
	sc_base->size = sc_size;
	sc_base->batch = 0;
}

/*
=================
D_SCAlloc
=================
*/
surfcache_t     *D_SCAlloc (int width, int size)
{
	surfcache_t             *new;
	qboolean                wrapped_this_time;

	if ((width < 0) || (width > 256))
		ri.Sys_Error (ERR_FATAL,"D_SCAlloc: bad cache width %d\n", width);

	// 8 bits plus a 32-bit plane: 5 bytes a texel, 17 with a 2x plane (r_upscaled)
	if ((size <= 0) || (size > 0x10000*(r_tc_upmode ? 17 : 5)+4))
		ri.Sys_Error (ERR_FATAL,"D_SCAlloc: bad cache size %d\n", size);
	
	size = (int)(offsetof(surfcache_t, data) + size);
	size = (size + 3) & ~3;
	if (size > sc_size)
		ri.Sys_Error (ERR_FATAL,"D_SCAlloc: %i > cache size of %i",size, sc_size);

// if there is not size bytes after the rover, reset to the start
	wrapped_this_time = false;

	if ( !sc_rover || (byte *)sc_rover - (byte *)sc_base > sc_size - size)
	{
		if (sc_rover)
		{
			wrapped_this_time = true;
		}
		sc_rover = sc_base;
	}
		
// blocks about to be reused may still be needed by queued span jobs
	if (sc_rover->batch == sc_batch && sc_rover->owner)
		D_FlushSolidJobs ();
	else
	{
		surfcache_t *b = sc_rover->next;
		int got = sc_rover->size;
		while (b && got < size)
		{
			if (b->batch == sc_batch && b->owner)
			{
				D_FlushSolidJobs ();
				break;
			}
			got += b->size;
			b = b->next;
		}
	}

// colect and free surfcache_t blocks until the rover block is large enough
	new = sc_rover;
	if (sc_rover->owner)
		*sc_rover->owner = NULL;
	
	while (new->size < size)
	{
	// free another
		sc_rover = sc_rover->next;
		if (!sc_rover)
			ri.Sys_Error (ERR_FATAL,"D_SCAlloc: hit the end of memory");
		if (sc_rover->owner)
			*sc_rover->owner = NULL;
			
		new->size += sc_rover->size;
		new->next = sc_rover->next;
	}

// create a fragment out of any leftovers
	if (new->size - size > 256)
	{
		sc_rover = (surfcache_t *)( (byte *)new + size);
		sc_rover->size = new->size - size;
		sc_rover->next = new->next;
		sc_rover->width = 0;
		sc_rover->owner = NULL;
		sc_rover->batch = 0;
		new->next = sc_rover;
		new->size = size;
	}
	else
		sc_rover = new->next;
	
	new->width = width;
// DEBUG
	if (width > 0)
		new->height = (size - sizeof(*new) + sizeof(new->data)) / width;

	new->owner = NULL;              // should be set properly after return

	if (d_roverwrapped)
	{
		if (wrapped_this_time || (sc_rover >= d_initial_rover))
			r_cache_thrash = true;
	}
	else if (wrapped_this_time)
	{       
		d_roverwrapped = true;
	}

	return new;
}


/*
=================
D_SCDump
=================
*/
void D_SCDump (void)
{
	surfcache_t             *test;

	for (test = sc_base ; test ; test = test->next)
	{
		if (test == sc_rover)
			ri.Con_Printf (PRINT_ALL,"ROVER:\n");
		ri.Con_Printf (PRINT_ALL,"%p : %i bytes     %i width\n",test, test->size, test->width);
	}
}

//=============================================================================

// if the num is not a power of 2, assume it will not repeat

int     MaskForNum (int num)
{
	if (num==128)
		return 127;
	if (num==64)
		return 63;
	if (num==32)
		return 31;
	if (num==16)
		return 15;
	return 255;
}

int D_log2 (int num)
{
	int     c;
	
	c = 0;
	
	while (num>>=1)
		c++;
	return c;
}

//=============================================================================

/*
================
D_CacheSurface
================
*/
void R_QueueCacheJob (surfcache_t *cache);

surfcache_t *D_CacheSurface (msurface_t *surface, int miplevel)
{
	surfcache_t     *cache;

//
// if the surface is animating or flashing, flush the cache
//
	r_drawsurf.image = R_TextureAnimation (surface->texinfo);
	r_drawsurf.lightadj[0] = r_newrefdef.lightstyles[surface->styles[0]].white*128;
	r_drawsurf.lightadj[1] = r_newrefdef.lightstyles[surface->styles[1]].white*128;
	r_drawsurf.lightadj[2] = r_newrefdef.lightstyles[surface->styles[2]].white*128;
	r_drawsurf.lightadj[3] = r_newrefdef.lightstyles[surface->styles[3]].white*128;
	
//
// see if the cache holds apropriate data
//
	cache = surface->cachespots[miplevel];

	if (cache && !cache->dlight && surface->dlightframe != r_framecount
			&& cache->image == r_drawsurf.image
			&& cache->lightadj[0] == r_drawsurf.lightadj[0]
			&& cache->lightadj[1] == r_drawsurf.lightadj[1]
			&& cache->lightadj[2] == r_drawsurf.lightadj[2]
			&& cache->lightadj[3] == r_drawsurf.lightadj[3] )
		return cache;

//
// determine shape of surface
//
	surfscale = 1.0 / (1<<miplevel);
	r_drawsurf.surfmip = miplevel;
	r_drawsurf.surfwidth = surface->extents[0] >> miplevel;
	r_drawsurf.rowbytes = r_drawsurf.surfwidth;
	r_drawsurf.surfheight = surface->extents[1] >> miplevel;
	
//
// allocate memory if needed
//
	if (!cache)     // if a texture just animated, don't reallocate it
	{
		int pix = r_drawsurf.surfwidth * r_drawsurf.surfheight;
		int tco = r_tc_cachemode ? ((pix + 3) & ~3) : 0;
		int tcshift = 0;

		/*
		r_upscaled: the nearest mip of an opaque surface gets a 32-bit plane
		at twice the resolution, from the AI-upscaled texture, unless that
		plane would pass TC_UP_MAXBYTES; farther mips and anything drawn by
		the polygon path (translucent, warped) stay as they are.
		*/
		if (tco && miplevel == 0 && r_tc_upmode
			&& !(surface->texinfo->flags & (SURF_TRANS33|SURF_TRANS66|SURF_WARP|SURF_SKY))
			&& pix * 4 * 4 <= TC_UP_MAXBYTES
			&& R_TC_UpscaledPixels (r_drawsurf.image))
			tcshift = 1;

		cache = D_SCAlloc (r_drawsurf.surfwidth, tco ? tco + (pix*4 << (2*tcshift)) : pix);
		cache->tcoffset = tco;
		cache->tcshift = tcshift;
		cache->height = r_drawsurf.surfheight;	// D_SCAlloc derives it from the size, which includes the 32-bit plane
		surface->cachespots[miplevel] = cache;
		cache->owner = &surface->cachespots[miplevel];
		cache->mipscale = surfscale;
	}
	
	if (cache->batch == sc_batch)
		D_FlushSolidJobs ();	// a queued job still reads this block

	// an animated texture reuses its 2x block: load the new frame's copy now
	// (main thread); a frame without one is filled from its 8-bit texels
	if (cache->tcshift)
		R_TC_UpscaledPixels (r_drawsurf.image);

	if (surface->dlightframe == r_framecount)
		cache->dlight = 1;
	else
		cache->dlight = 0;

	r_drawsurf.surfdat = (pixel_t *)cache->data;
	
	cache->image = r_drawsurf.image;
	cache->lightadj[0] = r_drawsurf.lightadj[0];
	cache->lightadj[1] = r_drawsurf.lightadj[1];
	cache->lightadj[2] = r_drawsurf.lightadj[2];
	cache->lightadj[3] = r_drawsurf.lightadj[3];

//
// draw and light the surface texture
//
	r_drawsurf.surf = surface;

	c_surf++;

	// calculate the lightings
	R_BuildLightMap ();

	if (r_numthreads > 1)
	{
		// lighting is done here, serially (it reads shared state); the
		// texel work is queued and done in parallel by D_FlushCacheJobs
		R_QueueCacheJob (cache);
		return cache;
	}

	// rasterize the surface into the cache
	R_DrawSurface ();

	if (cache->tcoffset)
		R_TC_DrawSurface (cache);

	return cache;
}

/*
================
Parallel surface cache filling
================
*/
typedef struct
{
	surfcache_t	*cache;
	msurface_t	*surf;
	image_t		*image;
	int			mip, w, h;
	int			size;			// lightmap samples
	int			light8;			// arena offsets
	int			lighttc;		// -1 = no 32-bit plane
} cachejob_t;

static cachejob_t	*cachejobs;
static int			num_cachejobs, max_cachejobs;
static int			*cj_arena;
static int			cj_used, cj_size;

static int CJ_Alloc (int n)
{
	int ofs = cj_used;
	if (cj_used + n > cj_size)
	{
		cj_size = (cj_used + n) * 2;
		cj_arena = realloc (cj_arena, cj_size * sizeof(int));
	}
	cj_used += n;
	return ofs;
}

void R_QueueCacheJob (surfcache_t *cache)
{
	cachejob_t	*j;
	msurface_t	*surf = r_drawsurf.surf;
	int			size = ((surf->extents[0]>>4)+1) * ((surf->extents[1]>>4)+1);

	if (size > 1024)
		size = 1024;

	if (num_cachejobs == max_cachejobs)
	{
		max_cachejobs = max_cachejobs ? max_cachejobs * 2 : 512;
		cachejobs = realloc (cachejobs, max_cachejobs * sizeof(*cachejobs));
	}
	j = &cachejobs[num_cachejobs++];
	j->cache = cache;
	j->surf = surf;
	j->image = r_drawsurf.image;
	j->mip = r_drawsurf.surfmip;
	j->w = r_drawsurf.surfwidth;
	j->h = r_drawsurf.surfheight;
	j->size = size;
	j->light8 = CJ_Alloc (size);
	memcpy (cj_arena + j->light8, blocklights, size * sizeof(int));
	if (cache->tcoffset)
	{
		const int *bl = R_TC_LightFactors ();
		int c;
		j->lighttc = CJ_Alloc (size * 3);
		for (c=0 ; c<3 ; c++)
			memcpy (cj_arena + j->lighttc + c*size, bl + c*1024, size * sizeof(int));
	}
	else
		j->lighttc = -1;

	cache->batch = sc_batch;
}

/*
================
R_FillSurface8

R_DrawSurface + R_DrawSurfaceBlock8_mipN with all state in locals.
================
*/
static void R_FillSurface8 (const cachejob_t *j)
{
	image_t			*mt = j->image;
	int				mip = j->mip;
	byte			*src = mt->pixels[mip];
	int				texwidth = mt->width >> mip;
	int				tmax = mt->height >> mip;
	int				bshift = 4 - mip, bs = 1 << bshift;
	int				lightwidth = (j->surf->extents[0]>>4)+1;
	int				nh = j->w >> bshift, nv = j->h >> bshift;
	int				rowbytes = j->w;
	int				soffset, u, v, i, b;
	byte			*basetptr, *sourcemax;
	int				stepback = tmax * texwidth;
	const byte		*colormap = (const byte *)vid.colormap;
	const unsigned	*lights = (const unsigned *)(cj_arena + j->light8);

	sourcemax = src + tmax * texwidth;
	soffset = ((j->surf->texturemins[0] >> mip) + (texwidth << 16)) % texwidth;
	basetptr = &src[(((j->surf->texturemins[1] >> mip) + (tmax << 16)) % tmax) * texwidth];

	for (u=0 ; u<nh ; u++)
	{
		const unsigned	*lightptr = lights + u;
		byte			*prowdest = j->cache->data + u * bs;
		byte			*psource = basetptr + soffset;

		for (v=0 ; v<nv ; v++)
		{
			int lleft = lightptr[0];
			int lright = lightptr[1];
			int lleftstep, lrightstep;

			lightptr += lightwidth;
			lleftstep = ((int)lightptr[0] - lleft) >> bshift;
			lrightstep = ((int)lightptr[1] - lright) >> bshift;

			for (i=0 ; i<bs ; i++)
			{
				int lightstep = (lleft - lright) >> bshift;
				int light = lright;

				for (b=bs-1 ; b>=0 ; b--)
				{
					prowdest[b] = colormap[(light & 0xFF00) + psource[b]];
					light += lightstep;
				}
				psource += texwidth;
				lright += lrightstep;
				lleft += lleftstep;
				prowdest += rowbytes;
			}

			if (psource >= sourcemax)
				psource -= stepback;
		}

		soffset += bs;
		if (soffset >= texwidth)
			soffset = 0;
	}
}

static void R_CacheJob (int n, void *arg)
{
	const cachejob_t *j = &cachejobs[n];

	R_FillSurface8 (j);
	if (j->lighttc >= 0)
		R_TC_FillSurface (j->cache, j->surf, j->image, j->mip, j->w, j->h,
			cj_arena + j->lighttc, j->size);
}

void D_FlushCacheJobs (void)
{
	if (!num_cachejobs)
		return;
	R_RunJobs (R_CacheJob, num_cachejobs, NULL);
	num_cachejobs = 0;
	cj_used = 0;
}


