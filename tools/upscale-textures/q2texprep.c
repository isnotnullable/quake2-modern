/*
q2texprep: prepares Quake II textures for AI upscaling and assembles the
results, for the r_upscaled option (see ref_shared/r_upscaled.h).

  q2texprep export <gamedir> <workdir> <outdir> [--pics]
      Reads the pak files in <gamedir> (e.g. G:\Games\q2modern\baseq2) and
      writes every wall texture (.wal), model and player skin, sprite frame
      and sky (and, with --pics, menu/HUD/console pics) as a plain RGB PNG
      to <workdir>/in/<name>.png, listed in <workdir>/manifest.txt.  Images
      that already have a result in <outdir> are skipped (resume).

  q2texprep wide-prep <conback.png> <canvas.png> <mask.png>
      For the widescreen console background: puts the (upscaled) 4:3
      conback in the middle of a 1024x576 (16:9) canvas and writes the mask
      of the two side strips for an AI inpainting model to fill.

  q2texprep wide-finish <filled.png> <conback.png> <out.png> [--ai-sides]
      Puts the full-resolution conback in the middle of a 16:9 image at its
      height and fills the sides with its own grain: patches from its outer
      band over each row's shading (no mirror image, no seam).  With
      --ai-sides, keeps the filled canvas's painted sides instead, matched
      to the original and blended at the seams.

  q2texprep finish <workdir> <outdir> [--grain <n>|--no-grain]
      Takes the 4x upscaled <workdir>/out/<name>.png, crops the padding,
      puts back the original transparency and writes
      <outdir>/<original path>.png, e.g. upscaled/textures/e1u1/floor1_1.png.

Only the original game files are used.  The results are derived from id
Software's data: keep them on your own machine, never commit or share them.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <errno.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#include <io.h>
#include <stdint.h>
#define MKDIR(p) _mkdir (p)
#else
#include <dirent.h>
#define MKDIR(p) mkdir (p, 0755)
#endif

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_TGA
#include "../../third_party/stb/stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../../third_party/stb/stb_image_write.h"

#define SCALE		4
#define WALL_PAD	16	// wrapped border so tiling textures have no seams
#define EDGE_PAD	8	// clamped border for everything else

typedef unsigned char byte;

/* ------------------------------------------------------------ pak files */

typedef struct
{
	char	name[56];
	int		pak;
	int		ofs, len;
} entry_t;

static entry_t	*entries;
static int		numentries;
static FILE		*paks[10];

static int LE32 (const byte *p)
{
	return p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned)p[3] << 24);
}

static void LowerCase (char *s)
{
	for ( ; *s ; s++)
		if (*s >= 'A' && *s <= 'Z')
			*s += 'a' - 'A';
}

static entry_t *FindEntry (const char *name)
{
	int		i;

	for (i = 0 ; i < numentries ; i++)
		if (!strcmp (entries[i].name, name))
			return &entries[i];
	return NULL;
}

// pak0..pak9, as the engine searches them: a later pak overrides an earlier one
static int OpenPaks (const char *gamedir)
{
	char	path[1024];
	byte	header[12], *dir;
	int		p, i, n, ofs, len, found = 0;

	for (p = 0 ; p < 10 ; p++)
	{
		snprintf (path, sizeof(path), "%s/pak%i.pak", gamedir, p);
		paks[p] = fopen (path, "rb");
		if (!paks[p])
			continue;
		if (fread (header, 1, 12, paks[p]) != 12 || memcmp (header, "PACK", 4))
		{
			fprintf (stderr, "%s is not a pak file\n", path);
			fclose (paks[p]);
			paks[p] = NULL;
			continue;
		}
		ofs = LE32 (header + 4);
		len = LE32 (header + 8);
		n = len / 64;
		dir = malloc (len);
		fseek (paks[p], ofs, SEEK_SET);
		if (!dir || fread (dir, 1, len, paks[p]) != (size_t)len)
		{
			fprintf (stderr, "%s: can't read the directory\n", path);
			exit (1);
		}
		entries = realloc (entries, (numentries + n) * sizeof(entry_t));
		for (i = 0 ; i < n ; i++)
		{
			char		name[57];
			entry_t		*e;

			memcpy (name, dir + i*64, 56);
			name[56] = 0;
			LowerCase (name);
			e = FindEntry (name);
			if (!e)
			{
				e = &entries[numentries++];
				strcpy (e->name, name);
			}
			e->pak = p;
			e->ofs = LE32 (dir + i*64 + 56);
			e->len = LE32 (dir + i*64 + 60);
		}
		free (dir);
		printf ("%s: %i files\n", path, n);
		found++;
	}
	return found;
}

static byte *ReadEntry (const entry_t *e)
{
	byte	*buf = malloc (e->len + 1);

	fseek (paks[e->pak], e->ofs, SEEK_SET);
	if (!buf || fread (buf, 1, e->len, paks[e->pak]) != (size_t)e->len)
	{
		fprintf (stderr, "can't read %s\n", e->name);
		free (buf);
		return NULL;
	}
	return buf;
}

/* ------------------------------------------------------------- images */

static byte	palette[768];

// 8-bit PCX as the engine reads it; returns indices, and the file's palette
static byte *DecodePCX (const byte *raw, int len, int *w, int *h, byte *pal)
{
	int		xmax, ymax, x, y, run, b;
	const byte *p, *end = raw + len;
	byte	*pic;

	if (len < 128 + 769 || raw[0] != 0x0a || raw[1] != 5 || raw[2] != 1 || raw[3] != 8)
		return NULL;
	xmax = raw[8] | (raw[9] << 8);
	ymax = raw[10] | (raw[11] << 8);
	if (xmax >= 640 || ymax >= 480)
		return NULL;
	*w = xmax + 1;
	*h = ymax + 1;
	pic = malloc (*w * *h);
	p = raw + 128;
	for (y = 0 ; y < *h ; y++)
	{
		byte	*row = pic + y * *w;

		for (x = 0 ; x < *w ; )
		{
			b = p < end ? *p++ : 0;
			run = 1;
			if ((b & 0xc0) == 0xc0)
			{
				run = b & 0x3f;
				b = p < end ? *p++ : 0;
			}
			while (run-- > 0 && x < *w)
				row[x++] = b;
		}
	}
	if (pal)
		memcpy (pal, raw + len - 768, 768);
	return pic;
}

// same as R_FloodFillSkin in the renderers: paint the background around a
// skin's UV islands with the neighbouring colours (index 0 is the "filled" colour)
static void FloodFillSkin (byte *skin, int w, int h)
{
	typedef struct { short x, y; } ff_t;
	enum { FIFO = 0x1000, MASK = FIFO - 1 };
	static ff_t	fifo[FIFO];
	byte		fillcolor = skin[0];
	int			inpt = 0, outpt = 0;

	if (fillcolor == 0 || fillcolor == 255)
		return;

	fifo[inpt].x = 0, fifo[inpt].y = 0;
	inpt = (inpt + 1) & MASK;
	while (outpt != inpt)
	{
		int		x = fifo[outpt].x, y = fifo[outpt].y;
		int		fdc = 0;
		byte	*pos = &skin[x + w*y];

		outpt = (outpt + 1) & MASK;
#define STEP(off, dx, dy) \
		{ if (pos[off] == fillcolor) { pos[off] = 255; fifo[inpt].x = x + (dx); fifo[inpt].y = y + (dy); inpt = (inpt + 1) & MASK; } \
		  else if (pos[off] != 255) fdc = pos[off]; }
		if (x > 0)		STEP (-1, -1, 0);
		if (x < w - 1)	STEP (1, 1, 0);
		if (y > 0)		STEP (-w, 0, -1);
		if (y < h - 1)	STEP (w, 0, 1);
#undef STEP
		skin[x + w*y] = fdc;
	}
}

// RGBA from palette indices; index 255 is transparent, as in the engine
static byte *Expand8 (const byte *pic, int w, int h, const byte *pal)
{
	byte	*rgba = malloc (w * h * 4);
	int		i;

	for (i = 0 ; i < w*h ; i++)
	{
		rgba[i*4+0] = pal[pic[i]*3+0];
		rgba[i*4+1] = pal[pic[i]*3+1];
		rgba[i*4+2] = pal[pic[i]*3+2];
		rgba[i*4+3] = pic[i] == 255 ? 0 : 255;
	}
	return rgba;
}

/*
Transparent pixels keep whatever colour index 255 has, which would bleed into
the edges when upscaled: give them the colour of the nearest opaque pixels.
*/
static void BleedColours (byte *rgba, int w, int h)
{
	byte	*known = malloc (w * h), *next = malloc (w * h);
	int		pass, x, y, i, any = 0, changed = 1;

	for (i = 0 ; i < w*h ; i++)
	{
		known[i] = rgba[i*4+3] != 0;
		if (!known[i])
			any = 1;
	}
	for (pass = 0 ; any && changed && pass < 64 ; pass++)
	{
		changed = 0;
		memcpy (next, known, w * h);
		for (y = 0 ; y < h ; y++)
			for (x = 0 ; x < w ; x++)
			{
				int		r = 0, g = 0, b = 0, n = 0, dx, dy;

				i = y*w + x;
				if (known[i])
					continue;
				for (dy = -1 ; dy <= 1 ; dy++)
					for (dx = -1 ; dx <= 1 ; dx++)
					{
						int		xx = x + dx, yy = y + dy, j;

						if (xx < 0 || yy < 0 || xx >= w || yy >= h)
							continue;
						j = yy*w + xx;
						if (!known[j])
							continue;
						r += rgba[j*4]; g += rgba[j*4+1]; b += rgba[j*4+2]; n++;
					}
				if (n)
				{
					rgba[i*4] = r / n; rgba[i*4+1] = g / n; rgba[i*4+2] = b / n;
					next[i] = 1;
					changed = 1;
				}
			}
		memcpy (known, next, w * h);
	}
	for (i = 0 ; i < w*h ; i++)
		if (!known[i])
			rgba[i*4] = rgba[i*4+1] = rgba[i*4+2] = 0;
	free (known);
	free (next);
}

/* --------------------------------------------------------------- files */

static void MakeDirs (const char *path)
{
	char	buf[1024], *s;

	snprintf (buf, sizeof(buf), "%s", path);
	for (s = buf + 1 ; *s ; s++)
		if (*s == '/' || *s == '\\')
		{
			char c = *s;
			*s = 0;
			MKDIR (buf);
			*s = c;
		}
}

static int FileExists (const char *path)
{
	struct stat st;
	return stat (path, &st) == 0;
}

// "textures/e1u1/floor1_1.wal" -> "<outdir>/textures/e1u1/floor1_1.png"
static void OutputPath (char *out, int size, const char *outdir, const char *name)
{
	const char	*dot = strrchr (name, '.');
	int			len = dot ? (int)(dot - name) : (int)strlen (name);

	snprintf (out, size, "%s/%.*s.png", outdir, len, name);
}

/*
Work file name for an image: its path with '/' as '~' and no extension
("textures~e1u1~floor1_1"), so a rerun never pairs a stale result with
another image.
*/
static void WorkName (char *out, int size, const char *name)
{
	const char	*dot = strrchr (name, '.');
	int			i, len = dot ? (int)(dot - name) : (int)strlen (name);

	if (len >= size)
		len = size - 1;
	for (i = 0 ; i < len ; i++)
		out[i] = name[i] == '/' ? '~' : name[i];
	out[len] = 0;
}

/* -------------------------------------------------------------- export */

enum { K_WALL, K_SKIN, K_SPRITE, K_SKY, K_PIC };

/*
Menu, HUD and console pics that are mostly text or pixel-exact shapes. AI
upscaling alone misspells or smears their text (the quit screen's credits
came out "Quako", "Doslgn"), breaks the HUD digits and the console font,
and invents detail on a few icons; checked one by one at 4x on the owner's
PC.  These still get the AI background, but every high-contrast pixel of
the original (text, digits, outlines) is drawn from the original itself,
smoothly scaled (Smooth4x), instead (see HybridPic).  A trailing '*' matches any ending.
*/
static const char *text_pics[] =
{
	"quit", "help", "inventory", "conchars", "loading", "pause", "areyousure",
	"num_*", "anum_*", "m_banner_*",
	"m_main_game*", "m_main_multiplayer*", "m_main_options*", "m_main_video*", "m_main_quit*",
	"backtile", "tag2", "ch1", "ch2", "ch3",
	"w_bfg", "w_chaingun", "w_railgun", "i_powerscreen", "i_powershield", "k_powercube",
	NULL
};

// "pics/quit.pcx" -> true if it is in text_pics
static int TextPic (const char *name)
{
	char		base[64];
	const char	*dot;
	int			i, len;

	if (strncmp (name, "pics/", 5))
		return 0;
	name += 5;
	dot = strrchr (name, '.');
	len = dot ? (int)(dot - name) : (int)strlen (name);
	if (len >= (int)sizeof(base))
		return 0;
	memcpy (base, name, len);
	base[len] = 0;
	for (i = 0 ; text_pics[i] ; i++)
	{
		const char	*p = text_pics[i];
		int			plen = (int)strlen (p);

		if (p[plen-1] == '*' ? !strncmp (base, p, plen-1) : !strcmp (base, p))
			return 1;
	}
	return 0;
}
/*
Wall textures and model skins with lettering or numbers: signs, exit and
level-end boards, alarm, grate and computer panels with labels, stencilled
crates, doors and train cars, the number tiles, and the rocket and bomb
markings.  Found by looking at every wall and skin of the game.  Like
text_pics they keep the AI's surface, but their text and other
high-contrast pixels come from the smoothly scaled original, and they get
no grain, which would speckle the letters.  '*' matches any run of
characters (directories too).  Names have no extension.
*/
/*
Signs that are mostly lettering, some of it embossed or dim (base1's
"INSTALLATION" came out misspelt from the AI even after the mix): these
are the original, smoothly scaled, with no AI at all.
*/
static const char *text_signs[] =
{
	"textures/*/exit1", "textures/e1u1/kcsign4", "textures/e1u1/basemap",
	"textures/e1u1/endsign*", "textures/e1u2/endsign1_*",
	"textures/e1u3/jsign*", "textures/e1u3/exitsin*", "textures/e1u3/sign3_*", "textures/e1u3/location",
	"textures/e2u2/sign1_*", "textures/e3u3/labsign*", "textures/e3u2/lsign1_*", "textures/e3u3/sign1",
	"textures/e3u3/sign2", "textures/test/num_*",
	NULL
};

static const char *text_textures[] =
{
	// panels with labels
	"textures/*/alarm?", "textures/*/+?cgrate1_*", "textures/*/+?cgrate2_*", "textures/*/+?cgrate3_*",
	"textures/*/comp3_*", "textures/*/comp5_*", "textures/*/+?comp10_*", "textures/*/rcomp1_4",
	"textures/*/mont1_*", "textures/*/mont3_*",
	// stencilled boxes, doors, cars
	"textures/*/box1_5", "textures/*/box3_*", "textures/*/box4_2", "textures/*/wbox3_*",
	"textures/*/crate1_*", "textures/*/crate2_*",
	"textures/*/jaildr2_*", "textures/*/mindr1_1", "textures/*/hvy_dr3_2", "textures/*/hvy_dr4_1",
	"textures/*/subdr?_*", "textures/*/fusedr2", "textures/*/elev_dr1", "textures/*/doorfc1_3",
	"textures/*/doorfc1_4", "textures/*/pdor1_2",
	"textures/*/train1_1", "textures/*/train1_8", "textures/*/tram02_2", "textures/*/tram02_3",
	"textures/*/station1", "textures/*/station5", "textures/*/metal11_3", "textures/*/metal11_4",
	"textures/*/bmetal11_*",
	// signatures, graffiti, posters
	"textures/*/timpod2", "textures/*/timpod9", "textures/*/ggrat5_*", "textures/*/ggrat6_2",
	"textures/*/powr21_2", "textures/*/window6_1", "textures/e3u1/doom", "textures/e2u3/ourpic7_1",
	// weapon markings
	"models/objects/rocket/skin", "models/objects/bomb/skin",
	NULL
};

/*
Images where the AI's version reads worse than the original even with the
fixes below, from a side-by-side review of the owner's set: HUD icons where
it invents content (armor and key icons, the commander's head), the space
sky's faint stars and asteroids, and the rocket explosion's skin.  These
keep the original: export skips them and removes an earlier upscale.  Warp
liquids (water, lava, slime) are found by their SURF_WARP flag instead.
'*' matches any run of characters.  Names have no extension.
*/
static const char *keep_original[] =
{
	"pics/k_comhead", "pics/i_combatarmor", "pics/i_bodyarmor", "pics/i_jacketarmor",
	"pics/k_security", "pics/k_bluekey", "pics/k_redkey", "pics/p_bandolier", "pics/i_help",
	"env/space1*", "models/objects/r_explode/*",
	NULL
};

static int Glob (const char *p, const char *s)
{
	if (*p == '*')
	{
		for ( ; ; s++)
		{
			if (Glob (p + 1, s))
				return 1;
			if (!*s)
				return 0;
		}
	}
	if (!*p)
		return !*s;
	return *s && (*p == '?' || *p == *s) && Glob (p + 1, s + 1);
}

// true if name, without its extension, matches a pattern in list
static int InList (const char **list, const char *name)
{
	char		base[256];
	const char	*dot = strrchr (name, '.');
	int			i, len = dot ? (int)(dot - name) : (int)strlen (name);

	if (len >= (int)sizeof(base))
		return 0;
	memcpy (base, name, len);
	base[len] = 0;
	for (i = 0 ; list[i] ; i++)
		if (Glob (list[i], base))
			return 1;
	return 0;
}

// "env/space1ft.tga" -> true if it is in keep_original
static int KeepOriginal (const char *name)
{
	return InList (keep_original, name);
}

// "textures/e1u1/exit1.wal" -> 2 if it is in text_signs, 1 if in text_textures
static int TextTexture (const char *name)
{
	return InList (text_signs, name) ? 2 : InList (text_textures, name);
}

static const char *kindnames[] = { "wall", "skin", "sprite", "sky", "pic" };

static int Kind (const char *name, int pics)
{
	int		len = (int)strlen (name);
	const char *ext = len > 4 ? name + len - 4 : "";

	if (!strncmp (name, "textures/", 9) && !strcmp (ext, ".wal"))
		return K_WALL;
	if ((!strncmp (name, "models/", 7) || !strncmp (name, "players/", 8)) && !strcmp (ext, ".pcx"))
		return K_SKIN;
	if (!strncmp (name, "sprites/", 8) && !strcmp (ext, ".pcx"))
		return K_SPRITE;
	if (!strncmp (name, "env/", 4) && !strcmp (ext, ".tga"))
		return K_SKY;
	if (pics && !strncmp (name, "pics/", 5) && !strcmp (ext, ".pcx")
		&& strcmp (name, "pics/colormap.pcx"))
		return K_PIC;
	return -1;
}

// decodes one game image to RGBA at its original size
static byte *LoadOriginal (const entry_t *e, int kind, int *w, int *h)
{
	byte	*raw = ReadEntry (e), *pic, *rgba = NULL, pal[768];
	int		comp;

	if (!raw)
		return NULL;
	if (kind == K_WALL)
	{
		// miptex_t: name[32], width, height, offsets[4], ...
		if (e->len >= 100)
		{
			int		ofs = LE32 (raw + 40);

			*w = LE32 (raw + 32);
			*h = LE32 (raw + 36);
			if (*w > 0 && *h > 0 && *w <= 1024 && *h <= 1024 && ofs + *w * *h <= e->len)
				rgba = Expand8 (raw + ofs, *w, *h, palette);
		}
	}
	else if (kind == K_SKY)
	{
		pic = stbi_load_from_memory (raw, e->len, w, h, &comp, 4);
		if (pic)
		{
			rgba = malloc (*w * *h * 4);
			memcpy (rgba, pic, *w * *h * 4);
			stbi_image_free (pic);
		}
	}
	else
	{
		pic = DecodePCX (raw, e->len, w, h, pal);
		if (pic)
		{
			if (kind == K_SKIN)
				FloodFillSkin (pic, *w, *h);
			rgba = Expand8 (pic, *w, *h, pal);
			free (pic);
		}
	}
	free (raw);
	return rgba;
}

/* ------------------------------------------------- skin UV islands */

/*
Model skins are islands of texture on a gutter, usually black.  Real-ESRGAN
blends the gutter into the island edges, so every skin came out 12-21%
darker in a 3-pixel band along its seams.  The model's own texture
coordinates (tris.md2) say which pixels the model uses: export paints the
rest with the colours of the nearest used pixels before upscaling, so the
seams see their own colours.  (The game never samples the gutter.)
*/

#define SKIN_MARGIN		0.4f	// pixel centres this close outside a triangle count as used

static int LE16 (const byte *p)
{
	return (short)(p[0] | (p[1] << 8));
}

static void FillTriangle (byte *mask, int w, int h, const float *v)
{
	float	minx = v[0], maxx = v[0], miny = v[1], maxy = v[1];
	int		x, y, i;
	float	area = (v[2]-v[0])*(v[5]-v[1]) - (v[4]-v[0])*(v[3]-v[1]);

	for (i = 1 ; i < 3 ; i++)
	{
		if (v[i*2] < minx) minx = v[i*2];
		if (v[i*2] > maxx) maxx = v[i*2];
		if (v[i*2+1] < miny) miny = v[i*2+1];
		if (v[i*2+1] > maxy) maxy = v[i*2+1];
	}
	for (y = (int)floorf (miny) - 1 ; y <= (int)ceilf (maxy) + 1 ; y++)
		for (x = (int)floorf (minx) - 1 ; x <= (int)ceilf (maxx) + 1 ; x++)
		{
			float	px = x + 0.5f, py = y + 0.5f, e[3], d = SKIN_MARGIN;
			int		inside = 1;

			if (x < 0 || y < 0 || x >= w || y >= h)
				continue;
			// distance outside each edge, with the margin; a degenerate
			// triangle (a line) still marks its line
			for (i = 0 ; i < 3 ; i++)
			{
				const float	*a = v + i*2, *b = v + ((i+1)%3)*2;
				float		ex = b[0] - a[0], ey = b[1] - a[1];
				float		len = sqrtf (ex*ex + ey*ey);

				if (len < 1e-4f)
				{
					e[i] = 0;
					continue;
				}
				e[i] = (ex * (py - a[1]) - ey * (px - a[0])) / len;
				if (area < 0)
					e[i] = -e[i];
				if (e[i] < -d)
					inside = 0;
			}
			if (inside)
				mask[y*w + x] = 1;
		}
}

// marks the pixels of a skin that a model's triangles use; 0 if none found
static int SkinCoverage (const char *skinname, byte *mask, int w, int h)
{
	char	md2[64];
	const char *slash;
	int		i, found = 0;

	memset (mask, 0, w * h);
	for (i = 0 ; i < numentries ; i++)
	{
		const entry_t	*e = &entries[i];
		int		len = (int)strlen (e->name), j, uses = 0;
		byte	*raw;

		if (len < 4 || strcmp (e->name + len - 4, ".md2"))
			continue;
		raw = ReadEntry (e);
		if (!raw || e->len < 68 || memcmp (raw, "IDP2", 4))
		{
			free (raw);
			continue;
		}
		{
			int	sw = LE32 (raw + 8), sh = LE32 (raw + 12);
			int	nskins = LE32 (raw + 20), nst = LE32 (raw + 28), ntris = LE32 (raw + 32);
			int	oskins = LE32 (raw + 44), ost = LE32 (raw + 48), otris = LE32 (raw + 52);

			for (j = 0 ; j < nskins && oskins + (j+1)*64 <= e->len ; j++)
				if (!strncmp ((char *)raw + oskins + j*64, skinname, 64))
					uses = 1;
			// player skins aren't listed: they go with their folder's model
			if (!uses && !strncmp (skinname, "players/", 8) && (slash = strrchr (skinname, '/')))
			{
				int		dir = (int)(slash - skinname) + 1;
				int		weapon = !strcmp (slash + 1, "weapon.pcx");

				snprintf (md2, sizeof(md2), "%.*s%s", dir, skinname, weapon ? "weapon.md2" : "tris.md2");
				uses = !strcmp (e->name, md2);
			}
			if (uses && sw > 0 && sh > 0 && ost + nst*4 <= e->len && otris + ntris*12 <= e->len)
				for (j = 0 ; j < ntris ; j++)
				{
					const byte	*t = raw + otris + j*12 + 6;
					float		v[6];
					int			k, bad = 0;

					for (k = 0 ; k < 3 ; k++)
					{
						int	st = LE16 (t + k*2);
						if (st < 0 || st >= nst)
							bad = 1;
						else
						{
							v[k*2] = LE16 (raw + ost + st*4) * (float)w / sw;
							v[k*2+1] = LE16 (raw + ost + st*4 + 2) * (float)h / sh;
						}
					}
					if (!bad)
					{
						FillTriangle (mask, w, h, v);
						found = 1;
					}
				}
		}
		free (raw);
	}
	return found;
}

// paints the gutter of a skin with its islands' edge colours
static int PadSkinIslands (const char *name, byte *rgba, int w, int h)
{
	byte	*mask;
	int		i, used = 0;

	if (w <= 0 || h <= 0)
		return 0;
	mask = malloc ((size_t)w * h);
	if (SkinCoverage (name, mask, w, h))
		for (i = 0 ; i < w*h ; i++)
			used += mask[i];
	// nothing found, or the whole skin is used: leave it as it is
	if (!used || used > w*h * 97 / 100)
	{
		printf ("%s: %s, not padded\n", name, used ? "UV islands cover all of it" : "no model uses it");
		free (mask);
		return 0;
	}
	for (i = 0 ; i < w*h ; i++)
		if (!mask[i])
			rgba[i*4+3] = 0;
	BleedColours (rgba, w, h);
	for (i = 0 ; i < w*h ; i++)
		rgba[i*4+3] = 255;
	free (mask);
	return 1;
}

// water, lava and slime: the warp effect makes upscaled detail look busier
static int WarpWall (const entry_t *e)
{
	byte	*raw = ReadEntry (e);
	int		warp = 0;

	// miptex_t: name[32], width, height, offsets[4], animname[32], flags
	if (raw && e->len >= 100)
		warp = (LE32 (raw + 88) & 8) != 0;		// SURF_WARP
	free (raw);
	return warp;
}

static int	export_redo;	// export --redo: also the images that already have a result

static int Export (const char *gamedir, const char *workdir, const char *outdir, int pics)
{
	char	path[1024], work[256];
	FILE	*manifest;
	entry_t	*e;
	byte	*raw, *pic;
	int		i, n = 0, skipped = 0, kept = 0, removed = 0, padskins = 0, redo = 0, w, h;

	if (!OpenPaks (gamedir))
	{
		fprintf (stderr, "no pak files in %s\n", gamedir);
		return 1;
	}
	e = FindEntry ("pics/colormap.pcx");
	if (!e || !(raw = ReadEntry (e)) || !(pic = DecodePCX (raw, e->len, &w, &h, palette)))
	{
		fprintf (stderr, "pics/colormap.pcx not found: is %s a Quake II baseq2 folder?\n", gamedir);
		return 1;
	}
	free (pic);
	free (raw);

	snprintf (path, sizeof(path), "%s/in/", workdir);
	MakeDirs (path);
	snprintf (path, sizeof(path), "%s/out/", workdir);
	MakeDirs (path);
	snprintf (path, sizeof(path), "%s/manifest.txt", workdir);
	manifest = fopen (path, "w");
	if (!manifest)
	{
		fprintf (stderr, "can't write %s\n", path);
		return 1;
	}

	for (i = 0 ; i < numentries ; i++)
	{
		int		kind = Kind (entries[i].name, pics);
		int		pad, pw, ph, x, y, hasalpha = 0;
		byte	*rgba, *padded;

		if (kind < 0)
			continue;
		OutputPath (path, sizeof(path), outdir, entries[i].name);
		if (KeepOriginal (entries[i].name) || (kind == K_WALL && WarpWall (&entries[i])))
		{
			if (FileExists (path) && !remove (path))
				removed++;
			kept++;
			continue;
		}
		if (!export_redo && FileExists (path))
		{
			skipped++;
			continue;
		}
		rgba = LoadOriginal (&entries[i], kind, &w, &h);
		if (!rgba)
		{
			fprintf (stderr, "skipping %s: can't decode it\n", entries[i].name);
			continue;
		}
		for (x = 0 ; x < w*h ; x++)
			if (rgba[x*4+3] != 255)
				hasalpha = 1;
		if (kind == K_SKIN && PadSkinIslands (entries[i].name, rgba, w, h))
			padskins++;
		else if (hasalpha)
			BleedColours (rgba, w, h);

		// border: wrapped for tiling wall textures, clamped for the rest
		pad = kind == K_WALL ? WALL_PAD : EDGE_PAD;
		pw = w + 2*pad;
		ph = h + 2*pad;
		padded = malloc (pw * ph * 3);
		for (y = 0 ; y < ph ; y++)
			for (x = 0 ; x < pw ; x++)
			{
				int		sx = x - pad, sy = y - pad;
				byte	*s, *d = padded + (y*pw + x)*3;

				if (kind == K_WALL)
				{
					sx = ((sx % w) + w) % w;
					sy = ((sy % h) + h) % h;
				}
				else
				{
					sx = sx < 0 ? 0 : sx >= w ? w - 1 : sx;
					sy = sy < 0 ? 0 : sy >= h ? h - 1 : sy;
				}
				s = rgba + (sy*w + sx)*4;
				d[0] = s[0]; d[1] = s[1]; d[2] = s[2];
			}

		WorkName (work, sizeof(work), entries[i].name);
		snprintf (path, sizeof(path), "%s/in/%s.png", workdir, work);
		{
			// a different input than last time (e.g. a newer q2texprep pads
			// skins): Real-ESRGAN's earlier result for it is stale
			int		ow, oh, oc;
			byte	*old = stbi_load (path, &ow, &oh, &oc, 3);

			if (old && (ow != pw || oh != ph || memcmp (old, padded, pw * ph * 3)))
			{
				char	out[1024];

				snprintf (out, sizeof(out), "%s/out/%s.png", workdir, work);
				if (FileExists (out) && !remove (out))
					redo++;
			}
			if (old)
				stbi_image_free (old);
		}
		if (!stbi_write_png (path, pw, ph, 3, padded, pw * 3))
		{
			fprintf (stderr, "can't write %s\n", path);
			return 1;
		}
		fprintf (manifest, "%s %i %i %i %s\n", kindnames[kind], w, h, pad, entries[i].name);
		n++;
		free (padded);
		free (rgba);
	}
	fclose (manifest);
	printf ("%i images to upscale, %i already done, %i kept original", n, skipped, kept);
	if (padskins)
		printf (", %i skins with padded UV islands", padskins);
	if (redo)
		printf (", %i changed since their last upscale", redo);
	if (removed)
		printf (" (%i earlier upscales removed)", removed);
	printf ("\n");

	// finish reads the originals again for their transparency
	snprintf (path, sizeof(path), "%s/gamedir.txt", workdir);
	manifest = fopen (path, "w");
	if (manifest)
	{
		fprintf (manifest, "%s\n", gamedir);
		fclose (manifest);
	}
	return 0;
}


/* ------------------------------------------------- text-safe hybrid */

/*
Smooth4x: Lanczos-3 at 4x, on premultiplied alpha (transparent pixels'
colour never bleeds in), clamped at the edges.  Used for text and outlines
in menu and HUD pics.  It used to be Scale4x (EPX twice), which kept every
glyph exact but drew the font's pixel stair steps 4x as big; the owner found
that looked bad next to the smooth AI plates and in the console.  This is
the original drawn sharp and smooth, with the same letters.
*/
#ifndef M_PI
#define M_PI	3.14159265358979323846
#endif

static double Lanczos3 (double x)
{
	if (x < 0) x = -x;
	if (x < 1e-8) return 1;
	if (x >= 3) return 0;
	return 3 * sin (M_PI * x) * sin (M_PI * x / 3) / (M_PI * M_PI * x * x);
}

static byte *Smooth4x (const byte *in, int w, int h)
{
	int		W = w*4, H = h*4, x, y, i, c;
	double	wt[4][6];
	double	*tmp = malloc (sizeof(double) * W * h * 4);	// premultiplied, horizontal pass
	byte	*out = malloc (W * H * 4);

	// the 4 phases share their 6 taps' weights
	for (i = 0 ; i < 4 ; i++)
	{
		double	f = (i + 0.5) / 4 - 0.5, sum = 0;
		int		k;

		f -= floor (f);
		for (k = 0 ; k < 6 ; k++)
			sum += wt[i][k] = Lanczos3 (k - 2 - f);
		for (k = 0 ; k < 6 ; k++)
			wt[i][k] /= sum;
	}
	for (y = 0 ; y < h ; y++)
		for (x = 0 ; x < W ; x++)
		{
			int		ph = x & 3, base = (int)floor ((x + 0.5) / 4 - 0.5) - 2, k;
			double	acc[4] = {0, 0, 0, 0};

			for (k = 0 ; k < 6 ; k++)
			{
				int			sx = base + k;
				const byte	*p;
				double		a;

				sx = sx < 0 ? 0 : sx >= w ? w - 1 : sx;
				p = in + (y*w + sx)*4;
				a = p[3] / 255.0;
				for (c = 0 ; c < 3 ; c++)
					acc[c] += wt[ph][k] * p[c] * a;
				acc[3] += wt[ph][k] * p[3];
			}
			memcpy (tmp + (y*W + x)*4, acc, sizeof(acc));
		}
	for (y = 0 ; y < H ; y++)
	{
		int		ph = y & 3, base = (int)floor ((y + 0.5) / 4 - 0.5) - 2;

		for (x = 0 ; x < W ; x++)
		{
			double	acc[4] = {0, 0, 0, 0}, a;
			int		k;

			for (k = 0 ; k < 6 ; k++)
			{
				int	sy = base + k;

				sy = sy < 0 ? 0 : sy >= h ? h - 1 : sy;
				for (c = 0 ; c < 4 ; c++)
					acc[c] += wt[ph][k] * tmp[(sy*W + x)*4 + c];
			}
			a = acc[3] < 0 ? 0 : acc[3] > 255 ? 255 : acc[3];
			for (c = 0 ; c < 3 ; c++)
			{
				// un-premultiply; where alpha is ~0 the colour doesn't show
				double v = a > 0.5 ? acc[c] * 255.0 / a : 0;
				out[(y*W + x)*4 + c] = v < 0 ? 0 : v > 255 ? 255 : (byte)(v + 0.5);
			}
			out[(y*W + x)*4 + 3] = (byte)(a + 0.5);
		}
	}
	free (tmp);
	return out;
}

static int Luma (const byte *p)
{
	return (p[0]*77 + p[1]*150 + p[2]*29) >> 8;
}

#define HYBRID_ERR		32	// AI block average this far from the original: AI changed it
#define HYBRID_EDGE		48	// luma step that counts as text or an outline in text pics
#define HYBRID_FAINT	20	// fainter luma step: counts where many of them cluster...
#define HYBRID_WIN		3	// ...within this radius (a 7x7 window)...
#define HYBRID_DENSE	8	// ...at least this many: a run of small or dim lettering

/*
Menu and HUD pics: the AI upscale (final, w*4 x h*4 RGBA) keeps its
painted background, but where it no longer matches the original -- its
4x4 block averages differ from the original pixel -- and, in text pics,
on every high-contrast pixel of the original, the original smoothly
scaled (Smooth4x) is used, blended over a pixel.  The result's glyphs are
the original's.  Alpha always comes from Smooth4x, which smooths the
cut-out's stair steps.  Returns the share of pixels taken from Smooth4x.
*/
/*
The console and menu font (pics/conchars) is 8x8 pixel glyphs, which every
mix with the AI left smeared or rounded, and smooth scaling alone left soft.
Instead each glyph is scaled on its own (no bleeding in from its
neighbours in the sheet) and its edge is sharpened back: the smoothly
scaled coverage goes through a steep curve around 50%, so strokes keep the
original's shapes, with clean anti-aliased outlines and rounded steps
instead of blocks or blur.  Colours come from the smooth scale.  No AI.
*/
#define FONT_CELL		8
#define FONT_EDGE		0.18	// coverage range of the edge ramp

static void FontOutline (byte *final, const byte *orig, int w, int h)
{
	byte	cell[FONT_CELL*FONT_CELL*4];
	int		cx, cy, x, y, W = w*SCALE;

	for (cy = 0 ; cy + FONT_CELL <= h ; cy += FONT_CELL)
		for (cx = 0 ; cx + FONT_CELL <= w ; cx += FONT_CELL)
		{
			byte	*up;

			for (y = 0 ; y < FONT_CELL ; y++)
				memcpy (cell + y*FONT_CELL*4, orig + ((cy + y)*w + cx)*4, FONT_CELL*4);
			up = Smooth4x (cell, FONT_CELL, FONT_CELL);
			for (y = 0 ; y < FONT_CELL*SCALE ; y++)
				for (x = 0 ; x < FONT_CELL*SCALE ; x++)
				{
					const byte	*s = up + (y*FONT_CELL*SCALE + x)*4;
					byte		*d = final + ((cy*SCALE + y)*W + cx*SCALE + x)*4;
					double		t = (s[3] / 255.0 - 0.5) / FONT_EDGE + 0.5;

					t = t < 0 ? 0 : t > 1 ? 1 : t;
					t = t*t*(3 - 2*t);
					memcpy (d, s, 3);
					d[3] = (byte)(t * 255 + 0.5);
				}
			free (up);
		}
}

static double HybridPic (byte *final, const byte *orig, int w, int h, int textpic)
{
	byte	*s4 = Smooth4x (orig, w, h);
	byte	*mask = calloc (w * h, 1), *grown = calloc (w * h, 1);
	int		W = w*SCALE, H = h*SCALE, x, y, c, n = 0;

	for (y = 0 ; y < h ; y++)
		for (x = 0 ; x < w ; x++)
		{
			const byte	*o = orig + (y*w + x)*4;
			int			sum[3] = {0, 0, 0}, xx, yy, err = 0;

			if (!o[3])
				continue;
			for (yy = 0 ; yy < SCALE ; yy++)
				for (xx = 0 ; xx < SCALE ; xx++)
					for (c = 0 ; c < 3 ; c++)
						sum[c] += final[((y*SCALE + yy)*W + x*SCALE + xx)*4 + c];
			for (c = 0 ; c < 3 ; c++)
			{
				int	d = sum[c] / (SCALE*SCALE) - o[c];
				if (d < 0) d = -d;
				if (d > err) err = d;
			}
			if (err > HYBRID_ERR)
				mask[y*w + x] = 1;
			if (textpic)
				for (yy = -1 ; yy <= 1 ; yy++)
					for (xx = -1 ; xx <= 1 ; xx++)
					{
						int	nx = x + xx, ny = y + yy, d;
						const byte *q;

						if (nx < 0 || ny < 0 || nx >= w || ny >= h)
							continue;
						q = orig + (ny*w + nx)*4;
						d = Luma (o) - Luma (q);
						if (!q[3] || d > HYBRID_EDGE || d < -HYBRID_EDGE)
							mask[y*w + x] = 1;
					}
		}
	/*
	Small or dim lettering (the help screen's "U.S. MARINE", the far end of
	"SECRETS") has steps under HYBRID_EDGE, and the AI garbles it while
	keeping its average colour.  In text pics, any 7x7 window dense with
	fainter steps is treated as text: the whole of it is drawn with Smooth4x.
	*/
	if (textpic)
	{
		byte	*faint = calloc (w * h, 1);
		int		xx, yy;

		for (y = 0 ; y < h ; y++)
			for (x = 0 ; x < w ; x++)
			{
				const byte	*o = orig + (y*w + x)*4;

				if (!o[3])
					continue;
				if (x + 1 < w && abs (Luma (o) - Luma (o + 4)) > HYBRID_FAINT)
					faint[y*w + x] = 1;
				if (y + 1 < h && abs (Luma (o) - Luma (o + w*4)) > HYBRID_FAINT)
					faint[y*w + x] = 1;
			}
		for (y = 0 ; y < h ; y++)
			for (x = 0 ; x < w ; x++)
			{
				int		count = 0;

				for (yy = -HYBRID_WIN ; yy <= HYBRID_WIN ; yy++)
					for (xx = -HYBRID_WIN ; xx <= HYBRID_WIN ; xx++)
					{
						int nx = x + xx, ny = y + yy;
						if (nx >= 0 && ny >= 0 && nx < w && ny < h)
							count += faint[ny*w + nx];
					}
				if (count >= HYBRID_DENSE && orig[(y*w + x)*4 + 3])
					mask[y*w + x] = 1;
			}
		free (faint);
	}

	// one pixel of margin around each masked pixel
	for (y = 0 ; y < h ; y++)
		for (x = 0 ; x < w ; x++)
		{
			int	xx, yy;

			for (yy = -1 ; yy <= 1 && !grown[y*w + x] ; yy++)
				for (xx = -1 ; xx <= 1 ; xx++)
				{
					int nx = x + xx, ny = y + yy;
					if (nx >= 0 && ny >= 0 && nx < w && ny < h && mask[ny*w + nx])
					{
						grown[y*w + x] = 1;
						break;
					}
				}
		}

	for (y = 0 ; y < H ; y++)
		for (x = 0 ; x < W ; x++)
		{
			// mask weight, bilinear between original pixel centres
			double	fx = (x + 0.5) / SCALE - 0.5, fy = (y + 0.5) / SCALE - 0.5, a, ax, ay;
			int		x0, y0, x1, y1;
			byte	*d = final + (y*W + x)*4;
			const byte *s = s4 + (y*W + x)*4;

			if (fx < 0) fx = 0;
			if (fy < 0) fy = 0;
			x0 = (int)fx; y0 = (int)fy;
			x1 = x0 + 1 < w ? x0 + 1 : w - 1;
			y1 = y0 + 1 < h ? y0 + 1 : h - 1;
			ax = fx - x0; ay = fy - y0;
			a = (grown[y0*w + x0] * (1 - ax) + grown[y0*w + x1] * ax) * (1 - ay)
			  + (grown[y1*w + x0] * (1 - ax) + grown[y1*w + x1] * ax) * ay;
			if (a > 0.5)
				n++;
			for (c = 0 ; c < 3 ; c++)
				d[c] = (byte)(s[c] * a + d[c] * (1 - a) + 0.5);
			d[3] = s[3];
		}
	free (s4);
	free (mask);
	free (grown);
	return (double)n / (W * H);
}

/* -------------------------------------------------------------- finish */

/* ------------------------------------------------- contrast restore */

#define MIN_STD_RATIO	0.7		// downscaled AI must keep this much of the original's contrast
#define BACKPROJECT_PASSES	3

// std of luma over opaque pixels; with scale > 1, of scale x scale block averages
static double LumaStd (const byte *rgba, int w, int h, int scale)
{
	double	sum = 0, sum2 = 0;
	int		n = 0, x, y, i, j;

	for (y = 0 ; y < h ; y++)
		for (x = 0 ; x < w ; x++)
		{
			double	l = 0;

			for (j = 0 ; j < scale ; j++)
				for (i = 0 ; i < scale ; i++)
				{
					const byte *p = rgba + ((y*scale + j) * w*scale + x*scale + i) * 4;
					l += 0.299*p[0] + 0.587*p[1] + 0.114*p[2];
				}
			l /= scale * scale;
			if (!rgba[((y*scale) * w*scale + x*scale) * 4 + 3])
				continue;
			sum += l;
			sum2 += l * l;
			n++;
		}
	if (n < 2)
		return 0;
	sum /= n;
	sum2 = sum2 / n - sum * sum;
	return sum2 > 0 ? sqrt (sum2) : 0;
}

/*
Real-ESRGAN reads fine dither (diamond plate, rust, the console's grain) as
noise and smooths it away: a few percent of the walls come out with a
fifth of their contrast.  Back-projection puts the lost detail back without
giving up the upscale: shrink the result to the original size, take the
difference from the original, grow that bilinearly and add it.  A few
passes make the result shrink back to (almost) exactly the original, so it
keeps the original's grain at its scale and the AI's sharper edges above it.
Returns the contrast ratio afterwards.
*/
static double ChromaStd (const byte *rgba, int w, int h, int scale);

// chroma: only the colour of the difference is added back, not its brightness
static double BackProject2 (byte *final, const byte *orig, int w, int h, int wrap, int chroma)
{
	int		pass, x, y, c, i, j, W = w*SCALE;
	float	*res = malloc (w * h * 3 * sizeof(float));

	for (pass = 0 ; pass < BACKPROJECT_PASSES ; pass++)
	{
		for (y = 0 ; y < h ; y++)
			for (x = 0 ; x < w ; x++)
				for (c = 0 ; c < 3 ; c++)
				{
					int		sum = 0;

					for (j = 0 ; j < SCALE ; j++)
						for (i = 0 ; i < SCALE ; i++)
							sum += final[((y*SCALE + j) * W + x*SCALE + i) * 4 + c];
					res[(y*w + x)*3 + c] = orig[(y*w + x)*4 + c] - (float)sum / (SCALE*SCALE);
				}
		if (chroma)
			for (i = 0 ; i < w*h ; i++)
			{
				float	*r = res + i*3, l = 0.299f*r[0] + 0.587f*r[1] + 0.114f*r[2];

				r[0] -= l; r[1] -= l; r[2] -= l;
			}
		for (y = 0 ; y < h*SCALE ; y++)
			for (x = 0 ; x < W ; x++)
			{
				float	fx = (x + 0.5f) / SCALE - 0.5f, fy = (y + 0.5f) / SCALE - 0.5f;
				int		x0 = (int)floorf (fx), y0 = (int)floorf (fy), x1, y1;
				float	ax = fx - x0, ay = fy - y0;
				byte	*d = final + (y*W + x)*4;

				if (wrap)
				{
					x1 = (x0 + 1) % w; y1 = (y0 + 1) % h;
					x0 = (x0 + w) % w; y0 = (y0 + h) % h;
				}
				else
				{
					x1 = x0 + 1 >= w ? w - 1 : x0 + 1; y1 = y0 + 1 >= h ? h - 1 : y0 + 1;
					x0 = x0 < 0 ? 0 : x0; y0 = y0 < 0 ? 0 : y0;
				}
				for (c = 0 ; c < 3 ; c++)
				{
					float	r = (1-ay) * ((1-ax) * res[(y0*w + x0)*3 + c] + ax * res[(y0*w + x1)*3 + c])
							  + ay * ((1-ax) * res[(y1*w + x0)*3 + c] + ax * res[(y1*w + x1)*3 + c]);
					int		v = (int)floorf (d[c] + r + 0.5f);

					d[c] = v < 0 ? 0 : v > 255 ? 255 : v;
				}
			}
	}
	free (res);
	if (chroma)
		return ChromaStd (final, w, h, SCALE) / ChromaStd (orig, w, h, 1);
	return LumaStd (final, w, h, SCALE) / LumaStd (orig, w, h, 1);
}

static double BackProject (byte *final, const byte *orig, int w, int h, int wrap)
{
	return BackProject2 (final, orig, w, h, wrap, 0);
}

/*
The spread of colour (Cb and Cr together) at the original size.  The AI
models wash out the original's speckles of colour (blue-grey flecks on brown
rust, grnx2_3) even where the brightness survives, so walls and skins that
keep under MIN_STD_RATIO of the original's get the colour back-projected.
*/
static double ChromaStd (const byte *rgba, int w, int h, int scale)
{
	double	s[2] = {0, 0}, s2[2] = {0, 0};
	int		n = 0, x, y, i, j, k;

	for (y = 0 ; y < h ; y++)
		for (x = 0 ; x < w ; x++)
		{
			double	cb = 0, cr = 0;

			if (!rgba[((y*scale) * w*scale + x*scale) * 4 + 3])
				continue;
			for (j = 0 ; j < scale ; j++)
				for (i = 0 ; i < scale ; i++)
				{
					const byte *p = rgba + ((y*scale + j) * w*scale + x*scale + i) * 4;

					cb += -0.169*p[0] - 0.331*p[1] + 0.5*p[2];
					cr += 0.5*p[0] - 0.419*p[1] - 0.081*p[2];
				}
			cb /= scale * scale;
			cr /= scale * scale;
			s[0] += cb; s2[0] += cb*cb;
			s[1] += cr; s2[1] += cr*cr;
			n++;
		}
	if (n < 2)
		return 0;
	for (k = 0 ; k < 2 ; k++)
	{
		s[k] /= n;
		s2[k] = s2[k] / n - s[k]*s[k];
	}
	return sqrt ((s2[0] > 0 ? s2[0] : 0) + (s2[1] > 0 ? s2[1] : 0));
}

/* ------------------------------------------------------- fine grain */

/*
Real-ESRGAN makes plain surfaces cleaner than id drew them: painted metal,
grips and panels come out smooth and plasticky.  Bringing the original's own
pixels back would only be blocky at 4x, so finish synthesises grit at the
full resolution and adds it to plain surfaces:

* where: the original's local detail (luma minus its 3x3 median; the median
  of its size over 5x5) is measured.  Plain areas (under GRAIN_FLAT) get
  the full amount, busy ones (markings, panel patterns, dither the contrast
  restore already brought back; over GRAIN_BUSY) get none, so detail stays
  clean and only the plastic look goes;
* how much: GRAIN_LEVELS x the strength (--grain, default 1), less what the
  result already has there;
* texture: noise at the upscaled resolution, softened by a [1 2 1] blur to
  a fine, 2-3 pixel grit, the same every run (seeded from the name) and
  seamless on tiling walls (wrapped);
* colour: added in proportion to each channel, so a red panel gets red
  grit, not grey; on skins only inside the UV islands.

(A first version scaled grit with the original's own grain; on the owner's
railgun that put it all on the busy barrel markings and none on the plain
metal, the opposite of what was wanted.)
*/

#define GRAIN_STRENGTH	1.0		// default; finish --grain <n> scales it (0 = none)
#define GRAIN_LEVELS	4.0		// grit on plain surfaces, luma levels (std) at strength 1
#define GRAIN_FLAT		3.0		// original's local detail below this: plain, full grit
#define GRAIN_BUSY		10.0	// above this: busy detail, no grit

static double	grain_strength = GRAIN_STRENGTH;

// finish options (upscale-textures.ps1 -Gui / -Preview)
static const char	*ai_dir = "out";	// the AI's outputs under the work folder
#define MAX_AI_MAP	16
static const char	*ai_map_glob[MAX_AI_MAP], *ai_map_dir[MAX_AI_MAP];	// --ai-dir-for: per kind of art
static int			ai_map_count;
static int			out_scale = SCALE;	// 4, or 2: area-averaged down
static double		sharpen_amount;		// unsharp mask on the AI surface, 0 = off
static int			text_safe = 1;		// 0: AI everywhere, even on lettering
static int			restore_contrast = 1;	// 0: no contrast check

static unsigned GrainHash (const char *name)
{
	unsigned	h = 2166136261u;

	while (*name)
		h = (h ^ (byte)*name++) * 16777619u;
	return h ? h : 1;
}

static float LumaF (const byte *p)
{
	return 0.299f*p[0] + 0.587f*p[1] + 0.114f*p[2];
}

// returns the mean added amplitude, in luma levels
static double AddGrain (byte *final, const byte *orig, int w, int h, int wrap, const char *name, const byte *used)
{
	int		W = w*SCALE, H = h*SCALE, x, y, i, j, c;
	float	*lo = malloc (w * h * sizeof(float)), *amp = malloc (w * h * sizeof(float));
	float	*lf = malloc (W * H * sizeof(float)), *noise = malloc (W * H * sizeof(float));
	float	*tmp = malloc (W * H * sizeof(float));
	unsigned seed = GrainHash (name);
	double	sum = 0, sum2 = 0, added = 0;

#define WX(v, n) (wrap ? (((v) % (n)) + (n)) % (n) : ((v) < 0 ? 0 : (v) >= (n) ? (n) - 1 : (v)))
	for (i = 0 ; i < w*h ; i++)
		lo[i] = LumaF (orig + i*4);
	// original's grain: high-pass, then local RMS
	for (y = 0 ; y < h ; y++)
		for (x = 0 ; x < w ; x++)
		{
			float	win[9], t;
			int		n = 0, a, b;

			// minus the 3x3 median: a line or edge stays out of its
			// neighbours' residual, only the line's own pixels have one
			for (j = -1 ; j <= 1 ; j++)
				for (i = -1 ; i <= 1 ; i++)
					win[n++] = lo[WX(y+j, h)*w + WX(x+i, w)];
			for (a = 1 ; a < n ; a++)
				for (b = a ; b > 0 && win[b-1] > win[b] ; b--)
				{
					t = win[b]; win[b] = win[b-1]; win[b-1] = t;
				}
			amp[y*w + x] = lo[y*w + x] - win[4];
		}
	/*
	local grain: the median of |high-pass| over 5x5, scaled to an RMS
	(x 1.4826).  Edges of markings, letters and panel lines are a minority
	of any window, so the median ignores them; only grain everywhere in the
	window counts, and drawn detail gets no noise.
	*/
	for (y = 0 ; y < h ; y++)
		for (x = 0 ; x < w ; x++)
		{
			float	win[25], t;
			int		n = 0, a, b;

			for (j = -2 ; j <= 2 ; j++)
				for (i = -2 ; i <= 2 ; i++)
					win[n++] = fabsf (amp[WX(y+j, h)*w + WX(x+i, w)]);
			for (a = 1 ; a < n ; a++)
				for (b = a ; b > 0 && win[b-1] > win[b] ; b--)
				{
					t = win[b]; win[b] = win[b-1]; win[b-1] = t;
				}
			tmp[y*w + x] = win[n/2] * 1.4826f;
		}
	memcpy (amp, tmp, w * h * sizeof(float));

	// what the result still has, per original pixel: high-pass at full
	// resolution (minus a 5x5 average), RMS over the 4x4 block
	for (i = 0 ; i < W*H ; i++)
		lf[i] = LumaF (final + i*4);
	for (y = 0 ; y < h ; y++)
		for (x = 0 ; x < w ; x++)
		{
			float	e = 0, t;
			int		xx, yy;

			for (yy = 0 ; yy < SCALE ; yy++)
				for (xx = 0 ; xx < SCALE ; xx++)
				{
					int		X = x*SCALE + xx, Y = y*SCALE + yy;
					float	m = 0, v;

					for (j = -2 ; j <= 2 ; j++)
						for (i = -2 ; i <= 2 ; i++)
							m += lf[WX(Y+j, H)*W + WX(X+i, W)];
					v = lf[Y*W + X] - m / 25;
					e += v * v;
				}
			e = sqrtf (e / (SCALE*SCALE));
			{
				// busy detail (markings, dither the contrast restore
				// already brought back) gets none; plain surfaces get the
				// full amount
				float	a = amp[y*w + x], flat;

				flat = a <= GRAIN_FLAT ? 1 : a >= GRAIN_BUSY ? 0
					: (GRAIN_BUSY - a) / (GRAIN_BUSY - GRAIN_FLAT);
				t = used && !used[y*w + x] ? 0 : (float)(GRAIN_LEVELS * grain_strength * flat);
			}
			tmp[y*w + x] = t > e ? sqrtf (t*t - e*e) : 0;
		}
	memcpy (amp, tmp, w * h * sizeof(float));

	// fine noise at full resolution, softened, unit std
	for (i = 0 ; i < W*H ; i++)
	{
		float	v = 0;

		for (j = 0 ; j < 3 ; j++)
		{
			seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
			v += (seed & 0xffff) / 65535.0f - 0.5f;
		}
		tmp[i] = v;
	}
	for (y = 0 ; y < H ; y++)
		for (x = 0 ; x < W ; x++)
		{
			float	v = 0;

			for (j = -1 ; j <= 1 ; j++)
				for (i = -1 ; i <= 1 ; i++)
					v += tmp[WX(y+j, H)*W + WX(x+i, W)] * (2 - abs (i)) * (2 - abs (j));
			noise[y*W + x] = v;
			sum += v;
			sum2 += v * v;
		}
	sum /= W*H;
	sum2 = sqrt (sum2 / (W*H) - sum*sum);
	if (sum2 <= 0)
		sum2 = 1;

	for (y = 0 ; y < H ; y++)
		for (x = 0 ; x < W ; x++)
		{
			// amplitude, bilinear between original pixel centres
			float	fx = (x + 0.5f) / SCALE - 0.5f, fy = (y + 0.5f) / SCALE - 0.5f;
			int		x0 = (int)floorf (fx), y0 = (int)floorf (fy);
			float	ax = fx - x0, ay = fy - y0, a, d, l;
			int		x1 = WX(x0+1, w), y1 = WX(y0+1, h);
			byte	*p = final + (y*W + x)*4;

			x0 = WX(x0, w); y0 = WX(y0, h);
			a = (1-ay) * ((1-ax) * amp[y0*w + x0] + ax * amp[y0*w + x1])
			  + ay * ((1-ax) * amp[y1*w + x0] + ax * amp[y1*w + x1]);
			d = (float)((noise[y*W + x] - sum) / sum2) * a;
			l = lf[y*W + x];
			added += a;
			for (c = 0 ; c < 3 ; c++)
			{
				int	v = (int)floorf (p[c] + d * (p[c] + 4) / (l + 4) + 0.5f);
				p[c] = v < 0 ? 0 : v > 255 ? 255 : v;
			}
		}
#undef WX
	free (lo); free (amp); free (lf); free (noise); free (tmp);
	return added / (W*H);
}

/*
Unsharp mask on the colour (3x3-tap Gaussian, sigma about 1 texel at 4x),
for the -Sharpen option: the AI's surface can come out soft.
*/
static void Sharpen (byte *img, int w, int h, double amount)
{
	static const int	k[5] = {1, 4, 6, 4, 1};	// binomial, sum 16
	float	*tmp = malloc (sizeof(float) * w * h * 3), *blur = malloc (sizeof(float) * w * h * 3);
	int		x, y, c, i;

	for (y = 0 ; y < h ; y++)
		for (x = 0 ; x < w ; x++)
			for (c = 0 ; c < 3 ; c++)
			{
				float	sum = 0;

				for (i = -2 ; i <= 2 ; i++)
				{
					int		xx = x + i < 0 ? 0 : x + i >= w ? w - 1 : x + i;

					sum += k[i+2] * img[(y*w + xx)*4 + c];
				}
				tmp[(y*w + x)*3 + c] = sum / 16;
			}
	for (y = 0 ; y < h ; y++)
		for (x = 0 ; x < w ; x++)
			for (c = 0 ; c < 3 ; c++)
			{
				float	sum = 0;

				for (i = -2 ; i <= 2 ; i++)
				{
					int		yy = y + i < 0 ? 0 : y + i >= h ? h - 1 : y + i;

					sum += k[i+2] * tmp[(yy*w + x)*3 + c];
				}
				blur[(y*w + x)*3 + c] = sum / 16;
			}
	for (i = 0 ; i < w * h ; i++)
		for (c = 0 ; c < 3 ; c++)
		{
			double	v = img[i*4 + c] + amount * (img[i*4 + c] - blur[i*3 + c]);

			img[i*4 + c] = v < 0 ? 0 : v > 255 ? 255 : (byte)(v + 0.5);
		}
	free (tmp);
	free (blur);
}

/*
-Scale 2: each 2x2 block averaged (colour weighted by alpha), in place.
*/
static void HalveScale (byte *img, int w, int h)
{
	int		x, y, c, W = w / 2, H = h / 2;

	for (y = 0 ; y < H ; y++)
		for (x = 0 ; x < W ; x++)
		{
			const byte	*p[4];
			byte		*d = img + (y*W + x)*4;
			int			a = 0, i;
			double		col[3] = {0, 0, 0};

			p[0] = img + ((2*y)*w + 2*x)*4;
			p[1] = p[0] + 4;
			p[2] = p[0] + w*4;
			p[3] = p[2] + 4;
			for (i = 0 ; i < 4 ; i++)
			{
				a += p[i][3];
				for (c = 0 ; c < 3 ; c++)
					col[c] += p[i][c] * (p[i][3] + 1);
			}
			{
				int		wsum = a + 4;
				byte	out[4];

				for (c = 0 ; c < 3 ; c++)
					out[c] = (byte)(col[c] / wsum + 0.5);
				out[3] = (byte)((a + 2) / 4);
				memcpy (d, out, 4);
			}
		}
}

/*
fit <png> <height>: scales a full-screen pic (the console background) to the
desktop's height, for -ConsoleSize desktop.  Lanczos, on premultiplied alpha.
*/
static int Fit (const char *path, int height)
{
	int		w, h, comp, W, x, y, c;
	byte	*in = stbi_load (path, &w, &h, &comp, 4), *out;
	double	*tmp;

	if (!in)
	{
		fprintf (stderr, "can't read %s\n", path);
		return 1;
	}
	if (height <= 0 || height == h)
	{
		stbi_image_free (in);
		return 0;
	}
	W = (int)((double)w * height / h + 0.5);
	tmp = malloc (sizeof(double) * W * h * 4);
	out = malloc (W * height * 4);
	// horizontal, then vertical; the kernel widens when shrinking
	for (y = 0 ; y < h ; y++)
		for (x = 0 ; x < W ; x++)
		{
			double	sx = (x + 0.5) * w / W - 0.5, sc = W < w ? (double)W / w : 1, acc[4] = {0, 0, 0, 0}, sum = 0;
			int		k, lo = (int)floor (sx - 3 / sc), hi = (int)ceil (sx + 3 / sc);

			for (k = lo ; k <= hi ; k++)
			{
				int			kk = k < 0 ? 0 : k >= w ? w - 1 : k;
				double		wt = Lanczos3 ((k - sx) * sc);
				const byte	*p = in + (y*w + kk)*4;

				for (c = 0 ; c < 3 ; c++)
					acc[c] += wt * p[c] * p[3] / 255.0;
				acc[3] += wt * p[3];
				sum += wt;
			}
			for (c = 0 ; c < 4 ; c++)
				tmp[(y*W + x)*4 + c] = acc[c] / sum;
		}
	for (y = 0 ; y < height ; y++)
		for (x = 0 ; x < W ; x++)
		{
			double	sy = (y + 0.5) * h / height - 0.5, sc = height < h ? (double)height / h : 1, acc[4] = {0, 0, 0, 0}, sum = 0;
			int		k, lo = (int)floor (sy - 3 / sc), hi = (int)ceil (sy + 3 / sc);
			byte	*d = out + (y*W + x)*4;

			for (k = lo ; k <= hi ; k++)
			{
				int		kk = k < 0 ? 0 : k >= h ? h - 1 : k;
				double	wt = Lanczos3 ((k - sy) * sc);

				for (c = 0 ; c < 4 ; c++)
					acc[c] += wt * tmp[(kk*W + x)*4 + c];
				sum += wt;
			}
			for (c = 0 ; c < 4 ; c++)
				acc[c] /= sum;
			acc[3] = acc[3] < 0 ? 0 : acc[3] > 255 ? 255 : acc[3];
			for (c = 0 ; c < 3 ; c++)
			{
				double	v = acc[3] > 0.5 ? acc[c] * 255 / acc[3] : 0;

				d[c] = v < 0 ? 0 : v > 255 ? 255 : (byte)(v + 0.5);
			}
			d[3] = (byte)(acc[3] + 0.5);
		}
	if (!stbi_write_png (path, W, height, 4, out, W*4))
	{
		fprintf (stderr, "can't write %s\n", path);
		return 1;
	}
	printf ("%s: %ix%i\n", path, W, height);
	stbi_image_free (in);
	free (tmp);
	free (out);
	return 0;
}

/*
smooth <indir> <outdir>: every PNG of indir at 4x, smoothly scaled (Smooth4x),
in place of the AI's outputs: the -Model lanczos choice, no AI at all.
*/
static int SmoothDir (const char *indir, const char *outdir)
{
	char	path[1024];
	int		n = 0;
#ifdef _WIN32
	struct _finddata_t	fd;
	intptr_t			hnd;

	snprintf (path, sizeof(path), "%s/*.png", indir);
	hnd = _findfirst (path, &fd);
	if (hnd == -1)
		return 1;
	do
	{
		const char	*fname = fd.name;
#else
	DIR				*dir = opendir (indir);
	struct dirent	*de;

	if (!dir)
		return 1;
	while ((de = readdir (dir)))
	{
		const char	*fname = de->d_name;
		int			len = (int)strlen (fname);

		if (len < 5 || strcmp (fname + len - 4, ".png"))
			continue;
#endif
		{
			int		w, h, comp;
			byte	*in, *up;

			snprintf (path, sizeof(path), "%s/%s", indir, fname);
			in = stbi_load (path, &w, &h, &comp, 4);
			if (!in)
				continue;
			up = Smooth4x (in, w, h);
			snprintf (path, sizeof(path), "%s/%s", outdir, fname);
			MakeDirs (path);
			if (stbi_write_png (path, w*SCALE, h*SCALE, 4, up, w*SCALE*4))
				n++;
			free (up);
			stbi_image_free (in);
		}
#ifdef _WIN32
	} while (_findnext (hnd, &fd) == 0);
	_findclose (hnd);
#else
	}
	closedir (dir);
#endif
	printf ("%i images smoothly scaled into %s\n", n, outdir);
	return 0;
}

/*
originals <workdir> <outdir>: the original of every image in the manifest,
as PNG, for the preview page's "before".
*/
static int Originals (const char *workdir, const char *outdir)
{
	char	path[1024], line[1024], gamedir[1024], name[256], kind[16];
	FILE	*f;
	int		n = 0;

	snprintf (path, sizeof(path), "%s/gamedir.txt", workdir);
	f = fopen (path, "r");
	if (!f || !fgets (gamedir, sizeof(gamedir), f))
	{
		fprintf (stderr, "%s missing: run export first\n", path);
		return 1;
	}
	gamedir[strcspn (gamedir, "\r\n")] = 0;
	fclose (f);
	if (!OpenPaks (gamedir))
		return 1;
	{
		entry_t	*e = FindEntry ("pics/colormap.pcx");
		byte	*raw, *pic;
		int		w, h;

		if (!e || !(raw = ReadEntry (e)) || !(pic = DecodePCX (raw, e->len, &w, &h, palette)))
			return 1;
		free (pic);
		free (raw);
	}
	snprintf (path, sizeof(path), "%s/manifest.txt", workdir);
	f = fopen (path, "r");
	if (!f)
		return 1;
	while (fgets (line, sizeof(line), f))
	{
		int		w, h, pad, k;
		entry_t	*e;
		byte	*orig;

		if (sscanf (line, "%15s %d %d %d %255s", kind, &w, &h, &pad, name) != 5)
			continue;
		for (k = 0 ; k < 5 && strcmp (kindnames[k], kind) ; k++)
			;
		if (k == 5 || !(e = FindEntry (name)) || !(orig = LoadOriginal (e, k, &w, &h)))
			continue;
		OutputPath (path, sizeof(path), outdir, name);
		MakeDirs (path);
		if (stbi_write_png (path, w, h, 4, orig, w*4))
			n++;
		free (orig);
	}
	fclose (f);
	printf ("%i originals written to %s\n", n, outdir);
	return 0;
}

static int Finish (const char *workdir, const char *outdir, int grain)
{
	char	path[1024], line[1024], gamedir[1024], name[256], kind[16], work[256];
	FILE	*manifest, *f;
	int		w, h, pad, done = 0, missing = 0, restored = 0, kept = 0, grained = 0, colourfixed = 0;
	double	grainsum = 0;

	snprintf (path, sizeof(path), "%s/gamedir.txt", workdir);
	f = fopen (path, "r");
	if (!f || !fgets (gamedir, sizeof(gamedir), f))
	{
		fprintf (stderr, "%s missing: run export first\n", path);
		return 1;
	}
	gamedir[strcspn (gamedir, "\r\n")] = 0;
	fclose (f);
	if (!OpenPaks (gamedir))
		return 1;
	{
		entry_t *e = FindEntry ("pics/colormap.pcx");
		byte	*raw, *pic;

		if (!e || !(raw = ReadEntry (e)) || !(pic = DecodePCX (raw, e->len, &w, &h, palette)))
			return 1;
		free (pic);
		free (raw);
	}

	snprintf (path, sizeof(path), "%s/manifest.txt", workdir);
	manifest = fopen (path, "r");
	if (!manifest)
	{
		fprintf (stderr, "%s missing: run export first\n", path);
		return 1;
	}
	while (fgets (line, sizeof(line), manifest))
	{
		int		uw, uh, comp, k, x, y, ow, oh, texttex;
		double	gain[3];
		byte	*up, *orig, *final;
		entry_t	*e;

		if (sscanf (line, "%15s %d %d %d %255s", kind, &w, &h, &pad, name) != 5)
			continue;
		WorkName (work, sizeof(work), name);
		{
			const char	*dir = ai_dir;
			char		base[256];
			int			m, bl = (int)(strrchr (name, '.') ? strrchr (name, '.') - name : (int)strlen (name));

			if (bl >= (int)sizeof(base))
				bl = sizeof(base) - 1;
			memcpy (base, name, bl);
			base[bl] = 0;
			for (m = 0 ; m < ai_map_count ; m++)
				if (Glob (ai_map_glob[m], base))
				{
					dir = ai_map_dir[m];
					break;
				}
			snprintf (path, sizeof(path), "%s/%s/%s.png", workdir, dir, work);
		}
		up = stbi_load (path, &uw, &uh, &comp, 3);
		if (!up)
		{
			missing++;
			continue;
		}
		if (uw != (w + 2*pad) * SCALE || uh != (h + 2*pad) * SCALE)
		{
			fprintf (stderr, "%s: %ix%i, expected %ix%i: skipped\n", path, uw, uh,
				(w + 2*pad) * SCALE, (h + 2*pad) * SCALE);
			stbi_image_free (up);
			continue;
		}

		// the original again, for its transparency
		e = FindEntry (name);
		for (k = 0 ; kindnames[k] && strcmp (kindnames[k], kind) ; k++)
			;
		orig = e ? LoadOriginal (e, k, &ow, &oh) : NULL;
		if (!orig || ow != w || oh != h)
		{
			fprintf (stderr, "%s: original changed or missing: skipped\n", name);
			free (orig);
			stbi_image_free (up);
			continue;
		}

		/*
		Real-ESRGAN comes out a little darker than its input (10-15%,
		more in channels with little in them), so scale each channel to
		keep the original's mean over the opaque pixels.
		*/
		{
			double	osum[3] = {0, 0, 0}, usum[3] = {0, 0, 0};
			int		c;

			for (y = 0 ; y < h*SCALE ; y++)
				for (x = 0 ; x < w*SCALE ; x++)
				{
					byte	*o = orig + ((y / SCALE) * w + x / SCALE) * 4;
					byte	*s = up + ((y + pad*SCALE) * uw + x + pad*SCALE) * 3;

					if (!o[3])
						continue;
					for (c = 0 ; c < 3 ; c++)
					{
						osum[c] += o[c];
						usum[c] += s[c];
					}
				}
			for (c = 0 ; c < 3 ; c++)
			{
				gain[c] = usum[c] > 0 ? osum[c] / usum[c] : 1.0;
				if (gain[c] < 0.5)
					gain[c] = 0.5;
				if (gain[c] > 2.0)
					gain[c] = 2.0;
			}
		}

		final = malloc (w*SCALE * h*SCALE * 4);
		for (y = 0 ; y < h*SCALE ; y++)
			for (x = 0 ; x < w*SCALE ; x++)
			{
				byte	*s = up + ((y + pad*SCALE) * uw + x + pad*SCALE) * 3;
				byte	*d = final + (y * w*SCALE + x) * 4;
				int		c;

				for (c = 0 ; c < 3 ; c++)
				{
					int		v = (int)(s[c] * gain[c] + 0.5);
					d[c] = v > 255 ? 255 : v;
				}
				// cut-outs stay as crisp as the original's
				d[3] = orig[((y / SCALE) * w + x / SCALE) * 4 + 3];
			}

		texttex = text_safe && (k == K_WALL || k == K_SKIN) ? TextTexture (name) : 0;
		if (sharpen_amount > 0 && !texttex && !(k == K_PIC && text_safe && TextPic (name)))
			Sharpen (final, w*SCALE, h*SCALE, sharpen_amount);
		if (!text_safe)
			;
		else if (k == K_PIC && !strcmp (name, "pics/conchars.pcx"))
		{
			FontOutline (final, orig, w, h);
			printf ("%s: original glyphs with sharpened outlines (font)\n", name);
		}
		else if (texttex == 2)
		{
			byte	*s4 = Smooth4x (orig, w, h);

			for (y = 0 ; y < h*SCALE ; y++)
				for (x = 0 ; x < w*SCALE ; x++)
				{
					memcpy (final + (y*w*SCALE + x)*4, s4 + (y*w*SCALE + x)*4, 3);
				}
			free (s4);
			printf ("%s: original, smoothly scaled (sign)\n", name);
		}
		else if (k == K_PIC || texttex)
		{
			int		textpic = texttex || TextPic (name);
			double	share = HybridPic (final, orig, w, h, textpic);

			if (textpic || share > 0.02)
				printf ("%s: %.0f%% text-safe%s\n", name, share * 100,
					texttex ? " (text texture)" : textpic ? " (text pic)" : "");
		}

		OutputPath (path, sizeof(path), outdir, name);
		{
			double	ostd = LumaStd (orig, w, h, 1), ratio;

			ratio = ostd > 2 ? LumaStd (final, w, h, SCALE) / ostd : 1;
			if (restore_contrast && ratio < MIN_STD_RATIO)
			{
				double	after = BackProject (final, orig, w, h, k == K_WALL);

				printf ("%s: contrast %.2fx, restored to %.2fx%s\n", name, ratio, after,
					after < MIN_STD_RATIO ? ": keeping the original" : "");
				restored++;
				if (after < MIN_STD_RATIO)
				{
					if (FileExists (path))
						remove (path);
					kept++;
					free (final);
					free (orig);
					stbi_image_free (up);
					continue;
				}
			}
		}
		if (restore_contrast && (k == K_WALL || k == K_SKIN) && !texttex)
		{
			double	oc = ChromaStd (orig, w, h, 1), ratio;

			ratio = oc > 3 ? ChromaStd (final, w, h, SCALE) / oc : 1;
			if (ratio < MIN_STD_RATIO)
			{
				double	after = BackProject2 (final, orig, w, h, k == K_WALL, 1);

				printf ("%s: colour %.2fx, restored to %.2fx\n", name, ratio, after);
				colourfixed++;
			}
		}
		if (grain && (k == K_WALL || k == K_SKIN) && !texttex)
		{
			byte	*used = NULL;

			// skins: none in the gutter between UV islands
			if (k == K_SKIN)
			{
				used = malloc (w * h);
				if (!SkinCoverage (name, used, w, h))
				{
					free (used);
					used = NULL;
				}
			}
			grainsum += AddGrain (final, orig, w, h, k == K_WALL, name, used);
			free (used);
			grained++;
		}
		MakeDirs (path);
		if (out_scale != SCALE)
			HalveScale (final, w*SCALE, h*SCALE);
		if (!stbi_write_png (path, w*out_scale, h*out_scale, 4, final, w*out_scale*4))
			fprintf (stderr, "can't write %s\n", path);
		else
			done++;
		free (final);
		free (orig);
		stbi_image_free (up);
	}
	fclose (manifest);
	printf ("%i upscaled textures written to %s", done, outdir);
	if (restored)
		printf (", %i had their contrast restored", restored);
	if (colourfixed)
		printf (", %i their colour", colourfixed);
	if (kept)
		printf (", %i kept the original", kept);
	if (grained)
		printf (", fine grain added to %i (%.1f levels on average)", grained, grainsum / grained);
	if (missing)
		printf (", %i not upscaled yet", missing);
	printf ("\n");
	return missing ? 2 : 0;
}


/* ------------------------------------------------- widescreen console */

#define WIDE_W		1024		// canvas for the inpainting model (16:9,
#define WIDE_H		576			// multiples of 64 for Stable Diffusion 1.5)
#define WIDE_OVERLAP	16		// mask reaches this far into the original
#define WIDE_FEATHER	48		// seam blend width at full resolution

// RGBA resize: area average when shrinking, bilinear when growing
static byte *Resize (const byte *in, int iw, int ih, int ow, int oh)
{
	byte	*out = malloc (ow * oh * 4);
	int		x, y, c;
	double	sx = (double)iw / ow, sy = (double)ih / oh;

	for (y = 0 ; y < oh ; y++)
		for (x = 0 ; x < ow ; x++)
		{
			byte	*d = out + (y*ow + x)*4;

			if (sx > 1 || sy > 1)
			{
				int		x0 = (int)(x * sx), x1 = (int)((x + 1) * sx);
				int		y0 = (int)(y * sy), y1 = (int)((y + 1) * sy);
				double	sum[4] = {0, 0, 0, 0};
				int		n = 0, xx, yy;

				if (x1 <= x0) x1 = x0 + 1;
				if (y1 <= y0) y1 = y0 + 1;
				if (x1 > iw) x1 = iw;
				if (y1 > ih) y1 = ih;
				for (yy = y0 ; yy < y1 ; yy++)
					for (xx = x0 ; xx < x1 ; xx++, n++)
						for (c = 0 ; c < 4 ; c++)
							sum[c] += in[(yy*iw + xx)*4 + c];
				for (c = 0 ; c < 4 ; c++)
					d[c] = (byte)(sum[c] / n + 0.5);
			}
			else
			{
				double	fx = (x + 0.5) * sx - 0.5, fy = (y + 0.5) * sy - 0.5;
				int		x0, y0, x1, y1;
				double	ax, ay;

				if (fx < 0) fx = 0;
				if (fy < 0) fy = 0;
				x0 = (int)fx; y0 = (int)fy;
				x1 = x0 + 1 < iw ? x0 + 1 : iw - 1;
				y1 = y0 + 1 < ih ? y0 + 1 : ih - 1;
				ax = fx - x0; ay = fy - y0;
				for (c = 0 ; c < 4 ; c++)
				{
					double	t = in[(y0*iw + x0)*4 + c] * (1 - ax) + in[(y0*iw + x1)*4 + c] * ax;
					double	b = in[(y1*iw + x0)*4 + c] * (1 - ax) + in[(y1*iw + x1)*4 + c] * ax;
					d[c] = (byte)(t * (1 - ay) + b * ay + 0.5);
				}
			}
		}
	return out;
}

static int WidePrep (const char *conback, const char *canvaspath, const char *maskpath)
{
	int		w, h, comp, x, y, cw, left;
	byte	*pic, *mid, *canvas, *mask;

	pic = stbi_load (conback, &w, &h, &comp, 4);
	if (!pic)
	{
		fprintf (stderr, "can't load %s\n", conback);
		return 1;
	}
	cw = WIDE_H * w / h;		// 768 for a 4:3 conback
	left = (WIDE_W - cw) / 2;
	mid = Resize (pic, w, h, cw, WIDE_H);
	canvas = malloc (WIDE_W * WIDE_H * 3);
	mask = malloc (WIDE_W * WIDE_H);
	for (y = 0 ; y < WIDE_H ; y++)
		for (x = 0 ; x < WIDE_W ; x++)
		{
			// mirror the picture into the strips so the model starts from
			// its colours; the mask has it repainted
			int		sx = x - left;
			byte	*s, *d = canvas + (y*WIDE_W + x)*3;

			if (sx < 0)
				sx = -sx - 1;
			if (sx >= cw)
				sx = 2*cw - sx - 1;
			if (sx < 0) sx = 0;
			if (sx >= cw) sx = cw - 1;
			s = mid + (y*cw + sx)*4;
			d[0] = s[0]; d[1] = s[1]; d[2] = s[2];
			mask[y*WIDE_W + x] = (x < left + WIDE_OVERLAP || x >= left + cw - WIDE_OVERLAP) ? 255 : 0;
		}
	if (!stbi_write_png (canvaspath, WIDE_W, WIDE_H, 3, canvas, WIDE_W*3)
		|| !stbi_write_png (maskpath, WIDE_W, WIDE_H, 1, mask, WIDE_W))
	{
		fprintf (stderr, "can't write %s or %s\n", canvaspath, maskpath);
		return 1;
	}
	printf ("%s: %ix%i canvas, %i px strips to fill\n", canvaspath, WIDE_W, WIDE_H, left + WIDE_OVERLAP);
	return 0;
}

/*
With --ai-sides, the painted strips are kept and matched.  They don't quite
match the original: Stable Diffusion's
colours drift (the owner's sides came out redder, or with another seed
almost black), there is a step in brightness at the 4:3 edge, the sides are
smoother than the grainy original, and the first and last rows can carry a
stripe.  For each side, at full resolution:

* colour: each channel's mean and spread (of 8x8 block means, so shading
  and not grain) over the strip are matched to the original's outer band of
  the same width (gain kept within 0.67-1.5);
* seam: the remaining step at the edge, per row (averaged over 8 rows and
  8 columns each side), is added back and fades out over WIDE_SEAM_FADE
  pixels, so the strip meets the original exactly and the change is spread
  wide instead of being a hard line;
* grain: white noise, tinted like the surface, brings the strip's fine
  detail (luma minus its 3x3 mean) up to the whole original's;
* the outer 3 rows top and bottom repeat the 4th, which removes the stripe.
*/

#define WIDE_SEAM_FADE	160

static void WideMatchSide (byte *wide, int ow, int h, const byte *pic, int w, int left, int right)
{
	int		x, y, c, i, x0 = right ? left + w : 0, sw = left;
	int		bx0 = right ? w - sw : 0;		// band of the original next to this side
	double	sm[3] = {0}, ss[3] = {0}, bm[3] = {0}, bs[3] = {0}, n, gn[3];
	float	*step = malloc (h * 3 * sizeof(float)), *sm2 = malloc (h * 3 * sizeof(float));
	unsigned seed = right ? 0x9e3779b9u : 0x7f4a7c15u;
	double	shf = 0, bhf = 0;

	if (bx0 < 0)
		bx0 = 0;
	/*
	colour statistics over 8x8 block means, so the spread compares shading
	and not grain (the strip is smoother: matching its per-pixel spread
	tripled its contrast and its streaks)
	*/
	n = 0;
	for (y = 0 ; y + 8 <= h ; y += 8)
		for (x = 0 ; x + 8 <= sw ; x += 8)
		{
			for (c = 0 ; c < 3 ; c++)
			{
				double	a = 0, b = 0;
				int		j;

				for (j = 0 ; j < 8 ; j++)
					for (i = 0 ; i < 8 ; i++)
					{
						a += wide[((y+j)*ow + x0 + x + i)*4 + c];
						b += pic[((y+j)*w + bx0 + (x + i < w ? x + i : w-1))*4 + c];
					}
				a /= 64; b /= 64;
				sm[c] += a; ss[c] += a*a; bm[c] += b; bs[c] += b*b;
			}
			n++;
		}
	for (c = 0 ; c < 3 ; c++)
	{
		double	g;

		sm[c] /= n; bm[c] /= n;
		// a spread under 2 levels is flat: no gain from noise
		ss[c] = sqrt (fmax (ss[c] / n - sm[c]*sm[c], 4.0));
		bs[c] = sqrt (fmax (bs[c] / n - bm[c]*bm[c], 4.0));
		g = bs[c] / ss[c];
		g = g < 0.67 ? 0.67 : g > 1.5 ? 1.5 : g;
		gn[c] = g;
		for (y = 0 ; y < h ; y++)
			for (x = 0 ; x < sw ; x++)
			{
				byte	*d = wide + (y*ow + x0 + x)*4 + c;
				double	v = (d[0] - sm[c]) * g + bm[c];
				*d = v < 0 ? 0 : v > 255 ? 255 : (byte)(v + 0.5);
			}
	}

	// seam step per row: original's edge columns minus the strip's
	for (y = 0 ; y < h ; y++)
		for (c = 0 ; c < 3 ; c++)
		{
			double	o = 0, g = 0;

			for (i = 0 ; i < 8 ; i++)
			{
				o += pic[(y*w + (right ? w - 1 - i : i))*4 + c];
				g += wide[(y*ow + (right ? x0 + i : x0 + sw - 1 - i))*4 + c];
			}
			step[y*3 + c] = (float)((o - g) / 8);
		}
	for (y = 0 ; y < h ; y++)
		for (c = 0 ; c < 3 ; c++)
		{
			float	t = 0;
			int		k = 0;

			for (i = -8 ; i <= 8 ; i++)
				if (y + i >= 0 && y + i < h)
				{
					t += step[(y+i)*3 + c];
					k++;
				}
			sm2[y*3 + c] = t / k;
		}
	for (y = 0 ; y < h ; y++)
		for (x = 0 ; x < sw ; x++)
		{
			int		dist = right ? x : sw - 1 - x;	// from the seam
			float	f = dist >= WIDE_SEAM_FADE ? 0 : 0.5f + 0.5f * cosf (3.14159265f * dist / WIDE_SEAM_FADE);

			for (c = 0 ; c < 3 ; c++)
			{
				byte	*d = wide + (y*ow + x0 + x)*4 + c;
				float	v = d[0] + sm2[y*3 + c] * f;
				*d = v < 0 ? 0 : v > 255 ? 255 : (byte)(v + 0.5f);
			}
		}

	// grain: fine detail (luma minus its 3x3 mean) of the strip vs the
	// whole original, which the eye compares it with
	{
		double	ns = 0, nb = 0;
		int		j;

		for (y = 1 ; y < h - 1 ; y++)
			for (x = 1 ; x < sw - 1 ; x++)
			{
				double	a = 0;

				for (j = -1 ; j <= 1 ; j++)
					for (i = -1 ; i <= 1 ; i++)
						a += LumaF (wide + ((y+j)*ow + x0 + x + i)*4);
				a = LumaF (wide + (y*ow + x0 + x)*4) - a / 9;
				shf += a*a;
				ns++;
			}
		for (y = 1 ; y < h - 1 ; y++)
			for (x = 1 ; x < w - 1 ; x++)
			{
				double	b = 0;

				for (j = -1 ; j <= 1 ; j++)
					for (i = -1 ; i <= 1 ; i++)
						b += LumaF (pic + ((y+j)*w + x + i)*4);
				b = LumaF (pic + (y*w + x)*4) - b / 9;
				bhf += b*b;
				nb++;
			}
		shf = sqrt (shf / ns);
		bhf = sqrt (bhf / nb);
	}
	if (bhf > shf)
	{
		// the 3x3 mean residual of white noise is sqrt(8/9) of its std;
		// aim the residual at the band's
		double	amp = sqrt (bhf*bhf - shf*shf) / 0.943;

		for (y = 0 ; y < h ; y++)
			for (x = 0 ; x < sw ; x++)
			{
				byte	*d = wide + (y*ow + x0 + x)*4;
				float	v = 0, l = LumaF (d);

				for (i = 0 ; i < 3 ; i++)
				{
					seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
					v += (seed & 0xffff) / 65535.0f - 0.5f;
				}
				v *= 2.0f * (float)amp;		// a sum of 3 uniforms has std 0.5
				for (c = 0 ; c < 3 ; c++)
				{
					float	o = d[c] + v * (d[c] + 4) / (l + 4);
					d[c] = o < 0 ? 0 : o > 255 ? 255 : (byte)(o + 0.5f);
				}
			}
	}

	// outer rows
	for (x = 0 ; x < sw ; x++)
		for (y = 0 ; y < 3 ; y++)
		{
			memcpy (wide + (y*ow + x0 + x)*4, wide + (3*ow + x0 + x)*4, 4);
			memcpy (wide + ((h-1-y)*ow + x0 + x)*4, wide + ((h-4)*ow + x0 + x)*4, 4);
		}
	printf ("%s side: gain %.2f %.2f %.2f, mean shift %+.0f %+.0f %+.0f, grain %.1f -> %.1f\n",
		right ? "right" : "left", gn[0], gn[1], gn[2],
		bm[0]-sm[0], bm[1]-sm[1], bm[2]-sm[2], shf, bhf);
	free (step);
	free (sm2);
}

/*
Mirrored sides (the default): the console background's outer bands are
plain stone, and Stable Diffusion paints them as smeared horizontal streaks
that no colour or grain matching hides (the owner's PC run after PR #47).
So each side is the original's own outer band, reflected about its edge:
same grain, same colour, and no seam at all.  The original's outermost
columns can be a darker or brighter rim (the 4:3 art's border, or the
upscaler's edge artefacts); at least 3 columns, and any that differ from
the band behind them by over 5%, are reflected over as well, so the rim
doesn't show as a line.
*/
#define WIDE_RIM_MIN	3

static int WideDarkRim (const byte *pic, int w, int h, int right)
{
	double	col[64], m = 0;
	int		x, y, k = 0;

	for (x = 0 ; x < 64 && x < w ; x++)
	{
		int	sx = right ? w - 1 - x : x;

		col[x] = 0;
		for (y = 0 ; y < h ; y++)
		{
			const byte *p = pic + (y*w + sx)*4;
			col[x] += 0.299*p[0] + 0.587*p[1] + 0.114*p[2];
		}
		col[x] /= h;
		if (x >= 16)
			m += col[x];
	}
	m /= 48;
	// the upscaler leaves its own artefacts in the outermost columns (the
	// owner's PC run showed a thin bright dashed line at the mirror axis),
	// so at least WIDE_RIM_MIN columns are always reflected over
	k = WIDE_RIM_MIN;
	for (x = 0 ; x < 16 ; x++)
		if (fabs (col[x] - m) > 0.05 * m)
			k = x + 1 > k ? x + 1 : k;
	return k;
}

/*
Quilted sides (the default since the owner's zoomed look at PR #47's
mirrored ones): a mirror shows its axis as a kaleidoscope of the middle's
grain next to each seam.  So each side is built in two layers:

- the shading: each row's colour is the average of the original's outer
  band on that row, blurred, so the original's top-to-bottom shading
  carries on and the side has no edge in colour;
- the grain: the original's own fine detail (the band minus its blur), in
  square patches copied from random places of that band, near the same
  height, overlapping and blended so their seams don't show.  Blending lowers
  contrast where patches overlap, so the sum is divided by the root of the
  summed squared weights, which keeps the grain as strong as the original's.

The first few columns next to the original (one original texel's width,
h/240) still reflect it, fading into the patches, so the seam has no step; a
longer fade would bring the mirror's symmetry back.  The random numbers are
seeded with a constant: the same input gives the same file.
*/
static unsigned wide_rng = 12345;

static int WideRand (int n)
{
	wide_rng = wide_rng * 1103515245u + 12345u;
	return (int)((wide_rng >> 8) % (unsigned)n);
}

// box blur of one float channel, three passes (close to a Gaussian)
static void WideBlur (float *v, int w, int h, int r)
{
	float	*tmp = calloc ((size_t)(w > h ? w : h), sizeof(float));
	int		pass = 0, x = 0, y = 0, i = 0;

	for (pass = 0 ; pass < 3 ; pass++)
	{
		for (y = 0 ; y < h ; y++)
		{
			double	sum = 0;

			for (i = -r ; i <= r ; i++)
				sum += v[y*w + (i < 0 ? 0 : i >= w ? w - 1 : i)];
			for (x = 0 ; x < w ; x++)
			{
				int	a = x - r, b = x + r + 1;

				tmp[x] = (float)(sum / (2*r + 1));
				sum += v[y*w + (b >= w ? w - 1 : b)] - v[y*w + (a < 0 ? 0 : a)];
			}
			memcpy (v + y*w, tmp, w * sizeof(float));
		}
		for (x = 0 ; x < w ; x++)
		{
			double	sum = 0;

			for (i = -r ; i <= r ; i++)
				sum += v[(i < 0 ? 0 : i >= h ? h - 1 : i)*w + x];
			for (y = 0 ; y < h ; y++)
			{
				int	a = y - r, b = y + r + 1;

				tmp[y] = (float)(sum / (2*r + 1));
				sum += v[(b >= h ? h - 1 : b)*w + x] - v[(a < 0 ? 0 : a)*w + x];
			}
			for (y = 0 ; y < h ; y++)
				v[y*w + x] = tmp[y];
		}
	}
	free (tmp);
}

static void WideQuiltSides (byte *wide, int ow, int h, const byte *pic, int w, int left)
{
	int		kl = WideDarkRim (pic, w, h, 0), kr = WideDarkRim (pic, w, h, 1);
	int		side = 0, c = 0, x = 0, y = 0, d = 0, fw = 0;
	int		maxw = left + (kl > kr ? kl : kr);
	int		blur = h / 60 > 2 ? h / 60 : 2;			// 16 px at 960 lines
	int		patch = h / 15 > 16 ? h / 15 : 16;		// 64 px at 960 lines
	int		step = patch * 3 / 4, ov = patch - step;
	int		band = w / 5;							// where patches come from
	int		fade = h / 240 > 1 ? h / 240 : 1;		// one original texel
	float	*acc = calloc ((size_t)maxw * h * 3, sizeof(float));
	float	*wsum = calloc ((size_t)maxw * h, sizeof(float));
	float	*rowlo = calloc ((size_t)h * 3, sizeof(float));
	float	*lows[3] = {0};

	for (c = 0 ; c < 3 ; c++)
	{
		lows[c] = calloc ((size_t)w * h, sizeof(float));
		for (x = 0 ; x < w * h ; x++)
			lows[c][x] = pic[x*4 + c];
		WideBlur (lows[c], w, h, blur);
	}
	for (side = 0 ; side < 2 ; side++)
	{
		int		rim = side ? kr : kl;
		int		bx0 = side ? w - rim - band : rim;	// the band, in the original
		int		gy = 0, gx = 0;

		// the shading: the band's average colour on each row, smoothed
		for (c = 0 ; c < 3 ; c++)
		{
			for (y = 0 ; y < h ; y++)
			{
				double	sum = 0;

				for (x = bx0 ; x < bx0 + band ; x++)
					sum += lows[c][y*w + x];
				rowlo[y*3 + c] = (float)(sum / band);
			}
		}

		// the grain: patches of the band's detail, blended; the side runs
		// over the original's rim as well (fw columns in all)
		fw = left + rim;
		memset (acc, 0, (size_t)maxw * h * 3 * sizeof(float));
		memset (wsum, 0, (size_t)maxw * h * sizeof(float));
		for (gy = -ov ; gy < h ; gy += step)
			for (gx = -ov ; gx < fw ; gx += step)
			{
				// near the top and bottom, patches come from the same rows,
				// so the art's border lines there carry on along the side
				int	span = gy < patch || gy + 2*patch > h ? 0 : h / 4;
				int	sy = gy + WideRand (2*span + 1) - span;
				int	sx = bx0 + WideRand (band - patch > 1 ? band - patch : 1);
				int	i = 0, j = 0;

				if (sy < 0) sy = 0;
				if (sy > h - patch) sy = h - patch;
				for (j = 0 ; j < patch ; j++)
					for (i = 0 ; i < patch ; i++)
					{
						int		tx = gx + i, ty = gy + j;
						float	wx = i < ov ? (i + 0.5f) / ov : i >= step ? (patch - i - 0.5f) / ov : 1;
						float	wy = j < ov ? (j + 0.5f) / ov : j >= step ? (patch - j - 0.5f) / ov : 1;
						float	wt = wx * wy;
						int		si = (sy + j)*w + sx + i;

						if (tx < 0 || tx >= fw || ty < 0 || ty >= h)
							continue;
						for (c = 0 ; c < 3 ; c++)
							acc[(ty*maxw + tx)*3 + c] += wt * (pic[si*4 + c] - lows[c][si]);
						wsum[ty*maxw + tx] += wt * wt;
					}
			}

		// d counts out from the reflection axis (the rim's inner edge);
		// the patches' x runs the same way, so the grid needn't be mirrored
		for (y = 0 ; y < h ; y++)
			for (d = 0 ; d < fw ; d++)
			{
				int		rel = side ? w - rim + d : rim - 1 - d;	// column, in the original's coordinates
				int		src = side ? 2*(w - 1 - rim) - rel : 2*rim - rel;
				float	t = d >= fade ? 1 : (d + 0.5f) / (fade + 0.5f);
				float	n = wsum[y*maxw + d] > 0 ? sqrtf (wsum[y*maxw + d]) : 1;
				byte	*o = wide + ((size_t)y*ow + left + rel)*4;

				if (src < 0) src = 0;
				if (src > w - 1) src = w - 1;
				for (c = 0 ; c < 3 ; c++)
				{
					float	q = rowlo[y*3 + c] + acc[(y*maxw + d)*3 + c] / n;
					float	m = pic[(y*w + src)*4 + c];
					float	v = m * (1 - t) + q * t;

					o[c] = v < 0 ? 0 : v > 255 ? 255 : (byte)(v + 0.5f);
				}
			}
	}
	printf ("quilted sides: rim %i px left, %i px right, %i px patches\n", kl, kr, patch);
	for (c = 0 ; c < 3 ; c++)
		free (lows[c]);
	free (acc);
	free (wsum);
	free (rowlo);
}

static int wide_ai_sides;	// --ai-sides: keep the painted strips (matched)

static int WideFinish (const char *filledpath, const char *conback, const char *outpath)
{
	int		fw, fh, w, h, comp, x, y, c, ow, left;
	byte	*filled, *pic, *wide;

	filled = stbi_load (filledpath, &fw, &fh, &comp, 4);
	pic = stbi_load (conback, &w, &h, &comp, 4);
	if (!filled || !pic)
	{
		fprintf (stderr, "can't load %s or %s\n", filledpath, conback);
		return 1;
	}
	if (abs (fw * 9 - fh * 16) > fh * 16 / 100)
		fprintf (stderr, "warning: %s is %ix%i, not 16:9\n", filledpath, fw, fh);
	ow = (h * 16 / 9 + 3) & ~3;	// 16:9 at the conback's height, a multiple of 4
	left = (ow - w) / 2;
	wide = Resize (filled, fw, fh, ow, h);
	if (left > 8 && wide_ai_sides)
	{
		WideMatchSide (wide, ow, h, pic, w, left, 0);
		WideMatchSide (wide, ow, h, pic, w, left, 1);
	}
	for (y = 0 ; y < h ; y++)
		for (x = 0 ; x < w ; x++)
		{
			// the original, fading into the generated strips at its edges
			int		edge = x < w - 1 - x ? x : w - 1 - x;
			double	a = edge >= WIDE_FEATHER || !wide_ai_sides ? 1.0 : (double)edge / WIDE_FEATHER;
			byte	*s = pic + (y*w + x)*4, *d = wide + (y*ow + left + x)*4;

			for (c = 0 ; c < 3 ; c++)
				d[c] = (byte)(s[c] * a + d[c] * (1 - a) + 0.5);
		}
	if (left > 8 && !wide_ai_sides)
		WideQuiltSides (wide, ow, h, pic, w, left);	// no feather needed: it continues the original
	for (x = 0 ; x < ow * h ; x++)
		wide[x*4 + 3] = 255;
	MakeDirs (outpath);
	if (!stbi_write_png (outpath, ow, h, 4, wide, ow*4))
	{
		fprintf (stderr, "can't write %s\n", outpath);
		return 1;
	}
	printf ("%s: %ix%i\n", outpath, ow, h);
	return 0;
}

int main (int argc, char **argv)
{
	if (argc >= 5 && !strcmp (argv[1], "export"))
	{
		int		i, pics = 0;

		for (i = 5 ; i < argc ; i++)
			if (!strcmp (argv[i], "--pics"))
				pics = 1;
			else if (!strcmp (argv[i], "--redo"))
				export_redo = 1;
		return Export (argv[2], argv[3], argv[4], pics);
	}
	if (argc == 4 && !strcmp (argv[1], "smooth"))
		return SmoothDir (argv[2], argv[3]);
	if (argc >= 4 && !strcmp (argv[1], "finish"))
	{
		int		i;

		for (i = 4 ; i < argc ; i++)
			if (!strcmp (argv[i], "--no-grain"))
				grain_strength = 0;
			else if (!strcmp (argv[i], "--grain") && i + 1 < argc)
				grain_strength = atof (argv[++i]);
			else if (!strcmp (argv[i], "--ai-dir") && i + 1 < argc)
				ai_dir = argv[++i];
			else if (!strcmp (argv[i], "--ai-dir-for") && i + 2 < argc && ai_map_count < MAX_AI_MAP)
			{
				ai_map_glob[ai_map_count] = argv[++i];
				ai_map_dir[ai_map_count++] = argv[++i];
			}
			else if (!strcmp (argv[i], "--scale") && i + 1 < argc)
				out_scale = atoi (argv[++i]) == 2 ? 2 : SCALE;
			else if (!strcmp (argv[i], "--sharpen") && i + 1 < argc)
				sharpen_amount = atof (argv[++i]);
			else if (!strcmp (argv[i], "--text") && i + 1 < argc)
				text_safe = strcmp (argv[++i], "ai") != 0;
			else if (!strcmp (argv[i], "--no-restore"))
				restore_contrast = 0;
			else
			{
				fprintf (stderr, "unknown finish option %s\n", argv[i]);
				return 1;
			}
		return Finish (argv[2], argv[3], grain_strength > 0);
	}
	if (argc == 4 && !strcmp (argv[1], "originals"))
		return Originals (argv[2], argv[3]);
	if (argc == 4 && !strcmp (argv[1], "fit"))
		return Fit (argv[2], atoi (argv[3]));
	if (argc == 5 && !strcmp (argv[1], "wide-prep"))
		return WidePrep (argv[2], argv[3], argv[4]);
	if ((argc == 5 || argc == 6) && !strcmp (argv[1], "wide-finish"))
	{
		wide_ai_sides = argc == 6 && !strcmp (argv[5], "--ai-sides");
		return WideFinish (argv[2], argv[3], argv[4]);
	}
	fprintf (stderr,
		"usage: q2texprep export <gamedir> <workdir> <outdir> [--pics] [--redo]\n"
		"       q2texprep smooth <indir> <outdir>\n"
		"       q2texprep finish <workdir> <outdir> [--grain <n>|--no-grain] [--ai-dir <dir>]\n"
		"                 [--ai-dir-for <pattern> <dir>]...\n"
		"                 [--scale 2|4] [--sharpen <n>] [--text safe|ai] [--no-restore]\n"
		"       q2texprep originals <workdir> <outdir>\n"
		"       q2texprep fit <png> <height>\n"
		"       q2texprep wide-prep <conback.png> <canvas.png> <mask.png>\n"
		"       q2texprep wide-finish <filled.png> <conback.png> <out.png> [--ai-sides]\n");
	return 1;
}
