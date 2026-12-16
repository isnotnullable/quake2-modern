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
// links_sdl.c -- q2modern:// links.  An invite link
// (https://isnotnullable.github.io/quake2-modern/join/#<host:port>) opens
// q2modern://connect/<host:port>, which the system hands to the game:
//   - the game registers the q2modern scheme for the current user
//     (HKCU\Software\Classes on Windows, an x-scheme-handler .desktop file
//     on Linux; macOS isn't registered, the game isn't an app bundle)
//   - started with a link, it connects to that address
//   - if the game is already running, the new copy passes the address to it
//     through a file next to the game and quits
// Plain C; no engine code, so tools/discord-mock can test it.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../client/discord_rpc.h"

#define LINK_SCHEME		"q2modern"
#define PENDING_FILE	"pending-connect.txt"

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#endif

static int L_StrNCaseCmp (const char *a, const char *b, int n)
{
	for ( ; n > 0 ; n--, a++, b++)
	{
		int ca = *a, cb = *b;

		if (ca >= 'A' && ca <= 'Z') ca += 32;
		if (cb >= 'A' && cb <= 'Z') cb += 32;
		if (ca != cb)
			return ca - cb;
		if (!ca)
			return 0;
	}
	return 0;
}

/*
==================
Sys_IsLink

1 if a command-line argument is a q2modern: link.
==================
*/
int Sys_IsLink (const char *arg)
{
	return !L_StrNCaseCmp (arg, LINK_SCHEME ":", (int)strlen (LINK_SCHEME) + 1);
}

/*
==================
Sys_LinkAddress

"q2modern://connect/203.0.113.5:27910/" -> "203.0.113.5:27910".  Also takes
"q2modern:connect/...", "q2modern://<addr>" and a "%3A" for the colon, as
some browsers write it.  The address is checked as strictly as a Discord
join secret, since it goes to "connect".  1 if valid.
==================
*/
int Sys_LinkAddress (const char *link, char *out, int size)
{
	char		buf[300], secret[320], *d;
	const char	*p;

	if (!Sys_IsLink (link) || strlen (link) >= sizeof(buf))
		return 0;
	p = link + strlen (LINK_SCHEME) + 1;
	while (*p == '/')
		p++;
	if (!L_StrNCaseCmp (p, "connect/", 8))
		p += 8;
	else if (!L_StrNCaseCmp (p, "connect?", 8))
		p += 8;

	// copy, turning %3A into ':' and stopping at '/', '?' or '#'
	for (d = buf ; *p && *p != '/' && *p != '?' && *p != '#' && d < buf + sizeof(buf) - 1 ; )
	{
		if (p[0] == '%' && p[1] == '3' && (p[2] == 'a' || p[2] == 'A'))
		{
			*d++ = ':';
			p += 3;
		}
		else
			*d++ = *p++;
	}
	*d = 0;
	snprintf (secret, sizeof(secret), "%s%s", DRPC_SECRET_PREFIX, buf);
	return DRPC_ParseSecret (secret, out, size);
}

/*
==============================================================================

ONE COPY AT A TIME

==============================================================================
*/

#ifdef _WIN32
static HANDLE	instance_mutex;

// a mutex per install folder, so two separate installs don't collide
int Sys_FirstInstance (void)
{
	char	name[MAX_PATH + 32], dir[MAX_PATH];
	DWORD	n;
	unsigned	h;

	n = GetCurrentDirectoryA (sizeof(dir), dir);
	if (!n || n >= sizeof(dir))
		strcpy (dir, ".");
	CharLowerA (dir);
	h = DRPC_Hash (dir);
	sprintf (name, "Local\\q2modern-%08x", h);
	instance_mutex = CreateMutexA (NULL, FALSE, name);
	if (!instance_mutex)
		return 1;
	return GetLastError () != ERROR_ALREADY_EXISTS;
}
#else
static int	instance_fd = -1;

int Sys_FirstInstance (void)
{
	instance_fd = open (".q2modern.lock", O_RDWR | O_CREAT, 0644);
	if (instance_fd < 0)
		return 1;
	if (flock (instance_fd, LOCK_EX | LOCK_NB) == 0)
		return 1;
	close (instance_fd);
	instance_fd = -1;
	return 0;
}
#endif

/*
==================
Sys_PassLink

The second copy hands the address to the running one.
==================
*/
int Sys_PassLink (const char *address)
{
	FILE	*f = fopen (PENDING_FILE ".tmp", "w");

	if (!f)
		return 0;
	fprintf (f, "%s\n", address);
	fclose (f);
	remove (PENDING_FILE);
	return rename (PENDING_FILE ".tmp", PENDING_FILE) == 0;
}

/*
==================
Sys_TakePassedLink

The running copy picks it up: 1 and a checked address, once.
==================
*/
int Sys_TakePassedLink (char *out, int size)
{
	char	line[300], secret[320];
	FILE	*f = fopen (PENDING_FILE, "r");
	int		ok = 0;

	if (!f)
		return 0;
	if (fgets (line, sizeof(line), f))
	{
		line[strcspn (line, "\r\n")] = 0;
		snprintf (secret, sizeof(secret), "%s%s", DRPC_SECRET_PREFIX, line);
		ok = DRPC_ParseSecret (secret, out, size);
	}
	fclose (f);
	remove (PENDING_FILE);
	return ok;
}

/*
==============================================================================

REGISTERING THE SCHEME

==============================================================================
*/

#ifdef _WIN32
int Sys_RegisterLinks (int on)
{
	char	exe[MAX_PATH], cmd[MAX_PATH + 16], cur[MAX_PATH + 16];
	HKEY	h;
	DWORD	len = sizeof(cur), type;
	const char	*key = "Software\\Classes\\" LINK_SCHEME;
	const char	*cmdkey = "Software\\Classes\\" LINK_SCHEME "\\shell\\open\\command";

	if (!on)
	{
		RegDeleteTreeA (HKEY_CURRENT_USER, key);
		RegDeleteKeyA (HKEY_CURRENT_USER, key);
		return 1;
	}
	if (!GetModuleFileNameA (NULL, exe, sizeof(exe)) || strlen (exe) >= sizeof(exe) - 1)
		return 0;
	sprintf (cmd, "\"%s\" \"%%1\"", exe);

	// already pointing here: nothing to write
	if (RegOpenKeyExA (HKEY_CURRENT_USER, cmdkey, 0, KEY_READ, &h) == ERROR_SUCCESS)
	{
		int same = RegQueryValueExA (h, NULL, NULL, &type, (LPBYTE)cur, &len) == ERROR_SUCCESS
			&& type == REG_SZ && len <= sizeof(cur) && !strcmp (cur, cmd);

		RegCloseKey (h);
		if (same)
			return 1;
	}

	if (RegCreateKeyExA (HKEY_CURRENT_USER, key, 0, NULL, 0, KEY_WRITE, NULL, &h, NULL) != ERROR_SUCCESS)
		return 0;
	RegSetValueExA (h, NULL, 0, REG_SZ, (const BYTE *)"URL:Q2 Modern invite", 21);
	RegSetValueExA (h, "URL Protocol", 0, REG_SZ, (const BYTE *)"", 1);
	RegCloseKey (h);
	if (RegCreateKeyExA (HKEY_CURRENT_USER, cmdkey, 0, NULL, 0, KEY_WRITE, NULL, &h, NULL) != ERROR_SUCCESS)
		return 0;
	RegSetValueExA (h, NULL, 0, REG_SZ, (const BYTE *)cmd, (DWORD)strlen (cmd) + 1);
	RegCloseKey (h);
	return 1;
}
#elif defined __linux__
int Sys_RegisterLinks (int on)
{
	char		exe[1024], dir[1024], path[1200], want[2600], have[2600];
	const char	*home = getenv ("HOME"), *data = getenv ("XDG_DATA_HOME");
	char		*slash;
	ssize_t		n;
	size_t		got;
	FILE		*f;

	if (data && *data)
		snprintf (dir, sizeof(dir), "%s/applications", data);
	else if (home && *home)
		snprintf (dir, sizeof(dir), "%s/.local/share/applications", home);
	else
		return 0;
	snprintf (path, sizeof(path), "%s/" LINK_SCHEME ".desktop", dir);
	if (!on)
	{
		remove (path);
		return 1;
	}

	n = readlink ("/proc/self/exe", exe, sizeof(exe) - 1);
	if (n <= 0)
		return 0;
	exe[n] = 0;
	if (strchr (exe, '"') || strchr (exe, '\n') || strchr (exe, '%'))
		return 0;
	snprintf (want, sizeof(want), "[Desktop Entry]\nName=Q2 Modern\n"
		"Exec=\"%s\" %%u\n", exe);
	slash = strrchr (exe, '/');
	if (slash)
	{
		*slash = 0;
		snprintf (want + strlen (want), sizeof(want) - strlen (want), "Path=%s\n", exe);
	}
	snprintf (want + strlen (want), sizeof(want) - strlen (want),
		"Type=Application\nNoDisplay=true\nCategories=Games;\n"
		"MimeType=x-scheme-handler/" LINK_SCHEME ";\n");

	// already there: don't run xdg-mime on every start
	f = fopen (path, "r");
	if (f)
	{
		got = fread (have, 1, sizeof(have) - 1, f);
		have[got] = 0;
		fclose (f);
		if (!strcmp (have, want))
			return 1;
	}

	mkdir (dir, 0755);
	f = fopen (path, "w");
	if (!f)
		return 0;
	fputs (want, f);
	fclose (f);
	return system ("xdg-mime default " LINK_SCHEME ".desktop x-scheme-handler/"
		LINK_SCHEME " >/dev/null 2>&1") == 0;
}
#else
int Sys_RegisterLinks (int on)
{
	(void)on;
	return 0;
}
#endif
