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
// discord_ipc.c -- the connection to a running Discord app: the named pipe
// \\?\pipe\discord-ipc-N on Windows, the Unix socket discord-ipc-N in the
// runtime or temp directory elsewhere.  Everything is non-blocking, and a
// missing Discord is simply "not connected".  Plain C, no engine code.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../client/discord_rpc.h"

static int AllDigits (const char *s)
{
	if (!*s || strlen (s) > 24)
		return 0;
	for ( ; *s ; s++)
		if (*s < '0' || *s > '9')
			return 0;
	return 1;
}

#ifdef _WIN32

#include <windows.h>

static HANDLE	pipe_handle = INVALID_HANDLE_VALUE;

int DIPC_Open (void)
{
	char	name[64];
	int		i;

	DIPC_Close ();
	for (i = 0 ; i < 10 ; i++)
	{
		sprintf (name, "\\\\?\\pipe\\discord-ipc-%d", i);
		pipe_handle = CreateFileA (name, GENERIC_READ | GENERIC_WRITE, 0, NULL,
			OPEN_EXISTING, 0, NULL);
		if (pipe_handle != INVALID_HANDLE_VALUE)
			return 1;
	}
	return 0;
}

void DIPC_Close (void)
{
	if (pipe_handle != INVALID_HANDLE_VALUE)
		CloseHandle (pipe_handle);
	pipe_handle = INVALID_HANDLE_VALUE;
}

int DIPC_Write (const void *data, int len)
{
	DWORD	done;

	if (pipe_handle == INVALID_HANDLE_VALUE)
		return 0;
	if (!WriteFile (pipe_handle, data, len, &done, NULL) || (int)done != len)
		return 0;
	return 1;
}

int DIPC_Read (void *data, int len)
{
	DWORD	avail = 0, done = 0;

	if (pipe_handle == INVALID_HANDLE_VALUE)
		return -1;
	if (!PeekNamedPipe (pipe_handle, NULL, 0, NULL, &avail, NULL))
		return -1;
	if (!avail)
		return 0;
	if (avail > (DWORD)len)
		avail = len;
	if (!ReadFile (pipe_handle, data, avail, &done, NULL))
		return -1;
	return (int)done;
}

int DIPC_Pid (void)
{
	return (int)GetCurrentProcessId ();
}

// HKCU\Software\Classes\discord-<appid>, as Discord's own libraries set it
int DIPC_RegisterScheme (const char *appid, int on)
{
	char	key[96], exe[MAX_PATH], cmd[MAX_PATH + 8], desc[96];
	HKEY	h;

	if (!AllDigits (appid))
		return 0;
	sprintf (key, "Software\\Classes\\discord-%s", appid);
	if (!on)
	{
		RegDeleteTreeA (HKEY_CURRENT_USER, key);
		RegDeleteKeyA (HKEY_CURRENT_USER, key);
		return 1;
	}
	if (!GetModuleFileNameA (NULL, exe, sizeof(exe)) || strlen (exe) >= sizeof(exe) - 1)
		return 0;
	sprintf (cmd, "\"%s\"", exe);
	sprintf (desc, "URL:Run game %s protocol", appid);

	if (RegCreateKeyExA (HKEY_CURRENT_USER, key, 0, NULL, 0, KEY_WRITE, NULL, &h, NULL) != ERROR_SUCCESS)
		return 0;
	RegSetValueExA (h, NULL, 0, REG_SZ, (const BYTE *)desc, (DWORD)strlen (desc) + 1);
	RegSetValueExA (h, "URL Protocol", 0, REG_SZ, (const BYTE *)"", 1);
	RegCloseKey (h);

	sprintf (key, "Software\\Classes\\discord-%s\\DefaultIcon", appid);
	if (RegCreateKeyExA (HKEY_CURRENT_USER, key, 0, NULL, 0, KEY_WRITE, NULL, &h, NULL) == ERROR_SUCCESS)
	{
		RegSetValueExA (h, NULL, 0, REG_SZ, (const BYTE *)exe, (DWORD)strlen (exe) + 1);
		RegCloseKey (h);
	}

	sprintf (key, "Software\\Classes\\discord-%s\\shell\\open\\command", appid);
	if (RegCreateKeyExA (HKEY_CURRENT_USER, key, 0, NULL, 0, KEY_WRITE, NULL, &h, NULL) != ERROR_SUCCESS)
		return 0;
	RegSetValueExA (h, NULL, 0, REG_SZ, (const BYTE *)cmd, (DWORD)strlen (cmd) + 1);
	RegCloseKey (h);
	return 1;
}

#else	// Linux, macOS

#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/stat.h>

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL	0	// macOS: SO_NOSIGPIPE on the socket instead
#endif

static int	sock = -1;

static int TryPath (const char *path)
{
	struct sockaddr_un	addr;
	int					s;

	if (strlen (path) >= sizeof(addr.sun_path))
		return 0;
	memset (&addr, 0, sizeof(addr));
	addr.sun_family = AF_UNIX;
	strcpy (addr.sun_path, path);

	s = socket (AF_UNIX, SOCK_STREAM, 0);
	if (s < 0)
		return 0;
#ifdef SO_NOSIGPIPE
	{
		int one = 1;
		setsockopt (s, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
	}
#endif
	if (connect (s, (struct sockaddr *)&addr, sizeof(addr)) < 0)
	{
		close (s);
		return 0;
	}
	fcntl (s, F_SETFL, fcntl (s, F_GETFL, 0) | O_NONBLOCK);
	sock = s;
	return 1;
}

int DIPC_Open (void)
{
	static const char *envs[] = {"XDG_RUNTIME_DIR", "TMPDIR", "TMP", "TEMP"};
	// the plain install, then Flatpak and Snap, which keep theirs a level down
	static const char *subdirs[] = {"", "app/com.discordapp.Discord/", "snap.discord/"};
	char		path[512];
	const char	*dir;
	int			e, s, i;

	DIPC_Close ();
	for (e = 0 ; e <= 4 ; e++)
	{
		dir = e < 4 ? getenv (envs[e]) : "/tmp";
		if (!dir || !*dir)
			continue;
		for (s = 0 ; s < 3 ; s++)
			for (i = 0 ; i < 10 ; i++)
			{
				snprintf (path, sizeof(path), "%s%s%sdiscord-ipc-%d", dir,
					dir[strlen (dir) - 1] == '/' ? "" : "/", subdirs[s], i);
				if (TryPath (path))
					return 1;
			}
	}
	return 0;
}

void DIPC_Close (void)
{
	if (sock >= 0)
		close (sock);
	sock = -1;
}

int DIPC_Write (const void *data, int len)
{
	const char	*p = data;
	int			n, tries = 0;

	if (sock < 0)
		return 0;
	while (len > 0)
	{
		n = send (sock, p, len, MSG_NOSIGNAL);
		if (n > 0)
		{
			p += n;
			len -= n;
			continue;
		}
		if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)
			&& ++tries < 100)
		{
			usleep (1000);	// a full socket buffer: Discord is reading
			continue;
		}
		return 0;
	}
	return 1;
}

int DIPC_Read (void *data, int len)
{
	int		n;

	if (sock < 0)
		return -1;
	n = recv (sock, data, len, 0);
	if (n > 0)
		return n;
	if (n == 0)
		return -1;		// Discord closed it
	if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)
		return 0;
	return -1;
}

int DIPC_Pid (void)
{
	return (int)getpid ();
}

#ifdef __linux__
// ~/.local/share/applications/discord-<appid>.desktop, the handler for
// x-scheme-handler/discord-<appid>
int DIPC_RegisterScheme (const char *appid, int on)
{
	char		exe[1024], dir[1024], path[1200], cmd[1400];
	const char	*home = getenv ("HOME"), *data = getenv ("XDG_DATA_HOME");
	char		*slash;
	ssize_t		n;
	FILE		*f;

	if (!AllDigits (appid))
		return 0;
	if (data && *data)
		snprintf (dir, sizeof(dir), "%s/applications", data);
	else if (home && *home)
		snprintf (dir, sizeof(dir), "%s/.local/share/applications", home);
	else
		return 0;
	snprintf (path, sizeof(path), "%s/discord-%s.desktop", dir, appid);

	if (!on)
	{
		remove (path);
		return 1;
	}

	n = readlink ("/proc/self/exe", exe, sizeof(exe) - 1);
	if (n <= 0)
		return 0;
	exe[n] = 0;
	if (strchr (exe, '"') || strchr (exe, '\n'))
		return 0;

	mkdir (dir, 0755);	// usually there already
	f = fopen (path, "w");
	if (!f)
		return 0;
	fprintf (f, "[Desktop Entry]\nName=Quake II (quake2-modern)\n"
		"Exec=\"%s\"\n", exe);
	slash = strrchr (exe, '/');
	if (slash)
	{
		*slash = 0;
		fprintf (f, "Path=%s\n", exe);
	}
	fprintf (f, "Type=Application\nNoDisplay=true\nCategories=Discord;Games;\n"
		"MimeType=x-scheme-handler/discord-%s;\n", appid);
	fclose (f);

	// appid is digits only, so this command line is safe
	snprintf (cmd, sizeof(cmd),
		"xdg-mime default discord-%s.desktop x-scheme-handler/discord-%s >/dev/null 2>&1",
		appid, appid);
	return system (cmd) == 0;
}
#else
// macOS: the game isn't an app bundle, so there is nothing to register;
// Join then works only while the game is running
int DIPC_RegisterScheme (const char *appid, int on)
{
	(void)appid;
	(void)on;
	return 0;
}
#endif

#endif
