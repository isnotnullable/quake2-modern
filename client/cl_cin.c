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
#include "client.h"
#include "snd_loc.h"
#include "cl_ogv.h"

typedef struct
{
	byte	*data;
	int		count;
} cblock_t;

typedef struct
{
	qboolean	restart_sound;
	int		s_rate;
	int		s_width;
	int		s_channels;

	int		width;
	int		height;
	byte	*pic;
	byte	*pic_pending;

	// order 1 huffman stuff
	int		*hnodes1;	// [256][256][2];
	int		numhnodes1[256];

	int		h_used[512];
	int		h_count[512];

	// HD / AI-upscaled cinematics (Ogg Theora, see cl_ogv.c)
	ogv_t	*ogv;
	byte	*rgba;			// shown picture, width*height R,G,B,A
	byte	*rgba_next;		// the next decoded picture, up from frame next
	int		rgba_serial;	// bumped whenever rgba changes
	double	fps;
	long	shown;			// frame number of rgba
	long	next;			// frame number of rgba_next, -1 at the end
	float	aspect;
	int		a_rate, a_channels;
	int		a_pushed;		// source audio frames handed to the mixer
	double	rs_pos;			// resampler position, in source frames
	short	rs_last[2];		// last source frame of the previous chunk
} cinematics_t;

cinematics_t	cin;

/*
=================================================================

PCX LOADING

=================================================================
*/


/*
==============
SCR_LoadPCX
==============
*/
void SCR_LoadPCX (char *filename, byte **pic, byte **palette, int *width, int *height)
{
	byte	*raw;
	pcx_t	*pcx;
	int		x, y;
	int		len;
	int		dataByte, runLength;
	byte	*out, *pix;

	*pic = NULL;

	//
	// load the file
	//
	len = FS_LoadFile (filename, (void **)&raw);
	if (!raw)
		return;	// Com_Printf ("Bad pcx file %s\n", filename);

	//
	// parse the PCX file
	//
	pcx = (pcx_t *)raw;
	raw = &pcx->data;

	if (pcx->manufacturer != 0x0a
		|| pcx->version != 5
		|| pcx->encoding != 1
		|| pcx->bits_per_pixel != 8
		|| pcx->xmax >= 640
		|| pcx->ymax >= 480)
	{
		Com_Printf ("Bad pcx file %s\n", filename);
		return;
	}

	out = Z_Malloc ( (pcx->ymax+1) * (pcx->xmax+1) );

	*pic = out;

	pix = out;

	if (palette)
	{
		*palette = Z_Malloc(768);
		memcpy (*palette, (byte *)pcx + len - 768, 768);
	}

	if (width)
		*width = pcx->xmax+1;
	if (height)
		*height = pcx->ymax+1;

	for (y=0 ; y<=pcx->ymax ; y++, pix += pcx->xmax+1)
	{
		for (x=0 ; x<=pcx->xmax ; )
		{
			dataByte = *raw++;

			if((dataByte & 0xC0) == 0xC0)
			{
				runLength = dataByte & 0x3F;
				dataByte = *raw++;
			}
			else
				runLength = 1;

			while(runLength-- > 0)
				pix[x++] = dataByte;
		}

	}

	if ( raw - (byte *)pcx > len)
	{
		Com_Printf ("PCX file %s was malformed", filename);
		Z_Free (*pic);
		*pic = NULL;
	}

	FS_FreeFile (pcx);
}

//=============================================================

/*
==================
SCR_StopCinematic
==================
*/
void SCR_StopCinematic (void)
{
	cl.cinematictime = 0;	// done
	if (cin.ogv)
	{
		OGV_Close (cin.ogv);
		cin.ogv = NULL;
	}
	if (cin.rgba)
	{
		Z_Free (cin.rgba);
		cin.rgba = NULL;
	}
	if (cin.rgba_next)
	{
		Z_Free (cin.rgba_next);
		cin.rgba_next = NULL;
	}
	if (cin.pic)
	{
		Z_Free (cin.pic);
		cin.pic = NULL;
	}
	if (cin.pic_pending)
	{
		Z_Free (cin.pic_pending);
		cin.pic_pending = NULL;
	}
	if (cl.cinematicpalette_active)
	{
		re.CinematicSetPalette(NULL);
		cl.cinematicpalette_active = false;
	}
	if (cl.cinematic_file)
	{
		fclose (cl.cinematic_file);
		cl.cinematic_file = NULL;
	}
	if (cin.hnodes1)
	{
		Z_Free (cin.hnodes1);
		cin.hnodes1 = NULL;
	}

	// switch back down to 11 khz sound if necessary
	if (cin.restart_sound)
	{
		cin.restart_sound = false;
		CL_Snd_Restart_f ();
	}

}

/*
====================
SCR_FinishCinematic

Called when either the cinematic completes, or it is aborted
====================
*/
void SCR_FinishCinematic (void)
{
	// tell the server to advance to the next map / cinematic
	MSG_WriteByte (&cls.netchan.message, clc_stringcmd);
	SZ_Print (&cls.netchan.message, va("nextserver %i\n", cl.servercount));
}

//==========================================================================

/*
==================
SmallestNode1
==================
*/
int	SmallestNode1 (int numhnodes)
{
	int		i;
	int		best, bestnode;

	best = 99999999;
	bestnode = -1;
	for (i=0 ; i<numhnodes ; i++)
	{
		if (cin.h_used[i])
			continue;
		if (!cin.h_count[i])
			continue;
		if (cin.h_count[i] < best)
		{
			best = cin.h_count[i];
			bestnode = i;
		}
	}

	if (bestnode == -1)
		return -1;

	cin.h_used[bestnode] = true;
	return bestnode;
}


/*
==================
Huff1TableInit

Reads the 64k counts table and initializes the node trees
==================
*/
void Huff1TableInit (void)
{
	int		prev;
	int		j;
	int		*node, *nodebase;
	byte	counts[256];
	int		numhnodes;

	cin.hnodes1 = Z_Malloc (256*256*2*4);
	memset (cin.hnodes1, 0, 256*256*2*4);

	for (prev=0 ; prev<256 ; prev++)
	{
		memset (cin.h_count,0,sizeof(cin.h_count));
		memset (cin.h_used,0,sizeof(cin.h_used));

		// read a row of counts
		FS_Read (counts, sizeof(counts), cl.cinematic_file);
		for (j=0 ; j<256 ; j++)
			cin.h_count[j] = counts[j];

		// build the nodes
		numhnodes = 256;
		nodebase = cin.hnodes1 + prev*256*2;

		while (numhnodes != 511)
		{
			node = nodebase + (numhnodes-256)*2;

			// pick two lowest counts
			node[0] = SmallestNode1 (numhnodes);
			if (node[0] == -1)
				break;	// no more

			node[1] = SmallestNode1 (numhnodes);
			if (node[1] == -1)
				break;

			cin.h_count[numhnodes] = cin.h_count[node[0]] + cin.h_count[node[1]];
			numhnodes++;
		}

		cin.numhnodes1[prev] = numhnodes-1;
	}
}

/*
==================
Huff1Decompress
==================
*/
cblock_t Huff1Decompress (cblock_t in)
{
	byte		*input;
	byte		*out_p;
	int			nodenum;
	int			count;
	cblock_t	out;
	int			inbyte;
	int			*hnodes, *hnodesbase;
//int		i;

	// get decompressed count
	count = in.data[0] + (in.data[1]<<8) + (in.data[2]<<16) + (in.data[3]<<24);
	input = in.data + 4;
	out_p = out.data = Z_Malloc (count);

	// read bits

	hnodesbase = cin.hnodes1 - 256*2;	// nodes 0-255 aren't stored

	hnodes = hnodesbase;
	nodenum = cin.numhnodes1[0];
	while (count)
	{
		inbyte = *input++;
		//-----------
		if (nodenum < 256)
		{
			hnodes = hnodesbase + (nodenum<<9);
			*out_p++ = nodenum;
			if (!--count)
				break;
			nodenum = cin.numhnodes1[nodenum];
		}
		nodenum = hnodes[nodenum*2 + (inbyte&1)];
		inbyte >>=1;
		//-----------
		if (nodenum < 256)
		{
			hnodes = hnodesbase + (nodenum<<9);
			*out_p++ = nodenum;
			if (!--count)
				break;
			nodenum = cin.numhnodes1[nodenum];
		}
		nodenum = hnodes[nodenum*2 + (inbyte&1)];
		inbyte >>=1;
		//-----------
		if (nodenum < 256)
		{
			hnodes = hnodesbase + (nodenum<<9);
			*out_p++ = nodenum;
			if (!--count)
				break;
			nodenum = cin.numhnodes1[nodenum];
		}
		nodenum = hnodes[nodenum*2 + (inbyte&1)];
		inbyte >>=1;
		//-----------
		if (nodenum < 256)
		{
			hnodes = hnodesbase + (nodenum<<9);
			*out_p++ = nodenum;
			if (!--count)
				break;
			nodenum = cin.numhnodes1[nodenum];
		}
		nodenum = hnodes[nodenum*2 + (inbyte&1)];
		inbyte >>=1;
		//-----------
		if (nodenum < 256)
		{
			hnodes = hnodesbase + (nodenum<<9);
			*out_p++ = nodenum;
			if (!--count)
				break;
			nodenum = cin.numhnodes1[nodenum];
		}
		nodenum = hnodes[nodenum*2 + (inbyte&1)];
		inbyte >>=1;
		//-----------
		if (nodenum < 256)
		{
			hnodes = hnodesbase + (nodenum<<9);
			*out_p++ = nodenum;
			if (!--count)
				break;
			nodenum = cin.numhnodes1[nodenum];
		}
		nodenum = hnodes[nodenum*2 + (inbyte&1)];
		inbyte >>=1;
		//-----------
		if (nodenum < 256)
		{
			hnodes = hnodesbase + (nodenum<<9);
			*out_p++ = nodenum;
			if (!--count)
				break;
			nodenum = cin.numhnodes1[nodenum];
		}
		nodenum = hnodes[nodenum*2 + (inbyte&1)];
		inbyte >>=1;
		//-----------
		if (nodenum < 256)
		{
			hnodes = hnodesbase + (nodenum<<9);
			*out_p++ = nodenum;
			if (!--count)
				break;
			nodenum = cin.numhnodes1[nodenum];
		}
		nodenum = hnodes[nodenum*2 + (inbyte&1)];
		inbyte >>=1;
	}

	if (input - in.data != in.count && input - in.data != in.count+1)
	{
		Com_Printf ("Decompression overread by %i", (input - in.data) - in.count);
	}
	out.count = out_p - out.data;

	return out;
}

/*
==================
SCR_ReadNextFrame
==================
*/
byte *SCR_ReadNextFrame (void)
{
	int		r;
	int		command;
	byte	samples[22050/14*4];
	byte	compressed[0x20000];
	int		size;
	byte	*pic;
	cblock_t	in, huf1;
	int		start, end, count;

	// read the next frame
	r = fread (&command, 4, 1, cl.cinematic_file);
	if (r == 0)		// we'll give it one more chance
		r = fread (&command, 4, 1, cl.cinematic_file);

	if (r != 1)
		return NULL;
	command = LittleLong(command);
	if (command == 2)
		return NULL;	// last frame marker

	if (command == 1)
	{	// read palette
		FS_Read (cl.cinematicpalette, sizeof(cl.cinematicpalette), cl.cinematic_file);
		cl.cinematicpalette_active=0;	// dubious....  exposes an edge case
	}

	// decompress the next frame
	FS_Read (&size, 4, cl.cinematic_file);
	size = LittleLong(size);
	if (size > sizeof(compressed) || size < 1)
		Com_Error (ERR_DROP, "Bad compressed frame size");
	FS_Read (compressed, size, cl.cinematic_file);

	// read sound
	start = cl.cinematicframe*cin.s_rate/14;
	end = (cl.cinematicframe+1)*cin.s_rate/14;
	count = end - start;

	FS_Read (samples, count*cin.s_width*cin.s_channels, cl.cinematic_file);

	S_RawSamples (count, cin.s_rate, cin.s_width, cin.s_channels, samples);

	in.data = compressed;
	in.count = size;

	huf1 = Huff1Decompress (in);

	pic = huf1.data;

	cl.cinematicframe++;

	return pic;
}


/*
==================
SCR_InitCinematics

Registers the cinematic settings at startup, so they are written to
config.cfg even in a session where no cinematic plays.
==================
*/
void SCR_InitCinematics (void)
{
	Cvar_Get ("cin_keepaspect", "1", CVAR_ARCHIVE);
	Cvar_Get ("cin_smooth", "1", CVAR_ARCHIVE);
	Cvar_Get ("cin_blend", "1", CVAR_ARCHIVE);
	Cvar_Get ("cin_mode", "0", CVAR_ARCHIVE);
	Cvar_Get ("cin_hdpath", "", CVAR_ARCHIVE);
}

/*
=================================================================

HD AND AI-UPSCALED CINEMATICS

cin_mode picks which version of a cinematic plays:
  0  classic: the original 320x240 14 fps .cin, as shipped in 1997
  1  HD: the 2023 remaster's video/<name>.ogv, played from its Steam
     install (found automatically, or set cin_hdpath to its video folder)
     or from video/hd/<name>.ogv in the game folder
  2  AI-upscaled: video/ai/<name>.ogv, made only from the original .cin
     files (see tools/upscale-cinematics)
If the chosen version is missing, the classic .cin plays.
=================================================================
*/

#ifdef _WIN32
int Sys_FindRemasterVideoDir (char *out, int size);
#endif

static FILE *CIN_OpenHD (char *base, int *len)
{
	static cvar_t	*cin_hdpath;
	static char		found[MAX_OSPATH];
	static qboolean	searched;
	char			name[MAX_OSPATH];
	FILE			*f;

	Com_sprintf (name, sizeof(name), "video/hd/%s.ogv", base);
	*len = FS_FOpenFile (name, &f);
	if (f)
		return f;

	if (!cin_hdpath)
		cin_hdpath = Cvar_Get ("cin_hdpath", "", CVAR_ARCHIVE);
	*len = -1;
	if (cin_hdpath->string[0])
	{
		Com_sprintf (name, sizeof(name), "%s/%s.ogv", cin_hdpath->string, base);
		return fopen (name, "rb");
	}
#ifdef _WIN32
	if (!searched)
	{
		searched = true;
		if (Sys_FindRemasterVideoDir (found, sizeof(found)))
			Com_Printf ("HD cinematics: %s\n", found);
		else
			Com_Printf ("HD cinematics: no Steam install of the remaster found (set cin_hdpath)\n");
	}
#endif
	if (!found[0])
		return NULL;
	Com_sprintf (name, sizeof(name), "%s/%s.ogv", found, base);
	return fopen (name, "rb");
}

/*
CIN_PushAudio

Linear resampling from the video's rate to the mixer's, always stereo.
*/
static void CIN_PushAudio (const short *in, int n)
{
	static short	out[4096*2];
	int		count = 0, ch = cin.a_channels;
	double	step = (double)cin.a_rate / dma.speed;
	double	pos = cin.rs_pos;

	if (n <= 0 || dma.speed <= 0)
		return;
	while (pos < n - 1 && count < 4096)
	{
		int		i = (int)floor (pos);
		float	f = (float)(pos - i);
		int		c;

		for (c = 0 ; c < 2 ; c++)
		{
			int sc = (ch == 1) ? 0 : c;
			int a = (i < 0) ? cin.rs_last[sc] : in[i*ch + sc];
			int b = in[(i+1)*ch + sc];
			out[count*2 + c] = (short)(a + (b - a) * f);
		}
		count++;
		pos += step;
	}
	cin.rs_pos = pos - n;
	cin.rs_last[0] = in[(n-1)*ch];
	cin.rs_last[1] = in[(n-1)*ch + (ch == 1 ? 0 : 1)];
	if (count)
		S_RawSamples (count, dma.speed, 2, 2, (byte *)out);
}

static void SCR_RunOgvCinematic (void)
{
	static short	buf[1024*2];
	int		elapsed, caught_up;
	long	now;

	if (cls.key_dest != key_game)
	{	// pause if menu or console is up
		cl.cinematictime = cls.realtime - (int)(cin.shown * 1000.0 / cin.fps);
		return;
	}

	elapsed = cls.realtime - cl.cinematictime;

	// audio: keep the mixer fed a little ahead of the picture
	if (cin.a_rate)
	{
		int want = (int)((elapsed + 50) * (double)cin.a_rate / 1000.0);

		while (cin.a_pushed < want)
		{
			int n = want - cin.a_pushed;
			if (n > 1024)
				n = 1024;
			n = OGV_ReadAudio (cin.ogv, buf, n);
			if (n <= 0)
				break;
			CIN_PushAudio (buf, n);
			cin.a_pushed += n;
		}
	}

	// video: frame k is shown from k/fps seconds on; the decoder runs one
	// picture ahead so that frames the encoder left out keep the last one up
	now = (long)(elapsed * cin.fps / 1000.0);
	caught_up = 0;
	while (cin.next >= 0 && cin.next <= now)
	{
		byte *t = cin.rgba;

		cin.rgba = cin.rgba_next;
		cin.rgba_next = t;
		cin.shown = cin.next;
		cin.rgba_serial++;
		cin.next = OGV_NextFrame (cin.ogv, cin.rgba_next);
		if (++caught_up >= 8 && cin.next >= 0 && cin.next <= now)
		{	// can't keep up: let the clock slip instead of the picture
			cl.cinematictime = cls.realtime - (int)(cin.shown * 1000.0 / cin.fps);
			break;
		}
	}

	if (cin.next < 0 && now > cin.shown)
	{	// the last picture has had its frame: done
		SCR_StopCinematic ();
		SCR_FinishCinematic ();
		cl.cinematictime = 1;	// hack to get the black screen behind loading
		SCR_BeginLoadingPlaque ();
		cl.cinematictime = 0;
	}
}

/*
SCR_PlayOgvCinematic

Starts the HD or AI version of a cinematic if cin_mode asks for one and it
is there.  Returns false to play the classic .cin.
*/
static qboolean SCR_PlayOgvCinematic (char *arg)
{
	static cvar_t	*cin_mode;
	char			base[MAX_QPATH], name[MAX_OSPATH], *dot;
	FILE			*f = NULL;
	int				len = -1, mode, old_khz;

	if (!cin_mode)
		cin_mode = Cvar_Get ("cin_mode", "0", CVAR_ARCHIVE);
	mode = (int)cin_mode->value;
	if (mode != 1 && mode != 2)
		return false;
	if (!re.DrawCinematicRGBA)
		return false;

	strncpy (base, arg, sizeof(base) - 1);
	base[sizeof(base) - 1] = 0;
	dot = strrchr (base, '.');
	if (dot)
		*dot = 0;

	if (mode == 2)
	{
		Com_sprintf (name, sizeof(name), "video/ai/%s.ogv", base);
		len = FS_FOpenFile (name, &f);
	}
	else
		f = CIN_OpenHD (base, &len);
	if (!f)
		return false;

	cin.ogv = OGV_Open (f, len);	// closes f on failure
	if (!cin.ogv)
	{
		Com_Printf ("%s: not a Theora video, playing the original\n", base);
		return false;
	}

	cin.fps = OGV_FrameRate (cin.ogv);
	cin.aspect = OGV_Aspect (cin.ogv);
	cin.width = OGV_Width (cin.ogv);
	cin.height = OGV_Height (cin.ogv);
	cin.rgba = Z_Malloc (cin.width * cin.height * 4);
	cin.rgba_next = Z_Malloc (cin.width * cin.height * 4);
	cin.a_rate = OGV_AudioRate (cin.ogv);
	cin.a_channels = OGV_AudioChannels (cin.ogv);
	if (cin.a_channels < 1 || cin.a_channels > 2)
		cin.a_rate = 0;		// only mono and stereo
	cin.a_pushed = 0;
	cin.rs_pos = 0;
	cin.rs_last[0] = cin.rs_last[1] = 0;

	if (OGV_NextFrame (cin.ogv, cin.rgba) < 0)
	{
		SCR_StopCinematic ();
		return false;
	}
	cin.shown = 0;		// the first picture is up from the start
	cin.rgba_serial = 1;
	cin.next = OGV_NextFrame (cin.ogv, cin.rgba_next);

	SCR_EndLoadingPlaque ();
	cls.state = ca_active;

	// mix at 44 kHz while the video plays (the default is 11 kHz)
	old_khz = Cvar_VariableValue ("s_khz");
	if (cin.a_rate && old_khz < 44)
	{
		cin.restart_sound = true;
		Cvar_SetValue ("s_khz", 44);
		CL_Snd_Restart_f ();
		Cvar_SetValue ("s_khz", old_khz);
	}

	cl.cinematicframe = 0;
	cl.cinematictime = Sys_Milliseconds ();
	return true;
}

/*
==================
SCR_RunCinematic

==================
*/
void SCR_RunCinematic (void)
{
	int		frame;

	if (cl.cinematictime <= 0)
	{
		SCR_StopCinematic ();
		return;
	}

	if (cl.cinematicframe == -1)
		return;		// static image

	if (cin.ogv)
	{
		SCR_RunOgvCinematic ();
		return;
	}

	if (cls.key_dest != key_game)
	{	// pause if menu or console is up
		cl.cinematictime = cls.realtime - cl.cinematicframe*1000/14;
		return;
	}

	frame = (cls.realtime - cl.cinematictime)*14.0/1000;
	if (frame <= cl.cinematicframe)
		return;
	if (frame > cl.cinematicframe+1)
	{
		Com_Printf ("Dropped frame: %i > %i\n", frame, cl.cinematicframe+1);
		cl.cinematictime = cls.realtime - cl.cinematicframe*1000/14;
	}
	if (cin.pic)
		Z_Free (cin.pic);
	cin.pic = cin.pic_pending;
	cin.pic_pending = NULL;
	cin.pic_pending = SCR_ReadNextFrame ();
	if (!cin.pic_pending)
	{
		SCR_StopCinematic ();
		SCR_FinishCinematic ();
		cl.cinematictime = 1;	// hack to get the black screen behind loading
		SCR_BeginLoadingPlaque ();
		cl.cinematictime = 0;
		return;
	}
}

/*
==================
SCR_DrawCinematicFrame

The 1998 code stretched the 320x240 video over the whole screen (wrong
aspect on widescreen, nearest-neighbour scaling) and showed each 14 fps
frame unchanged until the next.  Now:

  cin_keepaspect 1  keep the video's aspect, black bars at the sides
  cin_smooth 1      bilinear scaling (0 = original sharp pixels)
  cin_blend 1       cross-fade between consecutive frames so motion is
                    less juddery (0 = original hard frame changes)
==================
*/
static void SCR_DrawCinematicFrame (void)
{
	static cvar_t	*cin_keepaspect, *cin_smooth, *cin_blend;
	int		x, y, w, h;
	float	frac;

	if (!cin_keepaspect)
	{
		cin_keepaspect = Cvar_Get ("cin_keepaspect", "1", CVAR_ARCHIVE);
		cin_smooth = Cvar_Get ("cin_smooth", "1", CVAR_ARCHIVE);
		cin_blend = Cvar_Get ("cin_blend", "1", CVAR_ARCHIVE);
	}

	x = 0;
	y = 0;
	w = viddef.width;
	h = viddef.height;

	if (cin.ogv)
	{
		// true-colour HD / upscaled frame, at its own aspect
		if (cin_keepaspect->value && cin.aspect > 0)
		{
			if (w > h * cin.aspect)
				w = (int)(h * cin.aspect + 0.5f);
			else
				h = (int)(w / cin.aspect + 0.5f);
			x = (viddef.width - w) / 2;
			y = (viddef.height - h) / 2;
			if (x > 0 || y > 0)
				re.DrawFill (0, 0, viddef.width, viddef.height, 0);
		}
		re.DrawCinematicRGBA (x, y, w, h, cin.width, cin.height, cin.rgba, cin.rgba_serial);
		return;
	}

	if (cin_keepaspect->value && cin.width > 0 && cin.height > 0)
	{
		if (w * cin.height > h * cin.width)
			w = (h * cin.width) / cin.height;		// screen is wider: pillarbox
		else
			h = (w * cin.height) / cin.width;		// screen is taller: letterbox
		x = (viddef.width - w) / 2;
		y = (viddef.height - h) / 2;

		// palette index 0 is black in the game and cinematic palettes
		if (x > 0 || y > 0)
			re.DrawFill (0, 0, viddef.width, viddef.height, 0);
	}

	// how far we are between the shown frame (cin.pic) and the next one
	// (cin.pic_pending); see SCR_RunCinematic for the frame bookkeeping
	frac = 0;
	if (cin_blend->value && cin.pic_pending && cl.cinematicframe != -1 && cls.key_dest == key_game)
	{
		float f = (cls.realtime - cl.cinematictime) * 14.0f / 1000.0f;

		frac = f - (int)f;
		if (frac < 0)
			frac = 0;
		else if (frac > 1)
			frac = 1;
	}

	if (cin_smooth->value && re.DrawCinematic)
		re.DrawCinematic (x, y, w, h, cin.width, cin.height, cin.pic, cin.pic_pending, frac);
	else
		re.DrawStretchRaw (x, y, w, h, cin.width, cin.height, cin.pic);
}

/*
==================
SCR_DrawCinematic

Returns true if a cinematic is active, meaning the view rendering
should be skipped
==================
*/
qboolean SCR_DrawCinematic (void)
{
	if (cl.cinematictime <= 0)
	{
		return false;
	}

	if (cls.key_dest == key_menu)
	{	// blank screen and pause if menu is up
		re.CinematicSetPalette(NULL);
		cl.cinematicpalette_active = false;
		return true;
	}

	if (cin.ogv)
	{	// true colour: the game palette stays (the software renderer maps to it)
		SCR_DrawCinematicFrame ();
		return true;
	}

	if (!cl.cinematicpalette_active)
	{
		re.CinematicSetPalette(cl.cinematicpalette);
		cl.cinematicpalette_active = true;
	}

	if (!cin.pic)
		return true;

	SCR_DrawCinematicFrame ();

	return true;
}

/*
==================
SCR_PlayCinematic

==================
*/
static char cin_basename[MAX_QPATH];	// for subtitles

const char *SCR_CinematicName (void)
{
	return cin_basename;
}

void SCR_PlayCinematic (char *arg)
{
	int		width, height;
	byte	*palette;
	char	name[MAX_OSPATH], *dot;
	int		old_khz;

	strncpy (cin_basename, arg, sizeof(cin_basename) - 1);
	cin_basename[sizeof(cin_basename) - 1] = 0;
	if ((dot = strchr (cin_basename, '.')) != NULL)
		*dot = 0;

	// make sure CD isn't playing music
	CDAudio_Stop();

	cl.cinematicframe = 0;
	dot = strstr (arg, ".");
	if (dot && !strcmp (dot, ".pcx"))
	{	// static pcx image
		Com_sprintf (name, sizeof(name), "pics/%s", arg);
		SCR_LoadPCX (name, &cin.pic, &palette, &cin.width, &cin.height);
		cl.cinematicframe = -1;
		cl.cinematictime = 1;
		SCR_EndLoadingPlaque ();
		cls.state = ca_active;
		if (!cin.pic)
		{
			Com_Printf ("%s not found.\n", name);
			cl.cinematictime = 0;
		}
		else
		{
			memcpy (cl.cinematicpalette, palette, sizeof(cl.cinematicpalette));
			Z_Free (palette);
		}
		return;
	}

	if (SCR_PlayOgvCinematic (arg))
		return;

	Com_sprintf (name, sizeof(name), "video/%s", arg);
	FS_FOpenFile (name, &cl.cinematic_file);
	if (!cl.cinematic_file)
	{
//		Com_Error (ERR_DROP, "Cinematic %s not found.\n", name);
		SCR_FinishCinematic ();
		cl.cinematictime = 0;	// done
		return;
	}

	SCR_EndLoadingPlaque ();

	cls.state = ca_active;

	FS_Read (&width, 4, cl.cinematic_file);
	FS_Read (&height, 4, cl.cinematic_file);
	cin.width = LittleLong(width);
	cin.height = LittleLong(height);

	FS_Read (&cin.s_rate, 4, cl.cinematic_file);
	cin.s_rate = LittleLong(cin.s_rate);
	FS_Read (&cin.s_width, 4, cl.cinematic_file);
	cin.s_width = LittleLong(cin.s_width);
	FS_Read (&cin.s_channels, 4, cl.cinematic_file);
	cin.s_channels = LittleLong(cin.s_channels);

	Huff1TableInit ();

	// switch up to 22 khz sound if necessary
	old_khz = Cvar_VariableValue ("s_khz");
	if (old_khz != cin.s_rate/1000)
	{
		cin.restart_sound = true;
		Cvar_SetValue ("s_khz", cin.s_rate/1000);
		CL_Snd_Restart_f ();
		Cvar_SetValue ("s_khz", old_khz);
	}

	cl.cinematicframe = 0;
	cin.pic = SCR_ReadNextFrame ();
	cl.cinematictime = Sys_Milliseconds ();
}
