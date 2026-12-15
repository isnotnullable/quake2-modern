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
// d_scan.c
//
// Portable C scan-level rasterization code, all pixel depths.

#include "r_local.h"

unsigned char	*r_turb_pbase, *r_turb_pdest;
fixed16_t		r_turb_s, r_turb_t, r_turb_sstep, r_turb_tstep;
int				*r_turb_turb;
int				r_turb_spancount;

void D_DrawTurbulent8Span (void);


/*
=============
D_WarpScreen

this performs a slight compression of the screen at the same time as
the sine warp, to keep the edges from wrapping
=============
*/
void D_WarpScreen (void)
{
	int		w, h;
	int		u,v, u2, v2;
	byte	*dest;
	int		*turb;
	int		*col;
	byte	**row;
	int		w4;

	// The original used fixed 320x240 tables (and a 320x240 warp buffer),
	// which overflowed above 1280/1600 pixels and blurred the underwater
	// view at any higher resolution.  The tables are now built per
	// resolution, with the wave period and amplitude scaled to the view
	// height so it looks the same as it did at 320x240.
	static int		cached_width, cached_height, cached_vw, cached_vh;
	static byte		*cached_buffer;
	static byte		**rowptr;
	static int		*column;
	static int		*warpsin;
	static int		amp, period;

	w = r_newrefdef.width;
	h = r_newrefdef.height;
	if (w != cached_width || h != cached_height || cached_buffer != r_warpbuffer
		|| cached_vw != r_refdef.vrect.width || cached_vh != r_refdef.vrect.height)
	{
		float	scale;
		int		i, n;

		cached_width = w;
		cached_height = h;
		cached_vw = r_refdef.vrect.width;
		cached_vh = r_refdef.vrect.height;
		cached_buffer = r_warpbuffer;

		scale = h / 240.0f;
		if (scale < 1)
			scale = 1;
		amp = (int)(AMP2 * scale + 0.5f);
		period = (int)(CYCLE * scale + 0.5f);

		free (rowptr);
		free (column);
		free (warpsin);
		rowptr = malloc ((h + amp*2) * sizeof(*rowptr));
		column = malloc ((w + amp*2) * sizeof(*column));
		n = period + (w > h ? w : h) + 4;
		warpsin = malloc (n * sizeof(*warpsin));

		for (i=0 ; i<n ; i++)
			warpsin[i] = (int)(amp + sin(i*3.14159*2/period)*amp + 0.5);

		for (v=0 ; v<h+amp*2 ; v++)
		{
			v2 = (int)((float)v/(h + amp * 2) * r_refdef.vrect.height);
			rowptr[v] = r_warpbuffer + (r_warpstride * v2);
		}

		for (u=0 ; u<w+amp*2 ; u++)
		{
			u2 = (int)((float)u/(w + amp * 2) * r_refdef.vrect.width);
			column[u] = u2;
		}
	}

	turb = warpsin + ((int)(r_newrefdef.time*SPEED*(period/(float)CYCLE)) % period);
	dest = vid.buffer + r_newrefdef.y * vid.rowbytes + r_newrefdef.x;
	w4 = w & ~3;

	for (v=0 ; v<h ; v++, dest += vid.rowbytes)
	{
		col = &column[turb[v]];
		row = &rowptr[v];
		for (u=0 ; u<w4 ; u+=4)
		{
			dest[u+0] = row[turb[u+0]][col[u+0]];
			dest[u+1] = row[turb[u+1]][col[u+1]];
			dest[u+2] = row[turb[u+2]][col[u+2]];
			dest[u+3] = row[turb[u+3]][col[u+3]];
		}
		for ( ; u<w ; u++)
			dest[u] = row[turb[u]][col[u]];
	}

	// true colour: the plane was drawn in warp-buffer layout; warp it the
	// same way into screen layout (through a copy, as both share tc_buffer)
	if (r_tc_present)
	{
		static unsigned	*tc_src;
		static byte		*i8_src;
		static int		src_size;
		int				size = vid.width * vid.height;

		if (size != src_size)
		{
			free (tc_src);
			free (i8_src);
			tc_src = malloc (size * 4);
			i8_src = malloc (size);
			src_size = (tc_src && i8_src) ? size : 0;
		}
		if (src_size)
		{
			memcpy (tc_src, tc_buffer, size * 4);
			memcpy (i8_src, tc_index8, size);
			for (v=0 ; v<h ; v++)
			{
				int			dofs = (r_newrefdef.y + v) * vid.width + r_newrefdef.x;
				unsigned	*d32 = tc_buffer + dofs;
				byte		*d8 = tc_index8 + dofs;

				col = &column[turb[v]];
				row = &rowptr[v];
				for (u=0 ; u<w ; u++)
				{
					int sofs = (int)(row[turb[u]] - r_warpbuffer) + col[u];
					d32[u] = tc_src[sofs];
					d8[u] = i8_src[sofs];
				}
			}
		}
	}
}


#if	!id386

/*
=============
D_DrawTurbulent8Span
=============
*/
void D_DrawTurbulent8Span (void)
{
	// work on locals: the original stepped the r_turb_* globals in the
	// inner loop, and because every byte store may alias a global the
	// compiler had to reload and store them all for each pixel
	int				sturb, tturb;
	fixed16_t		s = r_turb_s, t = r_turb_t;
	const fixed16_t	sstep = r_turb_sstep, tstep = r_turb_tstep;
	const int		*turb = r_turb_turb;
	const unsigned char	*pbase = r_turb_pbase;
	unsigned char	*pdest = r_turb_pdest;
	int				count = r_turb_spancount;
	const unsigned	*pbase32 = r_turb_pbase32;

	if (pbase32 && r_turb_reflect)
	{
		// true colour, with the water's reflection blended in (r_mirror.c)
		reflspan_t	rs;

		R_Reflect_SpanBegin (&rs, pdest - (unsigned char *)d_viewbuffer, 1.0f);
		do
		{
			int ss = s + turb[(t>>16)&(CYCLE-1)];
			int tt = t + turb[(s>>16)&(CYCLE-1)];
			int ofs = pdest - (unsigned char *)d_viewbuffer;
			byte idx = pbase[(((tt>>16)&63)<<6) + ((ss>>16)&63)];
			*pdest++ = idx;
			TC_PUT (ofs, R_Reflect_Mix (&rs, TC_SampleWrap64 (pbase32, ss, tt)), idx);
			s += sstep;
			t += tstep;
		} while (--count > 0);
	}
	else if (pbase32)
	{
		// true colour: bilinear on the warped coordinates
		do
		{
			int ss = s + turb[(t>>16)&(CYCLE-1)];
			int tt = t + turb[(s>>16)&(CYCLE-1)];
			int ofs = pdest - (unsigned char *)d_viewbuffer;
			byte idx = pbase[(((tt>>16)&63)<<6) + ((ss>>16)&63)];
			*pdest++ = idx;
			TC_PUT (ofs, TC_SampleWrap64 (pbase32, ss, tt), idx);
			s += sstep;
			t += tstep;
		} while (--count > 0);
	}
	else
	do
	{
		sturb = ((s + turb[(t>>16)&(CYCLE-1)])>>16)&63;
		tturb = ((t + turb[(s>>16)&(CYCLE-1)])>>16)&63;
		*pdest++ = pbase[(tturb<<6) + sturb];
		s += sstep;
		t += tstep;
	} while (--count > 0);

	r_turb_s = s;
	r_turb_t = t;
	r_turb_pdest = pdest;
	r_turb_spancount = 0;
}

#endif	// !id386


/*
=============
Turbulent8
=============
*/
void Turbulent8 (espan_t *pspan)
{
	int				count;
	fixed16_t		snext, tnext;
	float			sdivz, tdivz, zi, z, du, dv, spancountminus1;
	float			sdivz16stepu, tdivz16stepu, zi16stepu;
	
	r_turb_turb = sintable + ((int)(r_newrefdef.time*SPEED)&(CYCLE-1));

	r_turb_sstep = 0;	// keep compiler happy
	r_turb_tstep = 0;	// ditto

	r_turb_pbase = (unsigned char *)cacheblock;

	sdivz16stepu = d_sdivzstepu * 16;
	tdivz16stepu = d_tdivzstepu * 16;
	zi16stepu = d_zistepu * 16;

	do
	{
		r_turb_pdest = (unsigned char *)((byte *)d_viewbuffer +
				(r_screenwidth * pspan->v) + pspan->u);

		count = pspan->count;

	// calculate the initial s/z, t/z, 1/z, s, and t and clamp
		du = (float)pspan->u;
		dv = (float)pspan->v;

		sdivz = d_sdivzorigin + dv*d_sdivzstepv + du*d_sdivzstepu;
		tdivz = d_tdivzorigin + dv*d_tdivzstepv + du*d_tdivzstepu;
		zi = d_ziorigin + dv*d_zistepv + du*d_zistepu;
		z = (float)0x10000 / zi;	// prescale to 16.16 fixed-point

		r_turb_s = (int)(sdivz * z) + sadjust;
		if (r_turb_s > bbextents)
			r_turb_s = bbextents;
		else if (r_turb_s < 0)
			r_turb_s = 0;

		r_turb_t = (int)(tdivz * z) + tadjust;
		if (r_turb_t > bbextentt)
			r_turb_t = bbextentt;
		else if (r_turb_t < 0)
			r_turb_t = 0;

		do
		{
		// calculate s and t at the far end of the span
			if (count >= 16)
				r_turb_spancount = 16;
			else
				r_turb_spancount = count;

			count -= r_turb_spancount;

			if (count)
			{
			// calculate s/z, t/z, zi->fixed s and t at far end of span,
			// calculate s and t steps across span by shifting
				sdivz += sdivz16stepu;
				tdivz += tdivz16stepu;
				zi += zi16stepu;
				z = (float)0x10000 / zi;	// prescale to 16.16 fixed-point

				snext = (int)(sdivz * z) + sadjust;
				if (snext > bbextents)
					snext = bbextents;
				else if (snext < 16)
					snext = 16;	// prevent round-off error on <0 steps from
								//  from causing overstepping & running off the
								//  edge of the texture

				tnext = (int)(tdivz * z) + tadjust;
				if (tnext > bbextentt)
					tnext = bbextentt;
				else if (tnext < 16)
					tnext = 16;	// guard against round-off error on <0 steps

				r_turb_sstep = (snext - r_turb_s) >> 4;
				r_turb_tstep = (tnext - r_turb_t) >> 4;
			}
			else
			{
			// calculate s/z, t/z, zi->fixed s and t at last pixel in span (so
			// can't step off polygon), clamp, calculate s and t steps across
			// span by division, biasing steps low so we don't run off the
			// texture
				spancountminus1 = (float)(r_turb_spancount - 1);
				sdivz += d_sdivzstepu * spancountminus1;
				tdivz += d_tdivzstepu * spancountminus1;
				zi += d_zistepu * spancountminus1;
				z = (float)0x10000 / zi;	// prescale to 16.16 fixed-point
				snext = (int)(sdivz * z) + sadjust;
				if (snext > bbextents)
					snext = bbextents;
				else if (snext < 16)
					snext = 16;	// prevent round-off error on <0 steps from
								//  from causing overstepping & running off the
								//  edge of the texture

				tnext = (int)(tdivz * z) + tadjust;
				if (tnext > bbextentt)
					tnext = bbextentt;
				else if (tnext < 16)
					tnext = 16;	// guard against round-off error on <0 steps

				if (r_turb_spancount > 1)
				{
					r_turb_sstep = (snext - r_turb_s) / (r_turb_spancount - 1);
					r_turb_tstep = (tnext - r_turb_t) / (r_turb_spancount - 1);
				}
			}

			r_turb_s = r_turb_s & ((CYCLE<<16)-1);
			r_turb_t = r_turb_t & ((CYCLE<<16)-1);

			D_DrawTurbulent8Span ();

			r_turb_s = snext;
			r_turb_t = tnext;

		} while (count > 0);

	} while ((pspan = pspan->pnext) != NULL);
}

//====================
//PGM
/*
=============
NonTurbulent8 - this is for drawing scrolling textures. they're warping water textures
	but the turbulence is automatically 0.
=============
*/
void NonTurbulent8 (espan_t *pspan)
{
	int				count;
	fixed16_t		snext, tnext;
	float			sdivz, tdivz, zi, z, du, dv, spancountminus1;
	float			sdivz16stepu, tdivz16stepu, zi16stepu;
	
//	r_turb_turb = sintable + ((int)(r_newrefdef.time*SPEED)&(CYCLE-1));
	r_turb_turb = blanktable;

	r_turb_sstep = 0;	// keep compiler happy
	r_turb_tstep = 0;	// ditto

	r_turb_pbase = (unsigned char *)cacheblock;

	sdivz16stepu = d_sdivzstepu * 16;
	tdivz16stepu = d_tdivzstepu * 16;
	zi16stepu = d_zistepu * 16;

	do
	{
		r_turb_pdest = (unsigned char *)((byte *)d_viewbuffer +
				(r_screenwidth * pspan->v) + pspan->u);

		count = pspan->count;

	// calculate the initial s/z, t/z, 1/z, s, and t and clamp
		du = (float)pspan->u;
		dv = (float)pspan->v;

		sdivz = d_sdivzorigin + dv*d_sdivzstepv + du*d_sdivzstepu;
		tdivz = d_tdivzorigin + dv*d_tdivzstepv + du*d_tdivzstepu;
		zi = d_ziorigin + dv*d_zistepv + du*d_zistepu;
		z = (float)0x10000 / zi;	// prescale to 16.16 fixed-point

		r_turb_s = (int)(sdivz * z) + sadjust;
		if (r_turb_s > bbextents)
			r_turb_s = bbextents;
		else if (r_turb_s < 0)
			r_turb_s = 0;

		r_turb_t = (int)(tdivz * z) + tadjust;
		if (r_turb_t > bbextentt)
			r_turb_t = bbextentt;
		else if (r_turb_t < 0)
			r_turb_t = 0;

		do
		{
		// calculate s and t at the far end of the span
			if (count >= 16)
				r_turb_spancount = 16;
			else
				r_turb_spancount = count;

			count -= r_turb_spancount;

			if (count)
			{
			// calculate s/z, t/z, zi->fixed s and t at far end of span,
			// calculate s and t steps across span by shifting
				sdivz += sdivz16stepu;
				tdivz += tdivz16stepu;
				zi += zi16stepu;
				z = (float)0x10000 / zi;	// prescale to 16.16 fixed-point

				snext = (int)(sdivz * z) + sadjust;
				if (snext > bbextents)
					snext = bbextents;
				else if (snext < 16)
					snext = 16;	// prevent round-off error on <0 steps from
								//  from causing overstepping & running off the
								//  edge of the texture

				tnext = (int)(tdivz * z) + tadjust;
				if (tnext > bbextentt)
					tnext = bbextentt;
				else if (tnext < 16)
					tnext = 16;	// guard against round-off error on <0 steps

				r_turb_sstep = (snext - r_turb_s) >> 4;
				r_turb_tstep = (tnext - r_turb_t) >> 4;
			}
			else
			{
			// calculate s/z, t/z, zi->fixed s and t at last pixel in span (so
			// can't step off polygon), clamp, calculate s and t steps across
			// span by division, biasing steps low so we don't run off the
			// texture
				spancountminus1 = (float)(r_turb_spancount - 1);
				sdivz += d_sdivzstepu * spancountminus1;
				tdivz += d_tdivzstepu * spancountminus1;
				zi += d_zistepu * spancountminus1;
				z = (float)0x10000 / zi;	// prescale to 16.16 fixed-point
				snext = (int)(sdivz * z) + sadjust;
				if (snext > bbextents)
					snext = bbextents;
				else if (snext < 16)
					snext = 16;	// prevent round-off error on <0 steps from
								//  from causing overstepping & running off the
								//  edge of the texture

				tnext = (int)(tdivz * z) + tadjust;
				if (tnext > bbextentt)
					tnext = bbextentt;
				else if (tnext < 16)
					tnext = 16;	// guard against round-off error on <0 steps

				if (r_turb_spancount > 1)
				{
					r_turb_sstep = (snext - r_turb_s) / (r_turb_spancount - 1);
					r_turb_tstep = (tnext - r_turb_t) / (r_turb_spancount - 1);
				}
			}

			r_turb_s = r_turb_s & ((CYCLE<<16)-1);
			r_turb_t = r_turb_t & ((CYCLE<<16)-1);

			D_DrawTurbulent8Span ();

			r_turb_s = snext;
			r_turb_t = tnext;

		} while (count > 0);

	} while ((pspan = pspan->pnext) != NULL);
}
//PGM
//====================


#if	!id386

/*
=============
D_DrawSpans16

Perspective-correct textured spans, one divide every 16 pixels (the 1997 C
version only subdivided by 8 despite the name; the shipped x86 asm used 16,
so this matches what the original Windows release looked like and halves
the number of divides).  All loop state is in locals so stores to the frame
buffer don't force reloads of cachewidth etc.
=============
*/
void D_DrawSpans16_P (espan_t *pspan, const spanparams_t *p, int v0, int v1)
{
	int				count, spancount;
	unsigned char	*pbase, *pdest;
	fixed16_t		s, t, snext, tnext, sstep, tstep;
	float			sdivz, tdivz, zi, z, du, dv, spancountminus1;
	float			sdivz16stepu, tdivz16stepu, zi16stepu;
	const int		cw = p->cachewidth;
	const int		maxs = p->bbextents, maxt = p->bbextentt;
	const int		sadj = p->sadjust, tadj = p->tadjust;
	const float		sdivzstepu = p->sdivzstepu, tdivzstepu = p->tdivzstepu, zistepu = p->zistepu;
	const float		sdivzstepv = p->sdivzstepv, tdivzstepv = p->tdivzstepv, zistepv = p->zistepv;
	const float		sdivzorigin = p->sdivzorigin, tdivzorigin = p->tdivzorigin, ziorigin = p->ziorigin;
	byte			*viewbuffer = (byte *)d_viewbuffer;
	const int		screenwidth = r_screenwidth;

	sstep = 0;	// keep compiler happy
	tstep = 0;	// ditto

	pbase = (unsigned char *)p->cacheblock;

	sdivz16stepu = sdivzstepu * 16;
	tdivz16stepu = tdivzstepu * 16;
	zi16stepu = zistepu * 16;

	do
	{
		if (pspan->v >= v1)
			continue;
		if (pspan->v < v0)
			break;		// spans are linked bottom row first
		pdest = viewbuffer + (screenwidth * pspan->v) + pspan->u;

		count = pspan->count;

	// calculate the initial s/z, t/z, 1/z, s, and t and clamp
		du = (float)pspan->u;
		dv = (float)pspan->v;

		sdivz = sdivzorigin + dv*sdivzstepv + du*sdivzstepu;
		tdivz = tdivzorigin + dv*tdivzstepv + du*tdivzstepu;
		zi = ziorigin + dv*zistepv + du*zistepu;
		z = (float)0x10000 / zi;	// prescale to 16.16 fixed-point

		s = (int)(sdivz * z) + sadj;
		if (s > maxs)
			s = maxs;
		else if (s < 0)
			s = 0;

		t = (int)(tdivz * z) + tadj;
		if (t > maxt)
			t = maxt;
		else if (t < 0)
			t = 0;

		do
		{
		// calculate s and t at the far end of the span
			if (count >= 16)
				spancount = 16;
			else
				spancount = count;

			count -= spancount;

			if (count)
			{
			// calculate s/z, t/z, zi->fixed s and t at far end of span,
			// calculate s and t steps across span by shifting
				sdivz += sdivz16stepu;
				tdivz += tdivz16stepu;
				zi += zi16stepu;
				z = (float)0x10000 / zi;	// prescale to 16.16 fixed-point

				snext = (int)(sdivz * z) + sadj;
				if (snext > maxs)
					snext = maxs;
				else if (snext < 16)
					snext = 16;	// prevent round-off error on <0 steps from
								//  from causing overstepping & running off the
								//  edge of the texture

				tnext = (int)(tdivz * z) + tadj;
				if (tnext > maxt)
					tnext = maxt;
				else if (tnext < 16)
					tnext = 16;	// guard against round-off error on <0 steps

				sstep = (snext - s) >> 4;
				tstep = (tnext - t) >> 4;
			}
			else
			{
			// calculate s/z, t/z, zi->fixed s and t at last pixel in span (so
			// can't step off polygon), clamp, calculate s and t steps across
			// span by division, biasing steps low so we don't run off the
			// texture
				spancountminus1 = (float)(spancount - 1);
				sdivz += sdivzstepu * spancountminus1;
				tdivz += tdivzstepu * spancountminus1;
				zi += zistepu * spancountminus1;
				z = (float)0x10000 / zi;	// prescale to 16.16 fixed-point
				snext = (int)(sdivz * z) + sadj;
				if (snext > maxs)
					snext = maxs;
				else if (snext < 16)
					snext = 16;	// prevent round-off error on <0 steps from
								//  from causing overstepping & running off the
								//  edge of the texture

				tnext = (int)(tdivz * z) + tadj;
				if (tnext > maxt)
					tnext = maxt;
				else if (tnext < 16)
					tnext = 16;	// guard against round-off error on <0 steps

				if (spancount > 1)
				{
					sstep = (snext - s) / (spancount - 1);
					tstep = (tnext - t) / (spancount - 1);
				}
			}

			do
			{
				*pdest++ = pbase[(s >> 16) + (t >> 16) * cw];
				s += sstep;
				t += tstep;
			} while (--spancount > 0);

			s = snext;
			t = tnext;

		} while (count > 0);

	} while ((pspan = pspan->pnext) != NULL);
}

/*
=============
D_DrawSpans16_Dither  (sw_texfilter 1)

Same as D_DrawSpans16, but each pixel samples the texture at a sub-texel
offset taken from a 2x2 screen-space pattern (the "kernel" dither Unreal
used in its software renderer).  Up close, where one texel covers many
pixels, the hard texel edges dissolve into a fine dither that reads like
bilinear filtering; at a distance it makes no visible difference.
=============
*/
static const int dither_ks[4] = { 0x4000, 0x8000, 0xC000, 0x0000 };	// .25 .5 .75 0
static const int dither_kt[4] = { 0x0000, 0xC000, 0x8000, 0x4000 };	// 0  .75 .5 .25

void D_DrawSpans16_Dither_P (espan_t *pspan, const spanparams_t *p, int v0, int v1)
{
	int				count, spancount;
	unsigned char	*pbase, *pdest;
	fixed16_t		s, t, snext, tnext, sstep, tstep;
	float			sdivz, tdivz, zi, z, du, dv, spancountminus1;
	float			sdivz16stepu, tdivz16stepu, zi16stepu;
	const int		cw = p->cachewidth;
	const int		maxs = p->bbextents, maxt = p->bbextentt;
	const int		sadj = p->sadjust, tadj = p->tadjust;
	const float		sdivzstepu = p->sdivzstepu, tdivzstepu = p->tdivzstepu, zistepu = p->zistepu;
	const float		sdivzstepv = p->sdivzstepv, tdivzstepv = p->tdivzstepv, zistepv = p->zistepv;
	const float		sdivzorigin = p->sdivzorigin, tdivzorigin = p->tdivzorigin, ziorigin = p->ziorigin;
	byte			*viewbuffer = (byte *)d_viewbuffer;
	const int		screenwidth = r_screenwidth;

	int				px, krow;

	sstep = 0;	// keep compiler happy
	tstep = 0;	// ditto

	pbase = (unsigned char *)p->cacheblock;

	sdivz16stepu = sdivzstepu * 16;
	tdivz16stepu = tdivzstepu * 16;
	zi16stepu = zistepu * 16;

	do
	{
		if (pspan->v >= v1)
			continue;
		if (pspan->v < v0)
			break;		// spans are linked bottom row first
		pdest = viewbuffer + (screenwidth * pspan->v) + pspan->u;
		px = pspan->u;
		krow = (pspan->v & 1) << 1;

		count = pspan->count;

	// calculate the initial s/z, t/z, 1/z, s, and t and clamp
		du = (float)pspan->u;
		dv = (float)pspan->v;

		sdivz = sdivzorigin + dv*sdivzstepv + du*sdivzstepu;
		tdivz = tdivzorigin + dv*tdivzstepv + du*tdivzstepu;
		zi = ziorigin + dv*zistepv + du*zistepu;
		z = (float)0x10000 / zi;	// prescale to 16.16 fixed-point

		s = (int)(sdivz * z) + sadj;
		if (s > maxs)
			s = maxs;
		else if (s < 0)
			s = 0;

		t = (int)(tdivz * z) + tadj;
		if (t > maxt)
			t = maxt;
		else if (t < 0)
			t = 0;

		do
		{
		// calculate s and t at the far end of the span
			if (count >= 16)
				spancount = 16;
			else
				spancount = count;

			count -= spancount;

			if (count)
			{
			// calculate s/z, t/z, zi->fixed s and t at far end of span,
			// calculate s and t steps across span by shifting
				sdivz += sdivz16stepu;
				tdivz += tdivz16stepu;
				zi += zi16stepu;
				z = (float)0x10000 / zi;	// prescale to 16.16 fixed-point

				snext = (int)(sdivz * z) + sadj;
				if (snext > maxs)
					snext = maxs;
				else if (snext < 16)
					snext = 16;	// prevent round-off error on <0 steps from
								//  from causing overstepping & running off the
								//  edge of the texture

				tnext = (int)(tdivz * z) + tadj;
				if (tnext > maxt)
					tnext = maxt;
				else if (tnext < 16)
					tnext = 16;	// guard against round-off error on <0 steps

				sstep = (snext - s) >> 4;
				tstep = (tnext - t) >> 4;
			}
			else
			{
			// calculate s/z, t/z, zi->fixed s and t at last pixel in span (so
			// can't step off polygon), clamp, calculate s and t steps across
			// span by division, biasing steps low so we don't run off the
			// texture
				spancountminus1 = (float)(spancount - 1);
				sdivz += sdivzstepu * spancountminus1;
				tdivz += tdivzstepu * spancountminus1;
				zi += zistepu * spancountminus1;
				z = (float)0x10000 / zi;	// prescale to 16.16 fixed-point
				snext = (int)(sdivz * z) + sadj;
				if (snext > maxs)
					snext = maxs;
				else if (snext < 16)
					snext = 16;	// prevent round-off error on <0 steps from
								//  from causing overstepping & running off the
								//  edge of the texture

				tnext = (int)(tdivz * z) + tadj;
				if (tnext > maxt)
					tnext = maxt;
				else if (tnext < 16)
					tnext = 16;	// guard against round-off error on <0 steps

				if (spancount > 1)
				{
					sstep = (snext - s) / (spancount - 1);
					tstep = (tnext - t) / (spancount - 1);
				}
			}

			do
			{
				int k = krow | (px & 1);
				int ss = s + dither_ks[k], tt = t + dither_kt[k];

				if (ss > maxs)
					ss = maxs;
				if (tt > maxt)
					tt = maxt;
				*pdest++ = pbase[(ss >> 16) + (tt >> 16) * cw];
				px++;
				s += sstep;
				t += tstep;
			} while (--spancount > 0);

			s = snext;
			t = tnext;

		} while (count > 0);

	} while ((pspan = pspan->pnext) != NULL);
}


#endif


#if	!id386

/*
=============
D_DrawZSpans
=============
*/
void D_DrawZSpans_P (espan_t *pspan, const spanparams_t *p, int v0, int v1)
{
	int				count, doublecount, izistep;
	int				izi;
	short			*pdest;
	unsigned		ltemp;
	float			zi;
	float			du, dv;

// FIXME: check for clamping/range problems
// we count on FP exceptions being turned off to avoid range problems
	izistep = (int)(p->zistepu * 0x8000 * 0x10000);

	do
	{
		if (pspan->v >= v1)
			continue;
		if (pspan->v < v0)
			break;		// spans are linked bottom row first
		pdest = d_pzbuffer + (d_zwidth * pspan->v) + pspan->u;

		count = pspan->count;

	// calculate the initial 1/z
		du = (float)pspan->u;
		dv = (float)pspan->v;

		zi = p->ziorigin + dv*p->zistepv + du*p->zistepu;
	// we count on FP exceptions being turned off to avoid range problems
		izi = (int)(zi * 0x8000 * 0x10000);

		if ((size_t)pdest & 0x02)
		{
			*pdest++ = (short)(izi >> 16);
			izi += izistep;
			count--;
		}

		if ((doublecount = count >> 1) > 0)
		{
			do
			{
				ltemp = izi >> 16;
				izi += izistep;
				ltemp |= izi & 0xFFFF0000;
				izi += izistep;
				*(int *)pdest = ltemp;
				pdest += 2;
			} while (--doublecount > 0);
		}

		if (count & 1)
			*pdest = (short)(izi >> 16);

	} while ((pspan = pspan->pnext) != NULL);
}

#endif



/*
=============
Global-state wrappers (single-threaded callers)
=============
*/
void D_SpanParamsFromGlobals (spanparams_t *p)
{
	p->sdivzstepu = d_sdivzstepu;	p->tdivzstepu = d_tdivzstepu;	p->zistepu = d_zistepu;
	p->sdivzstepv = d_sdivzstepv;	p->tdivzstepv = d_tdivzstepv;	p->zistepv = d_zistepv;
	p->sdivzorigin = d_sdivzorigin;	p->tdivzorigin = d_tdivzorigin;	p->ziorigin = d_ziorigin;
	p->sadjust = sadjust;			p->tadjust = tadjust;
	p->bbextents = bbextents;		p->bbextentt = bbextentt;
	p->cacheblock = cacheblock;		p->cachewidth = cachewidth;
	p->cache = NULL;
	p->cacheblock32 = NULL;
	p->mode = SPAN_PLAIN;
	p->spans = NULL;
	p->noz = p->zonly = false;
	p->tcshift = 0;
}

void D_DrawSpans16 (espan_t *pspan)
{
	spanparams_t p;
	D_SpanParamsFromGlobals (&p);
	D_DrawSpans16_P (pspan, &p, 0, 0x7FFFFFFF);
}

void D_DrawSpans16_Dither (espan_t *pspan)
{
	spanparams_t p;
	D_SpanParamsFromGlobals (&p);
	D_DrawSpans16_Dither_P (pspan, &p, 0, 0x7FFFFFFF);
}

void D_DrawZSpans (espan_t *pspan)
{
	spanparams_t p;
	D_SpanParamsFromGlobals (&p);
	D_DrawZSpans_P (pspan, &p, 0, 0x7FFFFFFF);
}
