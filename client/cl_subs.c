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
/*
=======================================================================

SUBTITLES (cl_subtitles 1)

What is said, nothing more: the spoken lines of the game's sounds and of
the cinematics.  Off by default and off in Pure Q2.  The text is made on
the player's own PC from their own game files by tools/subtitles and is
never stored in this repository:

  subtitles/sounds.txt        one line per spoken sound:
                                world/v_bas1.wav  The text that is said.
  subtitles/video/<name>.srt  a cinematic's lines (SubRip), e.g. ntro.srt

Both are read through the game file system (baseq2/subtitles/ or a mod's).
A spoken sound shows its line at the bottom of the screen for as long as it
plays, when it is heard: a sound for everyone (no attenuation), your own,
or one within earshot.
=======================================================================
*/

#include "client.h"

static cvar_t	*cl_subtitles;

static void Q_strncpyz (char *dest, const char *src, int size)
{
	strncpy (dest, src, size - 1);
	dest[size - 1] = 0;
}

static void Q_strncatz (char *dest, const char *src, int size)
{
	int len = strlen (dest);

	if (len < size - 1)
		Q_strncpyz (dest + len, src, size - len);
}

#define MAX_SUB_SOUNDS		512
#define MAX_SUB_TEXT		256

typedef struct
{
	char	sound[MAX_QPATH];
	char	text[MAX_SUB_TEXT];
} subsound_t;

static subsound_t	*subsounds;
static int			num_subsounds;
static char			subs_gamedir[MAX_OSPATH];	// the game the table was read for
static qboolean		subs_loaded;

// lines on screen
#define MAX_SHOWN	3
typedef struct
{
	char	text[MAX_SUB_TEXT];
	int		until;			// cls.realtime
} shownsub_t;
static shownsub_t	shown[MAX_SHOWN];

// the cinematic's lines
#define MAX_CUES	256
typedef struct
{
	int		start, end;		// ms from the start of the video
	char	text[MAX_SUB_TEXT];
} cue_t;
static cue_t	*cues;
static int		num_cues;
static char		cues_name[MAX_QPATH];

/*
=================
Subs_LoadSounds
=================
*/
static void Subs_LoadSounds (void)
{
	char	*buf, *s, *line, *end;
	int		len;

	subs_loaded = true;
	Q_strncpyz (subs_gamedir, FS_Gamedir (), sizeof(subs_gamedir));
	num_subsounds = 0;

	len = FS_LoadFile ("subtitles/sounds.txt", (void **)&buf);
	if (!buf)
		return;
	if (!subsounds)
		subsounds = Z_Malloc (sizeof(subsound_t) * MAX_SUB_SOUNDS);

	// a NUL-terminated copy to walk
	s = Z_Malloc (len + 1);
	memcpy (s, buf, len);
	s[len] = 0;
	FS_FreeFile (buf);

	for (line = s; line && *line && num_subsounds < MAX_SUB_SOUNDS; line = end)
	{
		char *text, *cr;

		end = strchr (line, '\n');
		if (end)
			*end++ = 0;
		if ((cr = strchr (line, '\r')) != NULL)
			*cr = 0;
		while (*line == ' ' || *line == '\t')
			line++;
		if (!*line || (line[0] == '/' && line[1] == '/') || *line == '#')
			continue;

		text = line;
		while (*text && *text != ' ' && *text != '\t')
			text++;
		if (!*text)
			continue;
		*text++ = 0;
		while (*text == ' ' || *text == '\t')
			text++;
		if (!*text)
			continue;

		Q_strncpyz (subsounds[num_subsounds].sound, line, MAX_QPATH);
		Q_strncpyz (subsounds[num_subsounds].text, text, MAX_SUB_TEXT);
		num_subsounds++;
	}
	Z_Free (s);
	Com_DPrintf ("subtitles: %i spoken sounds\n", num_subsounds);
}

static qboolean Subs_On (void)
{
	if (!cl_subtitles || !cl_subtitles->value)
		return false;
	if (!subs_loaded || strcmp (subs_gamedir, FS_Gamedir ()))
		Subs_LoadSounds ();
	return true;
}

/*
=================
CL_SubtitleSound

From S_StartSound.  name is the sound's path under sound/.
=================
*/
void CL_SubtitleSound (const char *name, vec3_t origin, int entnum, float attenuation, int msec)
{
	int		i, match, slot;

	if (!Subs_On () || !num_subsounds || !name)
		return;

	for (match = 0; match < num_subsounds; match++)
		if (!Q_stricmp (subsounds[match].sound, name))
			break;
	if (match == num_subsounds)
		return;

	// heard?  a full-volume sound reaches about 1000 units at ATTN_NORM
	if (origin && attenuation > 0 && entnum != cl.playernum + 1)
	{
		vec3_t	delta;

		VectorSubtract (origin, cl.refdef.vieworg, delta);
		if (VectorLength (delta) * attenuation > 1000)
			return;
	}

	// the same line again just stays up longer
	for (slot = 0; slot < MAX_SHOWN; slot++)
		if (shown[slot].until > cls.realtime && !strcmp (shown[slot].text, subsounds[match].text))
			break;
	if (slot == MAX_SHOWN)
	{
		// the oldest goes
		slot = 0;
		for (i = 1; i < MAX_SHOWN; i++)
			if (shown[i].until < shown[slot].until)
				slot = i;
		Q_strncpyz (shown[slot].text, subsounds[match].text, MAX_SUB_TEXT);
	}

	if (msec < 1500)
		msec = 1500;
	shown[slot].until = cls.realtime + msec + 500;
}

/*
=================
Subtitle drawing: centred lines with a dark band behind each, wrapped
to the screen
=================
*/
static int Subs_DrawText (const char *text, int y)
{
	char	line[128];
	int		maxchars = viddef.width / 8 - 4, n, lines = 0;
	const char *p = text;

	if (maxchars > (int)sizeof(line) - 1)
		maxchars = sizeof(line) - 1;
	if (maxchars < 8)
		return 0;

	while (*p)
	{
		n = strlen (p);
		if (n > maxchars)
		{
			// break at the last space that fits
			n = maxchars;
			while (n > 0 && p[n] != ' ')
				n--;
			if (!n)
				n = maxchars;
		}
		memcpy (line, p, n);
		line[n] = 0;
		p += n;
		while (*p == ' ')
			p++;

		{
			int x = (viddef.width - n * 8) / 2, i;

			re.DrawFill (x - 4, y - 2, n * 8 + 8, 12, 0);
			for (i = 0; i < n; i++)
				re.DrawChar (x + i * 8, y, line[i]);
		}
		y += 12;
		lines++;
	}
	return lines;
}

static int Subs_CountLines (const char *text)
{
	int maxchars = viddef.width / 8 - 4;
	int len = strlen (text);

	if (maxchars < 8)
		return 0;
	return (len + maxchars - 1) / maxchars;
}

/*
=================
CL_DrawSubtitles

In game, above the status bar.
=================
*/
void CL_DrawSubtitles (void)
{
	int		i, n = 0, y;

	if (!cl_subtitles || !cl_subtitles->value)
		return;

	for (i = 0; i < MAX_SHOWN; i++)
		if (shown[i].until > cls.realtime)
			n += Subs_CountLines (shown[i].text);
	if (!n)
		return;

	y = viddef.height - 72 - n * 12;
	for (i = 0; i < MAX_SHOWN; i++)
		if (shown[i].until > cls.realtime)
			y += Subs_DrawText (shown[i].text, y) * 12;
}

/*
=================
Cinematic subtitles (SubRip)
=================
*/
static int Subs_ParseTime (const char *s)
{
	int h, m, sec, ms;

	if (sscanf (s, "%d:%d:%d%*[,.]%d", &h, &m, &sec, &ms) != 4)
		return -1;
	return ((h * 60 + m) * 60 + sec) * 1000 + ms;
}

static void Subs_LoadCues (const char *name)
{
	char	path[MAX_QPATH], *buf, *s, *line, *end, *arrow;
	int		len;
	cue_t	*cue = NULL;

	Q_strncpyz (cues_name, name, sizeof(cues_name));
	num_cues = 0;

	Com_sprintf (path, sizeof(path), "subtitles/video/%s.srt", name);
	len = FS_LoadFile (path, (void **)&buf);
	if (!buf)
		return;
	if (!cues)
		cues = Z_Malloc (sizeof(cue_t) * MAX_CUES);

	s = Z_Malloc (len + 1);
	memcpy (s, buf, len);
	s[len] = 0;
	FS_FreeFile (buf);

	for (line = s; line && *line; line = end)
	{
		char *cr;

		end = strchr (line, '\n');
		if (end)
			*end++ = 0;
		if ((cr = strchr (line, '\r')) != NULL)
			*cr = 0;

		if ((arrow = strstr (line, "-->")) != NULL)
		{
			if (num_cues >= MAX_CUES)
				break;
			cue = &cues[num_cues];
			cue->start = Subs_ParseTime (line);
			cue->end = Subs_ParseTime (arrow + 3 + strspn (arrow + 3, " "));
			cue->text[0] = 0;
			if (cue->start >= 0 && cue->end > cue->start)
				num_cues++;
			else
				cue = NULL;
		}
		else if (!*line)
			cue = NULL;		// a blank line ends a cue
		else if (cue)
		{
			// the cue's text lines, joined with spaces
			if (cue->text[0])
				Q_strncatz (cue->text, " ", MAX_SUB_TEXT);
			Q_strncatz (cue->text, line, MAX_SUB_TEXT);
		}
	}
	Z_Free (s);
}

/*
=================
CL_DrawCinematicSubtitles

name: the cinematic without its extension; msec: time into it.
=================
*/
void CL_DrawCinematicSubtitles (const char *name, int msec)
{
	int i, y;

	if (!Subs_On () || !name || !name[0])
		return;
	if (Q_stricmp (cues_name, name))
		Subs_LoadCues (name);

	for (i = 0; i < num_cues; i++)
	{
		if (msec >= cues[i].start && msec < cues[i].end)
		{
			y = viddef.height - 40 - Subs_CountLines (cues[i].text) * 12;
			Subs_DrawText (cues[i].text, y);
			return;
		}
	}
}

/*
=================
CL_Subtitles_Init
=================
*/
static void CL_SubtitlesReload_f (void)
{
	subs_loaded = false;
	cues_name[0] = 0;
	if (Subs_On ())
		Com_Printf ("subtitles: %i spoken sounds\n", num_subsounds);
}

void CL_Subtitles_Init (void)
{
	cl_subtitles = Cvar_Get ("cl_subtitles", "0", CVAR_ARCHIVE);
	Cmd_AddCommand ("subtitles_reload", CL_SubtitlesReload_f);
}
