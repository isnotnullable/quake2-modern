/*
Copyright (C) 2026 Quake 2 modern contributors

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

See the GNU General Public License for more details.
*/
// gamedata.c -- finds the player's own Quake II game data, so a build of
// Q2 Modern can be unpacked anywhere and played without copying pak files.
//
// Q2 Modern ships the engine only.  When there's no baseq2/pak0.pak next to
// it, it looks for an installed copy of the game:
//   1. the folder found last time (gamedata.txt next to the game)
//   2. Steam: every library in libraryfolders.vdf, "steamapps/common/Quake 2"
//      (the 2023 release keeps the original game's files in its baseq2)
//   3. GOG (Windows: the GOG.com\Games registry keys)
//   4. common install folders
//   5. otherwise it asks, with a folder picker
// The folder found is used read-only, through the engine's "cddir" search
// path: saves, config.cfg and screenshots stay next to Q2 Modern.

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#endif

#define GAMEDATA_FILE	"gamedata.txt"
#define MAX_GD_PATH		1024

int Sys_IsGameDataDir (const char *dir);

static void GD_Copy (char *dst, const char *src, int size)
{
	strncpy (dst, src, size - 1);
	dst[size - 1] = 0;
}

static void GD_Strip (char *s)
{
	int		n = (int)strlen (s);

	while (n > 0 && (s[n-1] == '\n' || s[n-1] == '\r' || s[n-1] == ' '
		|| s[n-1] == '/' || s[n-1] == '\\'))
		s[--n] = 0;
}

/*
==================
Sys_IsGameDataDir

1 if dir/baseq2/pak0.pak is a Quake II pak file.  The demo's pak counts.
==================
*/
int Sys_IsGameDataDir (const char *dir)
{
	char			path[MAX_GD_PATH + 32];
	unsigned char	hdr[12];
	FILE			*f;
	long			size;
	int				ok;

	if (!dir || !dir[0] || strlen (dir) > MAX_GD_PATH)
		return 0;
	SDL_snprintf (path, sizeof(path), "%s/baseq2/pak0.pak", dir);
	f = fopen (path, "rb");
	if (!f)
		return 0;
	ok = fread (hdr, 1, sizeof(hdr), f) == sizeof(hdr) && !memcmp (hdr, "PACK", 4);
	fseek (f, 0, SEEK_END);
	size = ftell (f);
	fclose (f);
	return ok && size > 1000000;
}

static int GD_Try (const char *dir, char *out, int size)
{
	char	d[MAX_GD_PATH];

	GD_Copy (d, dir, sizeof(d));
	GD_Strip (d);
	if (!Sys_IsGameDataDir (d))
		return 0;
	GD_Copy (out, d, size);
	return 1;
}

// <library>/steamapps/common/Quake 2
static int GD_TrySteamLibrary (const char *lib, char *out, int size)
{
	char	d[MAX_GD_PATH];

	SDL_snprintf (d, sizeof(d), "%s/steamapps/common/Quake 2", lib);
	return GD_Try (d, out, size);
}

// a Steam folder and every library its libraryfolders.vdf lists:
// lines like   "path"		"G:\\Games\\SteamLibrary"
static int GD_TrySteam (const char *steam, char *out, int size)
{
	char	vdf[MAX_GD_PATH + 64], line[2048];
	FILE	*f;

	if (GD_TrySteamLibrary (steam, out, size))
		return 1;
	SDL_snprintf (vdf, sizeof(vdf), "%s/steamapps/libraryfolders.vdf", steam);
	f = fopen (vdf, "r");
	if (!f)
		return 0;
	while (fgets (line, sizeof(line), f))
	{
		char	path[MAX_GD_PATH], *s, *d;

		s = strstr (line, "\"path\"");
		if (!s)
			continue;
		s = strchr (s + 6, '"');
		if (!s)
			continue;
		s++;
		d = path;
		while (*s && *s != '"' && d < path + sizeof(path) - 1)
		{
			if (s[0] == '\\' && s[1] == '\\')
				s++;		// vdf escapes backslashes
			*d++ = *s++;
		}
		*d = 0;
		if (GD_TrySteamLibrary (path, out, size))
		{
			fclose (f);
			return 1;
		}
	}
	fclose (f);
	return 0;
}

#ifdef _WIN32

static int GD_RegString (HKEY root, const char *key, const char *value, char *out, int size)
{
	HKEY	h;
	DWORD	len = size - 1, type;
	int		ok;

	if (RegOpenKeyExA (root, key, 0, KEY_READ, &h) != ERROR_SUCCESS)
		return 0;
	ok = RegQueryValueExA (h, value, NULL, &type, (LPBYTE)out, &len) == ERROR_SUCCESS
		&& type == REG_SZ;
	RegCloseKey (h);
	if (!ok)
		return 0;
	out[len < (DWORD)size ? len : (DWORD)size - 1] = 0;
	return 1;
}

static int GD_Search (char *out, int size)
{
	static const char *gogroots[] = {
		"SOFTWARE\\WOW6432Node\\GOG.com\\Games", "SOFTWARE\\GOG.com\\Games" };
	static const char *common[] = {
		"C:\\Program Files (x86)\\Steam",			// Steam libraries, no registry
		"C:\\Program Files\\Steam",
		NULL,
		"C:\\GOG Games\\Quake II",
		"C:\\Program Files (x86)\\GOG Galaxy\\Games\\Quake II",
		"C:\\Program Files (x86)\\GOG.com\\Quake II",
		"C:\\Quake2", "C:\\Quake II", "C:\\Games\\Quake2", "C:\\Games\\Quake II",
		"C:\\Program Files (x86)\\Quake II", "C:\\Program Files\\Quake II",
		"C:\\Program Files (x86)\\Quake2", "C:\\Program Files\\Quake2",
		NULL };
	char	steam[MAX_GD_PATH], path[MAX_GD_PATH], name[256];
	HKEY	h;
	DWORD	i, n;
	int		r, k;

	// Steam
	if (GD_RegString (HKEY_CURRENT_USER, "Software\\Valve\\Steam", "SteamPath", steam, sizeof(steam))
		&& GD_TrySteam (steam, out, size))
		return 1;

	// GOG: every installed game's path; Quake II's has baseq2
	for (r = 0 ; r < 2 ; r++)
	{
		if (RegOpenKeyExA (HKEY_LOCAL_MACHINE, gogroots[r], 0, KEY_READ, &h) != ERROR_SUCCESS)
			continue;
		for (i = 0 ; ; i++)
		{
			char	key[512];

			n = sizeof(name);
			if (RegEnumKeyExA (h, i, name, &n, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
				break;
			SDL_snprintf (key, sizeof(key), "%s\\%s", gogroots[r], name);
			if (GD_RegString (HKEY_LOCAL_MACHINE, key, "path", path, sizeof(path))
				&& GD_Try (path, out, size))
			{
				RegCloseKey (h);
				return 1;
			}
		}
		RegCloseKey (h);
	}

	// common folders: Steam installs first, then game folders
	for (k = 0 ; common[k] ; k++)
		if (GD_TrySteam (common[k], out, size))
			return 1;
	for (k++ ; common[k] ; k++)
		if (GD_Try (common[k], out, size))
			return 1;
	return 0;
}

#else

static int GD_Search (char *out, int size)
{
	static const char *steams[] = {
		"/.steam/steam", "/.local/share/Steam",
		"/.var/app/com.valvesoftware.Steam/.local/share/Steam",
		"/snap/steam/common/.local/share/Steam",
		"/Library/Application Support/Steam",
		NULL };
	static const char *common[] = {
		"/.quake2", "/quake2", "/Games/Quake2", "/Games/Quake II",
		"/GOG Games/Quake II", "/Applications/Quake II", NULL };
	const char	*home = getenv ("HOME");
	char		d[MAX_GD_PATH];
	int			k;

	if (!home || !home[0])
		home = "";
	for (k = 0 ; steams[k] ; k++)
	{
		SDL_snprintf (d, sizeof(d), "%s%s", home, steams[k]);
		if (GD_TrySteam (d, out, size))
			return 1;
	}
	for (k = 0 ; common[k] ; k++)
	{
		SDL_snprintf (d, sizeof(d), "%s%s", home, common[k]);
		if (GD_Try (d, out, size))
			return 1;
	}
	return GD_Try ("/usr/share/games/quake2", out, size)
		|| GD_Try ("/usr/local/share/games/quake2", out, size)
		|| GD_Try ("/opt/quake2", out, size);
}

#endif

/*
==============================================================================

ASKING

==============================================================================
*/

static volatile int		gd_picked;		// 0 waiting, 1 chosen, -1 cancelled
static char				gd_pick[MAX_GD_PATH];

static void SDLCALL GD_FolderPicked (void *userdata, const char * const *list, int filter)
{
	(void)userdata;
	(void)filter;
	if (list && list[0])
	{
		GD_Copy (gd_pick, list[0], sizeof(gd_pick));
		gd_picked = 1;
	}
	else
		gd_picked = -1;
}

// the folder picker; 1 and the folder in out if one was chosen
static int GD_PickFolder (char *out, int size)
{
	gd_picked = 0;
	SDL_ShowOpenFolderDialog (GD_FolderPicked, NULL, NULL, NULL, false);
	while (!gd_picked)
	{
		SDL_PumpEvents ();
		SDL_Delay (20);
	}
	if (gd_picked < 0)
		return 0;
	GD_Copy (out, gd_pick, size);
	return 1;
}

#define STORE_URL	"https://isnotnullable.github.io/quake2-modern/#game-data"

static int GD_Ask (char *out, int size)
{
	SDL_MessageBoxButtonData buttons[] = {
		{ SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Pick folder" },
		{ 0, 2, "Where to get it" },
		{ SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Quit" } };
	SDL_MessageBoxData box;
	const char	*msg =
		"Q2 Modern needs the game data from your own copy of Quake II "
		"(Steam, GOG, CD or the demo), and it couldn't find one.\n\n"
		"Pick the folder that holds the game's baseq2 folder. Nothing is "
		"copied: the game reads it from there.";
	int			id, ok = 0;

	// no display (a server, a test run): just carry on without
	if (!SDL_InitSubSystem (SDL_INIT_VIDEO))
		return 0;
	for (;;)
	{
		memset (&box, 0, sizeof(box));
		box.flags = SDL_MESSAGEBOX_INFORMATION;
		box.title = "Q2 Modern: find Quake II";
		box.message = msg;
		box.numbuttons = 3;
		box.buttons = buttons;
		id = 0;
		if (!SDL_ShowMessageBox (&box, &id))
			break;
		if (id == 0)
		{
			ok = -1;
			break;
		}
		if (id == 2)
		{
			SDL_OpenURL (STORE_URL);
			continue;
		}
		if (!GD_PickFolder (out, size))
			continue;
		GD_Strip (out);
		// the baseq2 folder itself, or the folder above it
		if (Sys_IsGameDataDir (out))
		{
			ok = 1;
			break;
		}
		{
			char	*slash = strrchr (out, '/'), *bslash = strrchr (out, '\\');

			if (bslash > slash)
				slash = bslash;
			if (slash && !SDL_strcasecmp (slash + 1, "baseq2"))
			{
				*slash = 0;
				if (Sys_IsGameDataDir (out))
				{
					ok = 1;
					break;
				}
			}
		}
		msg = "That folder has no baseq2\\pak0.pak.\n\n"
			"Pick the Quake II folder: the one that holds baseq2 "
			"(for Steam: steamapps\\common\\Quake 2).";
	}
	SDL_QuitSubSystem (SDL_INIT_VIDEO);
	return ok;
}

/*
==================
Sys_FindGameData

Called before the engine starts, in the game's own folder.  Returns 1 and
the folder to read the game data from in out (empty when baseq2/pak0.pak
is right here), 0 if none was found (the engine then starts as it always
did), or -1 if the player chose Quit.
==================
*/
int Sys_FindGameData (int may_ask, char *out, int size)
{
	char	saved[MAX_GD_PATH];
	FILE	*f;

	out[0] = 0;
	if (Sys_IsGameDataDir ("."))
		return 1;

	f = fopen (GAMEDATA_FILE, "r");
	if (f)
	{
		saved[0] = 0;
		if (fgets (saved, sizeof(saved), f))
		{
			fclose (f);
			if (GD_Try (saved, out, size))
				return 1;
		}
		else
			fclose (f);
	}

	if (!GD_Search (out, size))
	{
		int	asked = may_ask ? GD_Ask (out, size) : 0;

		if (asked <= 0)
		{
			out[0] = 0;
			return asked;
		}
	}

	f = fopen (GAMEDATA_FILE, "w");
	if (f)
	{
		fprintf (f, "%s\n", out);
		fclose (f);
	}
	return 1;
}

/*
==================
Sys_ForgetGameData

Drops the folder found, so the next start looks again.
==================
*/
void Sys_ForgetGameData (void)
{
	remove (GAMEDATA_FILE);
}
