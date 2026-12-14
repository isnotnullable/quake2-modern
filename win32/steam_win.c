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
// steam_win.c -- find the Steam install of the 2023 Quake II remaster, so
// its HD cinematics can be played from where they are (nothing is copied).

#include <windows.h>
#include <stdio.h>
#include <string.h>

#define REMASTER_VIDEO	"steamapps\\common\\Quake 2\\rerelease\\baseq2\\video"

static int DirHasVideos (const char *dir)
{
	char	test[MAX_PATH];
	DWORD	attr;

	_snprintf (test, sizeof(test), "%s\\ntro.ogv", dir);
	test[sizeof(test)-1] = 0;
	attr = GetFileAttributesA (test);
	return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

static int TryLibrary (const char *library, char *out, int size)
{
	char	dir[MAX_PATH];
	char	*p;

	_snprintf (dir, sizeof(dir), "%s\\" REMASTER_VIDEO, library);
	dir[sizeof(dir)-1] = 0;
	for (p = dir ; *p ; p++)
		if (*p == '/')
			*p = '\\';
	if (!DirHasVideos (dir))
		return 0;
	strncpy (out, dir, size - 1);
	out[size-1] = 0;
	return 1;
}

/*
Sys_FindRemasterVideoDir

Looks in the Steam folder (from the registry) and in every library listed in
its steamapps\libraryfolders.vdf.  Returns 1 and the video folder in out.
*/
int Sys_FindRemasterVideoDir (char *out, int size)
{
	HKEY	key;
	char	steam[MAX_PATH], vdf[MAX_PATH + 64], line[1024];
	DWORD	len = sizeof(steam), type;
	FILE	*f;
	int		ok;

	if (RegOpenKeyExA (HKEY_CURRENT_USER, "Software\\Valve\\Steam", 0, KEY_READ, &key) != ERROR_SUCCESS)
		return 0;
	ok = RegQueryValueExA (key, "SteamPath", NULL, &type, (LPBYTE)steam, &len) == ERROR_SUCCESS && type == REG_SZ;
	RegCloseKey (key);
	if (!ok)
		return 0;
	steam[sizeof(steam)-1] = 0;

	if (TryLibrary (steam, out, size))
		return 1;

	// other Steam libraries: lines like   "path"		"G:\\Games\\SteamLibrary"
	_snprintf (vdf, sizeof(vdf), "%s\\steamapps\\libraryfolders.vdf", steam);
	vdf[sizeof(vdf)-1] = 0;
	f = fopen (vdf, "r");
	if (!f)
		return 0;
	while (fgets (line, sizeof(line), f))
	{
		char	path[MAX_PATH], *s, *d;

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
		if (TryLibrary (path, out, size))
		{
			fclose (f);
			return 1;
		}
	}
	fclose (f);
	return 0;
}
