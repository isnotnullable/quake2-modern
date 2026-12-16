/*
gl_measure.c: measure how this GPU rounds, for the software renderer

The software renderer's true-colour look (sw_texfilter 1, sw_lightcurve 1)
draws what OpenGL draws; to give exactly the same pixels it has to round
exactly as the GPU does, and that differs from one GPU and driver to the
next.  `gl_measure` draws a few test patterns into the back buffer, reads
them back and writes what it found to <gamedir>/gpumeasure/<GPU>.txt:

  modulate	texture x lightmap (unit 1 in GL_MODULATE, as the world's
			lightmaps are drawn): out[a][b] for every pair of 8-bit values
  vcolor	texture x vertex colour (GL_MODULATE with glColor, as models
			are lit): out[a][b], the colour given as b / 255.0f
  bilinear	a GL_LINEAR texture of two texels, lo and hi, sampled at 4096
			evenly spaced positions between their centres: the filtered
			value at each, for a few (lo, hi) pairs

Nothing else is drawn or changed; the next frame draws over the patterns.
*/

#include <ctype.h>
#include "gl_local.h"

void Sys_Mkdir (char *path);

#define TEXNUM_MEASURE	(TEXNUM_REFLECT + 8)

static void M_Upload (int texnum, int w, int h, const byte *rgba, GLenum filter)
{
	GL_Bind (texnum);
	qglTexImage2D (GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
	qglTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
	qglTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
	qglTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	qglTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

static void M_Ramp (byte *rgba, int n)
{
	int i;
	for (i=0 ; i<n ; i++)
	{
		rgba[i*4+0] = rgba[i*4+1] = rgba[i*4+2] = (byte)i;
		rgba[i*4+3] = 255;
	}
}

static void M_Read (int x, int y, int w, int h, byte *out)	// red channel, top row first
{
	byte	*rgb = malloc (w * h * 3);
	int		i, j;

	qglReadPixels (x, vid.height - y - h, w, h, GL_RGB, GL_UNSIGNED_BYTE, rgb);
	for (j=0 ; j<h ; j++)
		for (i=0 ; i<w ; i++)
			out[j*w + i] = rgb[((h - 1 - j) * w + i) * 3];
	free (rgb);
}

static void M_WriteTable (FILE *f, const char *name, const byte *t)
{
	int a, b;
	fprintf (f, "%s 256 256\n", name);
	for (a=0 ; a<256 ; a++)
	{
		for (b=0 ; b<256 ; b++)
			fprintf (f, b ? " %d" : "%d", t[b*256 + a]);
		fprintf (f, "\n");
	}
}

void GL_Measure_f (void)
{
	static const int	pairs[][2] = { {0, 255}, {255, 0}, {0, 1}, {100, 37}, {13, 200}, {254, 255} };
	byte		ramp[256*4], *tab, *line, two[2*4];
	char		name[MAX_OSPATH], gpu[64];
	const char	*r;
	FILE		*f;
	int			i, k, row, n;

	if (vid.width < 1024 || vid.height < 256)
	{
		ri.Con_Printf (PRINT_ALL, "gl_measure needs a window at least 1024x256\n");
		return;
	}

	qglViewport (0, 0, vid.width, vid.height);
	qglMatrixMode (GL_PROJECTION);
	qglLoadIdentity ();
	qglOrtho (0, vid.width, vid.height, 0, -99999, 99999);
	qglMatrixMode (GL_MODELVIEW);
	qglLoadIdentity ();
	qglDisable (GL_DEPTH_TEST);
	qglDisable (GL_CULL_FACE);
	qglDisable (GL_BLEND);
	qglDisable (GL_ALPHA_TEST);
	qglColor4f (1, 1, 1, 1);
	qglDrawBuffer (GL_BACK);
	qglReadBuffer (GL_BACK);

	tab = malloc (256 * 256);
	line = malloc (1024);

	// the GPU's name, for the file name
	r = (const char *)qglGetString (GL_RENDERER);
	for (i=0, n=0 ; r && r[i] && n < (int)sizeof(gpu) - 1 ; i++)
		gpu[n++] = isalnum ((byte)r[i]) ? r[i] : '_';
	gpu[n] = 0;
	Com_sprintf (name, sizeof(name), "%s/gpumeasure", ri.FS_Gamedir ());
	Sys_Mkdir (name);
	Com_sprintf (name, sizeof(name), "%s/gpumeasure/%s.txt", ri.FS_Gamedir (), gpu);
	f = fopen (name, "w");
	if (!f)
	{
		ri.Con_Printf (PRINT_ALL, "gl_measure: can't write %s\n", name);
		free (tab);
		free (line);
		return;
	}
	fprintf (f, "gpumeasure 1\nrenderer %s\nvendor %s\nversion %s\n",
		qglGetString (GL_RENDERER), qglGetString (GL_VENDOR), qglGetString (GL_VERSION));

	M_Ramp (ramp, 256);

	// texture x lightmap: unit 0 a ramp across (REPLACE), unit 1 a ramp down
	// (MODULATE), as the world is drawn
	if (qglSelectTextureSGIS || qglActiveTextureARB)
	{
		GL_EnableMultitexture (true);
		GL_SelectTexture (QGL_TEXTURE0);
		M_Upload (TEXNUM_MEASURE, 256, 1, ramp, GL_NEAREST);
		GL_TexEnv (GL_REPLACE);
		GL_SelectTexture (QGL_TEXTURE1);
		M_Upload (TEXNUM_MEASURE + 1, 1, 256, ramp, GL_NEAREST);
		GL_TexEnv (GL_MODULATE);
		qglBegin (GL_QUADS);
		qglMTexCoord2fSGIS (QGL_TEXTURE0, 0, 0);	qglMTexCoord2fSGIS (QGL_TEXTURE1, 0, 0);	qglVertex2f (0, 0);
		qglMTexCoord2fSGIS (QGL_TEXTURE0, 1, 0);	qglMTexCoord2fSGIS (QGL_TEXTURE1, 0, 0);	qglVertex2f (256, 0);
		qglMTexCoord2fSGIS (QGL_TEXTURE0, 1, 1);	qglMTexCoord2fSGIS (QGL_TEXTURE1, 0, 1);	qglVertex2f (256, 256);
		qglMTexCoord2fSGIS (QGL_TEXTURE0, 0, 1);	qglMTexCoord2fSGIS (QGL_TEXTURE1, 0, 1);	qglVertex2f (0, 256);
		qglEnd ();
		GL_EnableMultitexture (false);
		M_Read (0, 0, 256, 256, tab);
		M_WriteTable (f, "modulate", tab);
	}

	// texture x vertex colour, as models are lit
	GL_SelectTexture (QGL_TEXTURE0);
	M_Upload (TEXNUM_MEASURE, 256, 1, ramp, GL_NEAREST);
	GL_TexEnv (GL_MODULATE);
	qglBegin (GL_QUADS);
	for (k=0 ; k<256 ; k++)
	{
		qglColor4f (k / 255.0f, k / 255.0f, k / 255.0f, 1);
		qglTexCoord2f (0, 0);	qglVertex2f (0, k);
		qglTexCoord2f (1, 0);	qglVertex2f (256, k);
		qglTexCoord2f (1, 0);	qglVertex2f (256, k + 1);
		qglTexCoord2f (0, 0);	qglVertex2f (0, k + 1);
	}
	qglEnd ();
	qglColor4f (1, 1, 1, 1);
	GL_TexEnv (GL_REPLACE);
	M_Read (0, 0, 256, 256, tab);
	M_WriteTable (f, "vcolor", tab);

	// bilinear: two texels, sampled from the first texel's centre (s = 1/4)
	// to the second's (s = 3/4) in 4096 steps, 1024 pixels on each of 4 rows
	for (i=0 ; i<(int)(sizeof(pairs)/sizeof(pairs[0])) ; i++)
	{
		two[0] = two[1] = two[2] = (byte)pairs[i][0];
		two[4] = two[5] = two[6] = (byte)pairs[i][1];
		two[3] = two[7] = 255;
		M_Upload (TEXNUM_MEASURE + 2, 2, 1, two, GL_LINEAR);
		qglBegin (GL_QUADS);
		for (row=0 ; row<4 ; row++)
		{
			// pixel x of this row samples position (row*1024 + x + 1/2) / 4096
			// of the way from centre to centre
			float s0 = 0.25f + 0.5f * (row * 1024) / 4096.0f;
			float s1 = 0.25f + 0.5f * (row * 1024 + 1024) / 4096.0f;
			qglTexCoord2f (s0, 0.5f);	qglVertex2f (0, row);
			qglTexCoord2f (s1, 0.5f);	qglVertex2f (1024, row);
			qglTexCoord2f (s1, 0.5f);	qglVertex2f (1024, row + 1);
			qglTexCoord2f (s0, 0.5f);	qglVertex2f (0, row + 1);
		}
		qglEnd ();
		fprintf (f, "bilinear %d %d 4096\n", pairs[i][0], pairs[i][1]);
		for (row=0 ; row<4 ; row++)
		{
			M_Read (0, row, 1024, 1, line);
			for (k=0 ; k<1024 ; k++)
				fprintf (f, k ? " %d" : "%d", line[k]);
			fprintf (f, "\n");
		}
	}

	fclose (f);
	free (tab);
	free (line);
	ri.Con_Printf (PRINT_ALL, "gl_measure: wrote %s\n", name);
}
