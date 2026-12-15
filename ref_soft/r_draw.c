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

// draw.c

#include "r_local.h"


image_t		*draw_chars;				// 8*8 graphic characters

//=============================================================================

/*
================
Draw_FindPic
================
*/
image_t *Draw_FindPic (char *name)
{
	image_t	*image;
	char	fullname[MAX_QPATH];

	if (name[0] != '/' && name[0] != '\\')
	{
		Com_sprintf (fullname, sizeof(fullname), "pics/%s.pcx", name);
		image = R_FindImage (fullname, it_pic);
	}
	else
		image = R_FindImage (name+1, it_pic);

	return image;
}



/*
===============
Draw_InitLocal
===============
*/
void Draw_InitLocal (void)
{
	draw_chars = Draw_FindPic ("conchars");
}



/*
================
Draw_Char

Draws one 8*8 graphics character
It can be clipped to the top of the screen to allow the console to be
smoothly scrolled off.
================
*/
void Draw_Char (int x, int y, int num)
{
	byte			*dest;
	byte			*source;
	int				drawline;	
	int				row, col;

	num &= 255;

	if (num == 32 || num == 32+128)
		return;

	if (y <= -8)
		return;			// totally off screen

//	if ( ( y + 8 ) >= vid.height )
	if ( ( y + 8 ) > vid.height )		// PGM - status text was missing in sw...
		return;

#ifdef PARANOID
	if (y > vid.height - 8 || x < 0 || x > vid.width - 8)
		ri.Sys_Error (ERR_FATAL,"Con_DrawCharacter: (%i, %i)", x, y);
	if (num < 0 || num > 255)
		ri.Sys_Error (ERR_FATAL,"Con_DrawCharacter: char %i", num);
#endif

	row = num>>4;
	col = num&15;
	source = draw_chars->pixels[0] + (row<<10) + (col<<3);

	if (y < 0)
	{	// clipped
		drawline = 8 + y;
		source -= 128*y;
		y = 0;
	}
	else
		drawline = 8;


	dest = vid.buffer + y*vid.rowbytes + x;

	while (drawline--)
	{
		if (source[0] != TRANSPARENT_COLOR)
			dest[0] = source[0];
		if (source[1] != TRANSPARENT_COLOR)
			dest[1] = source[1];
		if (source[2] != TRANSPARENT_COLOR)
			dest[2] = source[2];
		if (source[3] != TRANSPARENT_COLOR)
			dest[3] = source[3];
		if (source[4] != TRANSPARENT_COLOR)
			dest[4] = source[4];
		if (source[5] != TRANSPARENT_COLOR)
			dest[5] = source[5];
		if (source[6] != TRANSPARENT_COLOR)
			dest[6] = source[6];
		if (source[7] != TRANSPARENT_COLOR)
			dest[7] = source[7];
		source += 128;
		dest += vid.rowbytes;
	}
}

/*
=============
Draw_GetPicSize
=============
*/
void Draw_GetPicSize (int *w, int *h, char *pic)
{
	image_t *gl;

	gl = Draw_FindPic (pic);
	if (!gl)
	{
		*w = *h = -1;
		return;
	}
	*w = gl->width;
	*h = gl->height;
}

/*
=============
Draw_StretchPicImplementation
=============
*/
void Draw_StretchPicImplementation (int x, int y, int w, int h, image_t	*pic)
{
	byte			*dest, *source;
	int				v, u, sv;
	int				height;
	int				f, fstep;
	int				skip;

	if ((x < 0) ||
		(x + w > vid.width) ||
		(y + h > vid.height))
	{
		ri.Sys_Error (ERR_FATAL,"Draw_Pic: bad coordinates");
	}

	height = h;
	if (y < 0)
	{
		skip = -y;
		height += y;
		y = 0;
	}
	else
		skip = 0;

	if (w <= 0 || height <= 0)
		return;

	dest = vid.buffer + y * vid.rowbytes + x;

	fstep = pic->width*0x10000/w;

	// a pic with see-through pixels (the menu's turning logo, drawn
	// squeezed) keeps what is behind them; id only stretched opaque pics
	if (pic->transparent)
	{
		for (v=0 ; v<height ; v++, dest += vid.rowbytes)
		{
			sv = (skip + v)*pic->height/h;
			source = pic->pixels[0] + sv*pic->width;
			for (u=0, f=0 ; u<w ; u++, f += fstep)
				if (source[f>>16] != TRANSPARENT_COLOR)
					dest[u] = source[f>>16];
		}
		return;
	}

	for (v=0 ; v<height ; v++, dest += vid.rowbytes)
	{
		sv = (skip + v)*pic->height/h;
		if (v > 0 && sv == (skip + v - 1)*pic->height/h)
		{
			// same source row as the line above (magnified): copy it
			memcpy (dest, dest - vid.rowbytes, w);
			continue;
		}
		source = pic->pixels[0] + sv*pic->width;
		if (w == pic->width)
			memcpy (dest, source, w);
		else
		{
			f = 0;
			for (u=0 ; u<w ; u+=4)
			{
				dest[u] = source[f>>16];
				f += fstep;
				dest[u+1] = source[f>>16];
				f += fstep;
				dest[u+2] = source[f>>16];
				f += fstep;
				dest[u+3] = source[f>>16];
				f += fstep;
			}
		}
	}
}

/*
=============
Draw_StretchPic
=============
*/
void Draw_StretchPic (int x, int y, int w, int h, char *name)
{
	image_t	*pic;

	pic = Draw_FindPic (name);
	if (!pic)
	{
		ri.Con_Printf (PRINT_ALL, "Can't find pic: %s\n", name);
		return;
	}
	Draw_StretchPicImplementation (x, y, w, h, pic);
}

/*
=============
Draw_StretchRaw
=============
*/
void Draw_StretchRaw (int x, int y, int w, int h, int cols, int rows, byte *data)
{
	image_t	pic;

	pic.pixels[0] = data;
	pic.width = cols;
	pic.height = rows;
	Draw_StretchPicImplementation (x, y, w, h, &pic);
}

/*
=============
Draw_ScaledBlock

Integer nearest-neighbour blit of a w x h block of an 8-bit image (row
stride srcstride) to x,y at scale s, skipping transparent pixels if asked.
Clipped to the screen.  Used for the scaled 2D interface so the original
art stays pixel-sharp at high resolutions.
=============
*/
static void Draw_ScaledBlock (int x, int y, int s, byte *src, int w, int h, int srcstride, qboolean transparent)
{
	int		u0 = 0, v0 = 0, u1, v1;
	int		u, v;

	if (s < 1)
		s = 1;
	u1 = w * s;
	v1 = h * s;
	if (x < 0)
		u0 = -x;
	if (y < 0)
		v0 = -y;
	if (x + u1 > vid.width)
		u1 = vid.width - x;
	if (y + v1 > vid.height)
		v1 = vid.height - y;
	if (u0 >= u1 || v0 >= v1)
		return;

	for (v = v0 ; v < v1 ; v++)
	{
		byte	*srow = src + (v / s) * srcstride;
		byte	*dest = vid.buffer + (y + v) * vid.rowbytes + x;
		int		su = u0 / s, k = u0 % s;	// source column and step within it

		if (!transparent && v > v0 && v % s)
		{
			// same source row as the line above: copy it
			memcpy (dest + u0, dest - vid.rowbytes + u0, u1 - u0);
			continue;
		}

		for (u = u0 ; u < u1 ; u++)
		{
			byte c = srow[su];
			if (!transparent || c != TRANSPARENT_COLOR)
				dest[u] = c;
			if (++k == s)
			{
				k = 0;
				su++;
			}
		}
	}
}

/*
=============
Draw_CharScaled / Draw_PicScaled
=============
*/
void Draw_CharScaled (int x, int y, int num, int scale)
{
	num &= 255;
	if (num == 32 || num == 32+128)
		return;
	if (scale <= 1)
	{
		Draw_Char (x, y, num);
		return;
	}
	Draw_ScaledBlock (x, y, scale,
		draw_chars->pixels[0] + ((num>>4)<<10) + ((num&15)<<3), 8, 8, 128, true);
}

void Draw_PicScaled (int x, int y, int scale, char *name)
{
	image_t	*pic;

	if (scale <= 1)
	{
		Draw_Pic (x, y, name);
		return;
	}
	pic = Draw_FindPic (name);
	if (!pic)
	{
		ri.Con_Printf (PRINT_ALL, "Can't find pic: %s\n", name);
		return;
	}
	Draw_ScaledBlock (x, y, scale, pic->pixels[0], pic->width, pic->height, pic->width, pic->transparent);
}

/*
=============
Draw_Cinematic

The platform layer can present cinematics itself in true colour (blended
and bilinear-scaled at the output resolution); it registers that through
sw_cinematic_hook.  Without it we fall back to the 8-bit nearest stretch.
=============
*/
qboolean (*sw_cinematic_hook) (int x, int y, int w, int h, int cols, int rows, byte *data, byte *next, float frac);

void Draw_Cinematic (int x, int y, int w, int h, int cols, int rows, byte *data, byte *next, float frac)
{
	// always draw the 8-bit version too: it is what a screenshot sees and
	// what stays on screen if the hook can't present this frame
	Draw_StretchRaw (x, y, w, h, cols, rows, data);

	if (sw_cinematic_hook)
		sw_cinematic_hook (x, y, w, h, cols, rows, data, next, frac);
}

/*
=============
Draw_CinematicRGBA

True-colour frames of the HD / AI-upscaled cinematics.  The 8-bit frame
buffer gets a nearest-colour version (the game palette, through a 15-bit
lookup table), which is what screenshots and 8-bit displays show; the
platform layer can then present the real thing through
sw_cinematic_rgba_hook.
=============
*/
qboolean (*sw_cinematic_rgba_hook) (int x, int y, int w, int h, int cols, int rows, const byte *rgba);

static byte		*sw_rgb15to8;

static void Draw_BuildRGB15Table (void)
{
	int		r, g, b, i, best, bestdist;
	const byte *pal = (const byte *)d_8to24table;

	sw_rgb15to8 = malloc (32768);
	if (!sw_rgb15to8)
		return;
	for (r = 0 ; r < 32 ; r++)
		for (g = 0 ; g < 32 ; g++)
			for (b = 0 ; b < 32 ; b++)
			{
				int rr = (r << 3) | (r >> 2), gg = (g << 3) | (g >> 2), bb = (b << 3) | (b >> 2);

				best = 0;
				bestdist = 0x7fffffff;
				for (i = 0 ; i < 255 ; i++)		// 255 is the transparent colour
				{
					int dr = rr - pal[i*4+0], dg = gg - pal[i*4+1], db = bb - pal[i*4+2];
					int d = dr*dr*3 + dg*dg*4 + db*db*2;
					if (d < bestdist)
					{
						bestdist = d;
						best = i;
					}
				}
				sw_rgb15to8[(r << 10) | (g << 5) | b] = best;
			}
}

void Draw_CinematicRGBA (int x, int y, int w, int h, int cols, int rows, const byte *rgba, int serial)
{
	int		u, v, x0, y0, x1, y1;

	if (!rgba || cols <= 0 || rows <= 0 || w <= 0 || h <= 0)
		return;
	if (!sw_rgb15to8)
		Draw_BuildRGB15Table ();

	x0 = x < 0 ? 0 : x;
	y0 = y < 0 ? 0 : y;
	x1 = x + w > vid.width ? vid.width : x + w;
	y1 = y + h > vid.height ? vid.height : y + h;

	if (sw_rgb15to8)
	{
		for (v = y0 ; v < y1 ; v++)
		{
			const byte	*src = rgba + ((v - y) * rows / h) * cols * 4;
			byte		*dest = vid.buffer + v * vid.rowbytes;

			for (u = x0 ; u < x1 ; u++)
			{
				const byte *p = src + ((u - x) * cols / w) * 4;
				dest[u] = sw_rgb15to8[((p[0] >> 3) << 10) | ((p[1] >> 3) << 5) | (p[2] >> 3)];
			}
		}
	}

	if (sw_cinematic_rgba_hook)
		sw_cinematic_rgba_hook (x, y, w, h, cols, rows, rgba);
}

/*
=============
Draw_Pic
=============
*/
void Draw_Pic (int x, int y, char *name)
{
	image_t			*pic;
	byte			*dest, *source;
	int				v, u;
	int				tbyte;
	int				height;

	pic = Draw_FindPic (name);
	if (!pic)
	{
		ri.Con_Printf (PRINT_ALL, "Can't find pic: %s\n", name);
		return;
	}

	if ((x < 0) ||
		(x + pic->width > vid.width) ||
		(y + pic->height > vid.height))
		return;	//	ri.Sys_Error (ERR_FATAL,"Draw_Pic: bad coordinates");

	height = pic->height;
	source = pic->pixels[0];
	if (y < 0)
	{
		height += y;
		source += pic->width*-y;
		y = 0;
	}

	dest = vid.buffer + y * vid.rowbytes + x;

	if (!pic->transparent)
	{
		for (v=0 ; v<height ; v++)
		{
			memcpy (dest, source, pic->width);
			dest += vid.rowbytes;
			source += pic->width;
		}
	}
	else
	{
		if (pic->width & 7)
		{	// general
			for (v=0 ; v<height ; v++)
			{
				for (u=0 ; u<pic->width ; u++)
					if ( (tbyte=source[u]) != TRANSPARENT_COLOR)
						dest[u] = tbyte;

				dest += vid.rowbytes;
				source += pic->width;
			}
		}
		else
		{	// unwound
			for (v=0 ; v<height ; v++)
			{
				for (u=0 ; u<pic->width ; u+=8)
				{
					if ( (tbyte=source[u]) != TRANSPARENT_COLOR)
						dest[u] = tbyte;
					if ( (tbyte=source[u+1]) != TRANSPARENT_COLOR)
						dest[u+1] = tbyte;
					if ( (tbyte=source[u+2]) != TRANSPARENT_COLOR)
						dest[u+2] = tbyte;
					if ( (tbyte=source[u+3]) != TRANSPARENT_COLOR)
						dest[u+3] = tbyte;
					if ( (tbyte=source[u+4]) != TRANSPARENT_COLOR)
						dest[u+4] = tbyte;
					if ( (tbyte=source[u+5]) != TRANSPARENT_COLOR)
						dest[u+5] = tbyte;
					if ( (tbyte=source[u+6]) != TRANSPARENT_COLOR)
						dest[u+6] = tbyte;
					if ( (tbyte=source[u+7]) != TRANSPARENT_COLOR)
						dest[u+7] = tbyte;
				}
				dest += vid.rowbytes;
				source += pic->width;
			}
		}
	}
}

/*
=============
Draw_TileClear

This repeats a 64*64 tile graphic to fill the screen around a sized down
refresh window.
=============
*/
void Draw_TileClear (int x, int y, int w, int h, char *name)
{
	int			i, j;
	byte		*psrc;
	byte		*pdest;
	image_t		*pic;
	int			x2;

	if (x < 0)
	{
		w += x;
		x = 0;
	}
	if (y < 0)
	{
		h += y;
		y = 0;
	}
	if (x + w > vid.width)
		w = vid.width - x;
	if (y + h > vid.height)
		h = vid.height - y;
	if (w <= 0 || h <= 0)
		return;

	pic = Draw_FindPic (name);
	if (!pic)
	{
		ri.Con_Printf (PRINT_ALL, "Can't find pic: %s\n", name);
		return;
	}
	x2 = x + w;
	pdest = vid.buffer + y*vid.rowbytes;
	for (i=0 ; i<h ; i++, pdest += vid.rowbytes)
	{
		psrc = pic->pixels[0] + pic->width * ((i+y)&63);
		for (j=x ; j<x2 ; j++)
			pdest[j] = psrc[j&63];
	}
}


/*
=============
Draw_Fill

Fills a box of pixels with a single color
=============
*/
void Draw_Fill (int x, int y, int w, int h, int c)
{
	byte			*dest;
	int				u, v;

	if (x+w > vid.width)
		w = vid.width - x;
	if (y+h > vid.height)
		h = vid.height - y;
	if (x < 0)
	{
		w += x;
		x = 0;
	}
	if (y < 0)
	{
		h += y;
		y = 0;
	}
	if (w < 0 || h < 0)
		return;
	dest = vid.buffer + y*vid.rowbytes + x;
	for (v=0 ; v<h ; v++, dest += vid.rowbytes)
		for (u=0 ; u<w ; u++)
			dest[u] = c;
}
//=============================================================================

/*
================
Draw_FadeScreen

================
*/
void Draw_FadeScreen (void)
{
	int			x,y;
	byte		*pbuf;
	int	t;

	for (y=0 ; y<vid.height ; y++)
	{
		pbuf = (byte *)(vid.buffer + vid.rowbytes*y);
		t = (y & 1) << 1;

		for (x=0 ; x<vid.width ; x++)
		{
			if ((x & 3) != t)
				pbuf[x] = 0;
		}
	}
}
