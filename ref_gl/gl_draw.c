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

#include "gl_local.h"

image_t		*draw_chars;

extern	qboolean	scrap_dirty;
void Scrap_Upload (void);


/*
===============
Draw_InitLocal
===============
*/
void Draw_InitLocal (void)
{
	// load console characters (don't bilerp the original's 8x8 pixels; an
	// AI-upscaled font is drawn at a fraction of its size, where nearest
	// sampling drops whole texel rows and columns, so it is filtered)
	draw_chars = GL_FindImage ("pics/conchars.pcx", it_pic);
	GL_Bind( draw_chars->texnum );
	if ( draw_chars->upload_width <= 128 )
	{
		qglTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		qglTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	}
}



/*
================
Draw_Char

Draws one 8*8 graphics character with 0 being transparent.
It can be clipped to the top of the screen to allow the console to be
smoothly scrolled off.
================
*/
void Draw_Char (int x, int y, int num)
{
	int				row, col;
	float			frow, fcol, size;

	num &= 255;
	
	if ( (num&127) == 32 )
		return;		// space

	if (y <= -8)
		return;			// totally off screen

	row = num>>4;
	col = num&15;

	frow = row*0.0625;
	fcol = col*0.0625;
	size = 0.0625;

	GL_Bind (draw_chars->texnum);

	qglBegin (GL_QUADS);
	qglTexCoord2f (fcol, frow);
	qglVertex2f (x, y);
	qglTexCoord2f (fcol + size, frow);
	qglVertex2f (x+8, y);
	qglTexCoord2f (fcol + size, frow + size);
	qglVertex2f (x+8, y+8);
	qglTexCoord2f (fcol, frow + size);
	qglVertex2f (x, y+8);
	qglEnd ();
}

image_t	*Draw_FindPic (char *name);

/*
=============
Draw_CharScaled / Draw_PicScaled

Integer-scaled 2D drawing for the high-resolution UI.  The 2D textures
are filtered nearest (see GL_LoadPic), so this stays pixel-sharp.
=============
*/
void Draw_CharScaled (int x, int y, int num, int scale)
{
	int		row, col, sz;
	float	frow, fcol, size;

	num &= 255;
	if ( (num&127) == 32 )
		return;
	if (scale < 1)
		scale = 1;
	sz = 8 * scale;
	if (y <= -sz)
		return;

	row = num>>4;
	col = num&15;
	frow = row*0.0625;
	fcol = col*0.0625;
	size = 0.0625;

	GL_Bind (draw_chars->texnum);
	qglBegin (GL_QUADS);
	qglTexCoord2f (fcol, frow);
	qglVertex2f (x, y);
	qglTexCoord2f (fcol + size, frow);
	qglVertex2f (x+sz, y);
	qglTexCoord2f (fcol + size, frow + size);
	qglVertex2f (x+sz, y+sz);
	qglTexCoord2f (fcol, frow + size);
	qglVertex2f (x, y+sz);
	qglEnd ();
}

void Draw_PicScaled (int x, int y, int scale, char *pic)
{
	image_t *gl;

	if (scale < 1)
		scale = 1;
	gl = Draw_FindPic (pic);
	if (!gl)
	{
		ri.Con_Printf (PRINT_ALL, "Can't find pic: %s\n", pic);
		return;
	}
	Draw_StretchPic (x, y, gl->width * scale, gl->height * scale, pic);
}

/*
=============
Draw_FindPic
=============
*/
image_t	*Draw_FindPic (char *name)
{
	image_t *gl;
	char	fullname[MAX_QPATH];

	if (name[0] != '/' && name[0] != '\\')
	{
		Com_sprintf (fullname, sizeof(fullname), "pics/%s.pcx", name);
		gl = GL_FindImage (fullname, it_pic);
	}
	else
		gl = GL_FindImage (name+1, it_pic);

	return gl;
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
Draw_StretchPic
=============
*/
void Draw_StretchPic (int x, int y, int w, int h, char *pic)
{
	image_t *gl;

	gl = Draw_FindPic (pic);
	if (!gl)
	{
		ri.Con_Printf (PRINT_ALL, "Can't find pic: %s\n", pic);
		return;
	}

	if (scrap_dirty)
		Scrap_Upload ();

	if ( ( ( gl_config.renderer == GL_RENDERER_MCD ) || ( gl_config.renderer & GL_RENDERER_RENDITION ) ) && !gl->has_alpha)
		qglDisable (GL_ALPHA_TEST);

	GL_Bind (gl->texnum);
	qglBegin (GL_QUADS);
	qglTexCoord2f (gl->sl, gl->tl);
	qglVertex2f (x, y);
	qglTexCoord2f (gl->sh, gl->tl);
	qglVertex2f (x+w, y);
	qglTexCoord2f (gl->sh, gl->th);
	qglVertex2f (x+w, y+h);
	qglTexCoord2f (gl->sl, gl->th);
	qglVertex2f (x, y+h);
	qglEnd ();

	if ( ( ( gl_config.renderer == GL_RENDERER_MCD ) || ( gl_config.renderer & GL_RENDERER_RENDITION ) ) && !gl->has_alpha)
		qglEnable (GL_ALPHA_TEST);
}


/*
=============
Draw_Pic
=============
*/
void Draw_Pic (int x, int y, char *pic)
{
	image_t *gl;

	gl = Draw_FindPic (pic);
	if (!gl)
	{
		ri.Con_Printf (PRINT_ALL, "Can't find pic: %s\n", pic);
		return;
	}
	if (scrap_dirty)
		Scrap_Upload ();

	if ( ( ( gl_config.renderer == GL_RENDERER_MCD ) || ( gl_config.renderer & GL_RENDERER_RENDITION ) ) && !gl->has_alpha)
		qglDisable (GL_ALPHA_TEST);

	GL_Bind (gl->texnum);
	qglBegin (GL_QUADS);
	qglTexCoord2f (gl->sl, gl->tl);
	qglVertex2f (x, y);
	qglTexCoord2f (gl->sh, gl->tl);
	qglVertex2f (x+gl->width, y);
	qglTexCoord2f (gl->sh, gl->th);
	qglVertex2f (x+gl->width, y+gl->height);
	qglTexCoord2f (gl->sl, gl->th);
	qglVertex2f (x, y+gl->height);
	qglEnd ();

	if ( ( ( gl_config.renderer == GL_RENDERER_MCD ) || ( gl_config.renderer & GL_RENDERER_RENDITION ) )  && !gl->has_alpha)
		qglEnable (GL_ALPHA_TEST);
}

/*
=============
Draw_TileClear

This repeats a 64*64 tile graphic to fill the screen around a sized down
refresh window.
=============
*/
void Draw_TileClear (int x, int y, int w, int h, char *pic)
{
	image_t	*image;

	image = Draw_FindPic (pic);
	if (!image)
	{
		ri.Con_Printf (PRINT_ALL, "Can't find pic: %s\n", pic);
		return;
	}

	if ( ( ( gl_config.renderer == GL_RENDERER_MCD ) || ( gl_config.renderer & GL_RENDERER_RENDITION ) )  && !image->has_alpha)
		qglDisable (GL_ALPHA_TEST);

	GL_Bind (image->texnum);
	qglBegin (GL_QUADS);
	qglTexCoord2f (x/64.0, y/64.0);
	qglVertex2f (x, y);
	qglTexCoord2f ( (x+w)/64.0, y/64.0);
	qglVertex2f (x+w, y);
	qglTexCoord2f ( (x+w)/64.0, (y+h)/64.0);
	qglVertex2f (x+w, y+h);
	qglTexCoord2f ( x/64.0, (y+h)/64.0 );
	qglVertex2f (x, y+h);
	qglEnd ();

	if ( ( ( gl_config.renderer == GL_RENDERER_MCD ) || ( gl_config.renderer & GL_RENDERER_RENDITION ) )  && !image->has_alpha)
		qglEnable (GL_ALPHA_TEST);
}


/*
=============
Draw_Fill

Fills a box of pixels with a single color
=============
*/
void Draw_Fill (int x, int y, int w, int h, int c)
{
	union
	{
		unsigned	c;
		byte		v[4];
	} color;

	if ( (unsigned)c > 255)
		ri.Sys_Error (ERR_FATAL, "Draw_Fill: bad color");

	qglDisable (GL_TEXTURE_2D);

	color.c = d_8to24table[c];
	qglColor3f (color.v[0]/255.0,
		color.v[1]/255.0,
		color.v[2]/255.0);

	qglBegin (GL_QUADS);

	qglVertex2f (x,y);
	qglVertex2f (x+w, y);
	qglVertex2f (x+w, y+h);
	qglVertex2f (x, y+h);

	qglEnd ();
	qglColor3f (1,1,1);
	qglEnable (GL_TEXTURE_2D);
}

//=============================================================================

/*
================
Draw_FadeScreen

================
*/
void Draw_FadeScreen (void)
{
	qglEnable (GL_BLEND);
	qglDisable (GL_TEXTURE_2D);
	qglColor4f (0, 0, 0, 0.8);
	qglBegin (GL_QUADS);

	qglVertex2f (0,0);
	qglVertex2f (vid.width, 0);
	qglVertex2f (vid.width, vid.height);
	qglVertex2f (0, vid.height);

	qglEnd ();
	qglColor4f (1,1,1,1);
	qglEnable (GL_TEXTURE_2D);
	qglDisable (GL_BLEND);
}


//====================================================================


/*
=============
Draw_StretchRaw
=============
*/
extern unsigned	r_rawpalette[256];

void Draw_StretchRaw (int x, int y, int w, int h, int cols, int rows, byte *data)
{
	unsigned	image32[256*256];
	unsigned char image8[256*256];
	int			i, j, trows;
	byte		*source;
	int			frac, fracstep;
	float		hscale;
	int			row;
	float		t;

	GL_Bind (0);

	if (rows<=256)
	{
		hscale = 1;
		trows = rows;
	}
	else
	{
		hscale = rows/256.0;
		trows = 256;
	}
	t = rows*hscale / 256;

	if ( !qglColorTableEXT )
	{
		unsigned *dest;

		for (i=0 ; i<trows ; i++)
		{
			row = (int)(i*hscale);
			if (row > rows)
				break;
			source = data + cols*row;
			dest = &image32[i*256];
			fracstep = cols*0x10000/256;
			frac = fracstep >> 1;
			for (j=0 ; j<256 ; j++)
			{
				dest[j] = r_rawpalette[source[frac>>16]];
				frac += fracstep;
			}
		}

		qglTexImage2D (GL_TEXTURE_2D, 0, gl_tex_solid_format, 256, 256, 0, GL_RGBA, GL_UNSIGNED_BYTE, image32);
	}
	else
	{
		unsigned char *dest;

		for (i=0 ; i<trows ; i++)
		{
			row = (int)(i*hscale);
			if (row > rows)
				break;
			source = data + cols*row;
			dest = &image8[i*256];
			fracstep = cols*0x10000/256;
			frac = fracstep >> 1;
			for (j=0 ; j<256 ; j++)
			{
				dest[j] = source[frac>>16];
				frac += fracstep;
			}
		}

		qglTexImage2D( GL_TEXTURE_2D, 
			           0, 
					   GL_COLOR_INDEX8_EXT, 
					   256, 256, 
					   0, 
					   GL_COLOR_INDEX, 
					   GL_UNSIGNED_BYTE, 
					   image8 );
	}
	qglTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	qglTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

	if ( ( gl_config.renderer == GL_RENDERER_MCD ) || ( gl_config.renderer & GL_RENDERER_RENDITION ) ) 
		qglDisable (GL_ALPHA_TEST);

	qglBegin (GL_QUADS);
	qglTexCoord2f (0, 0);
	qglVertex2f (x, y);
	qglTexCoord2f (1, 0);
	qglVertex2f (x+w, y);
	qglTexCoord2f (1, t);
	qglVertex2f (x+w, y+h);
	qglTexCoord2f (0, t);
	qglVertex2f (x, y+h);
	qglEnd ();

	if ( ( gl_config.renderer == GL_RENDERER_MCD ) || ( gl_config.renderer & GL_RENDERER_RENDITION ) ) 
		qglEnable (GL_ALPHA_TEST);
}

/*
=============
Draw_CinematicRGBA

True-colour frames of the HD / AI-upscaled cinematics.  The frame goes into
its own power-of-two texture (texel centres only are sampled, so the unused
part never shows) and is only re-uploaded when serial changes, not on
every screen refresh.
=============
*/
#define TEXNUM_CINEMATIC	(TEXNUM_IMAGES + MAX_GLTEXTURES)

static int	cin_tex_w, cin_tex_h, cin_last_serial = -1;
static const byte *cin_last_rgba;

// the texture is gone after a vid_restart: GL_InitImages calls this
void Draw_ResetCinematicRGBA (void)
{
	cin_tex_w = cin_tex_h = 0;
	cin_last_serial = -1;
	cin_last_rgba = NULL;
}

void Draw_CinematicRGBA (int x, int y, int w, int h, int cols, int rows, const byte *rgba, int serial)
{
	int			tw, th, maxsize = 0;
	float		s1, t1;

	if (!rgba || cols <= 0 || rows <= 0)
		return;

	for (tw = 1 ; tw < cols ; tw <<= 1)
		;
	for (th = 1 ; th < rows ; th <<= 1)
		;
	qglGetIntegerv (GL_MAX_TEXTURE_SIZE, &maxsize);
	if (maxsize > 0 && (tw > maxsize || th > maxsize))
		return;		// the client checks this and falls back to the original video

	GL_Bind (TEXNUM_CINEMATIC);
	if (tw != cin_tex_w || th != cin_tex_h)
	{
		qglTexImage2D (GL_TEXTURE_2D, 0, gl_tex_solid_format, tw, th, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
		cin_tex_w = tw;
		cin_tex_h = th;
		cin_last_serial = -1;
	}
	if (serial != cin_last_serial || rgba != cin_last_rgba)
	{
		qglTexSubImage2D (GL_TEXTURE_2D, 0, 0, 0, cols, rows, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
		cin_last_serial = serial;
		cin_last_rgba = rgba;
	}
	qglTexParameterf (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	qglTexParameterf (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

	s1 = (cols - 0.5f) / tw;
	t1 = (rows - 0.5f) / th;

	if ( ( gl_config.renderer == GL_RENDERER_MCD ) || ( gl_config.renderer & GL_RENDERER_RENDITION ) )
		qglDisable (GL_ALPHA_TEST);

	qglBegin (GL_QUADS);
	qglTexCoord2f (0.5f/tw, 0.5f/th);
	qglVertex2f (x, y);
	qglTexCoord2f (s1, 0.5f/th);
	qglVertex2f (x+w, y);
	qglTexCoord2f (s1, t1);
	qglVertex2f (x+w, y+h);
	qglTexCoord2f (0.5f/tw, t1);
	qglVertex2f (x, y+h);
	qglEnd ();

	if ( ( gl_config.renderer == GL_RENDERER_MCD ) || ( gl_config.renderer & GL_RENDERER_RENDITION ) )
		qglEnable (GL_ALPHA_TEST);
}

/*
=============
Draw_Cinematic

Uploads the cinematic frame at its full resolution (Draw_StretchRaw
squeezes it into 256x256 first, which throws away a fifth of the 320 wide
video), cross-faded with the next frame by frac, and draws it with linear
filtering.
=============
*/
void Draw_Cinematic (int x, int y, int w, int h, int cols, int rows, byte *data, byte *next, float frac)
{
	static unsigned	*image32;
	static int		image32size;
	int				tw, th, i, j, f;
	float			s1, t1;

	if (qglColorTableEXT || cols <= 0 || rows <= 0)
	{
		// paletted-texture path (old 3Dfx era): keep the original code
		Draw_StretchRaw (x, y, w, h, cols, rows, data);
		return;
	}

	for (tw = 1 ; tw < cols ; tw <<= 1)
		;
	for (th = 1 ; th < rows ; th <<= 1)
		;
	if (tw * th > image32size)
	{
		free (image32);
		image32 = malloc (tw * th * sizeof(*image32));
		image32size = image32 ? tw * th : 0;
		if (!image32)
			return;
	}

	f = (int)(frac * 256.0f + 0.5f);
	if (!next)
		f = 0;

	for (i=0 ; i<rows ; i++)
	{
		const byte	*s0 = data + i*cols;
		const byte	*s1p = next ? next + i*cols : s0;
		unsigned	*dest = image32 + i*tw;

		if (f == 0)
		{
			for (j=0 ; j<cols ; j++)
				dest[j] = r_rawpalette[s0[j]];
		}
		else
		{
			for (j=0 ; j<cols ; j++)
			{
				unsigned a = r_rawpalette[s0[j]], b = r_rawpalette[s1p[j]];

				dest[j] = (((((a & 0x00FF00FF) * (256 - f) + (b & 0x00FF00FF) * f) >> 8) & 0x00FF00FF)
						|  ((((a >> 8) & 0x00FF00FF) * (256 - f) + ((b >> 8) & 0x00FF00FF) * f) & 0xFF00FF00));
			}
		}
		// repeat the edge column into the padding so filtering doesn't bleed
		for ( ; j<tw ; j++)
			dest[j] = dest[cols-1];
	}
	for ( ; i<th ; i++)
		memcpy (image32 + i*tw, image32 + (rows-1)*tw, tw * sizeof(*image32));

	GL_Bind (0);
	qglTexImage2D (GL_TEXTURE_2D, 0, gl_tex_solid_format, tw, th, 0, GL_RGBA, GL_UNSIGNED_BYTE, image32);
	qglTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	qglTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

	// sample texel centres only, so nothing from the padding gets in
	s1 = (cols - 0.5f) / tw;
	t1 = (rows - 0.5f) / th;

	if ( ( gl_config.renderer == GL_RENDERER_MCD ) || ( gl_config.renderer & GL_RENDERER_RENDITION ) )
		qglDisable (GL_ALPHA_TEST);

	qglBegin (GL_QUADS);
	qglTexCoord2f (0.5f/tw, 0.5f/th);
	qglVertex2f (x, y);
	qglTexCoord2f (s1, 0.5f/th);
	qglVertex2f (x+w, y);
	qglTexCoord2f (s1, t1);
	qglVertex2f (x+w, y+h);
	qglTexCoord2f (0.5f/tw, t1);
	qglVertex2f (x, y+h);
	qglEnd ();

	if ( ( gl_config.renderer == GL_RENDERER_MCD ) || ( gl_config.renderer & GL_RENDERER_RENDITION ) )
		qglEnable (GL_ALPHA_TEST);
}

