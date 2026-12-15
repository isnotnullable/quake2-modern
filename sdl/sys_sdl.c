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
// sys_sdl.c -- main(), errors, the dedicated server console, the game
// library loader and the main loop, for every platform SDL runs on.

#include "../qcommon/qcommon.h"
#include "sdl_local.h"
#include <SDL3/SDL_main.h>

#ifdef _WIN32
#include <windows.h>
#include <direct.h>
#else
#include <unistd.h>
#include <errno.h>
#include <sys/select.h>
#include <sys/time.h>
#include <sys/stat.h>
#endif

void CL_Shutdown (void);

qboolean	ActiveApp;
qboolean	Minimized;

unsigned	sys_msg_time;
unsigned	sys_frame_time;

/*
===============================================================================

SYSTEM IO

===============================================================================
*/

void Sys_Error (char *error, ...)
{
	va_list		argptr;
	char		text[1024];

	CL_Shutdown ();
	Qcommon_Shutdown ();

	va_start (argptr, error);
	vsnprintf (text, sizeof(text), error, argptr);
	va_end (argptr);

	fprintf (stderr, "Error: %s\n", text);
	SDL_ShowSimpleMessageBox (SDL_MESSAGEBOX_ERROR, "Quake 2", text, NULL);

	SDL_Quit ();
	exit (1);
}

void Sys_Quit (void)
{
#ifdef _WIN32
	timeEndPeriod (1);
#endif

	CL_Shutdown ();
	Qcommon_Shutdown ();

#ifdef _WIN32
	if (dedicated && dedicated->value)
		FreeConsole ();
#endif

	SDL_Quit ();
	exit (0);
}

/*
================
Sys_BinaryDir

Folder of the executable, where the refresh libraries are.
================
*/
const char *Sys_BinaryDir (void)
{
	const char *base = SDL_GetBasePath ();

	return base ? base : "./";
}

#ifdef _WIN32

static HANDLE		hinput, houtput;
static qboolean		console_input;	// stdin is a console we can read keys from

/*
================
Sys_Init
================
*/
void Sys_Init (void)
{
	timeBeginPeriod (1);

	if (dedicated->value)
	{
		DWORD	mode;

		// fails when the process already has a console; use that one then
		if (!AllocConsole () && !GetConsoleWindow ())
			Sys_Error ("Couldn't create dedicated server console");
		hinput = GetStdHandle (STD_INPUT_HANDLE);
		houtput = GetStdHandle (STD_OUTPUT_HANDLE);
		// started by a script with stdin redirected or closed: there is no
		// console input to read, so don't stop with "Error getting # of
		// console events"; the command line still runs
		console_input = hinput && hinput != INVALID_HANDLE_VALUE
			&& GetConsoleMode (hinput, &mode);
	}
}

static char	console_text[256];
static int	console_textlen;

/*
================
Sys_ConsoleInput
================
*/
char *Sys_ConsoleInput (void)
{
	INPUT_RECORD	recs[1024];
	DWORD	dummy;
	int		ch;
	DWORD	numread, numevents;

	if (!dedicated || !dedicated->value || !console_input)
		return NULL;

	for ( ;; )
	{
		if (!GetNumberOfConsoleInputEvents (hinput, &numevents))
			Sys_Error ("Error getting # of console events");

		if (numevents <= 0)
			break;

		if (!ReadConsoleInput(hinput, recs, 1, &numread))
			Sys_Error ("Error reading console input");

		if (numread != 1)
			Sys_Error ("Couldn't read console input");

		if (recs[0].EventType == KEY_EVENT)
		{
			if (!recs[0].Event.KeyEvent.bKeyDown)
			{
				ch = recs[0].Event.KeyEvent.uChar.AsciiChar;

				switch (ch)
				{
					case '\r':
						WriteFile(houtput, "\r\n", 2, &dummy, NULL);

						if (console_textlen)
						{
							console_text[console_textlen] = 0;
							console_textlen = 0;
							return console_text;
						}
						break;

					case '\b':
						if (console_textlen)
						{
							console_textlen--;
							WriteFile(houtput, "\b \b", 3, &dummy, NULL);
						}
						break;

					default:
						if (ch >= ' ')
						{
							if (console_textlen < sizeof(console_text)-2)
							{
								WriteFile(houtput, &ch, 1, &dummy, NULL);
								console_text[console_textlen] = ch;
								console_textlen++;
							}
						}

						break;

				}
			}
		}
	}

	return NULL;
}

/*
================
Sys_ConsoleOutput

Print text to the dedicated console
================
*/
void Sys_ConsoleOutput (char *string)
{
	DWORD	dummy;
	char	text[256];

	if (!dedicated || !dedicated->value)
		return;

	if (console_textlen)
	{
		text[0] = '\r';
		memset(&text[1], ' ', console_textlen);
		text[console_textlen+1] = '\r';
		text[console_textlen+2] = 0;
		WriteFile(houtput, text, console_textlen+2, &dummy, NULL);
	}

	WriteFile(houtput, string, strlen(string), &dummy, NULL);

	if (console_textlen)
		WriteFile(houtput, console_text, console_textlen, &dummy, NULL);
}

#else	// !_WIN32

qboolean	stdin_active = true;		// also used by NET_Sleep
static cvar_t	*nostdout;

void Sys_Init (void)
{
	nostdout = Cvar_Get ("nostdout", "0", 0);
}

char *Sys_ConsoleInput (void)
{
	static char text[256];
	int		len;
	fd_set	fdset;
	struct timeval timeout;

	if (!dedicated || !dedicated->value)
		return NULL;

	if (!stdin_active)
		return NULL;

	FD_ZERO(&fdset);
	FD_SET(0, &fdset); // stdin
	timeout.tv_sec = 0;
	timeout.tv_usec = 0;
	if (select (1, &fdset, NULL, NULL, &timeout) == -1 || !FD_ISSET(0, &fdset))
		return NULL;

	len = read (0, text, sizeof(text));
	if (len == 0) { // eof!
		stdin_active = false;
		return NULL;
	}

	if (len < 1)
		return NULL;
	text[len-1] = 0;    // rip off the /n and terminate

	return text;
}

/*
================
Sys_ConsoleOutput

Everything printed goes to stdout too (handy from a terminal), with the
colour bit of the high-ASCII console font stripped.
================
*/
void Sys_ConsoleOutput (char *string)
{
	char	buf[2048];
	int		i;

	if (nostdout && nostdout->value)
		return;

	for (i = 0; string[i] && i < (int)sizeof(buf) - 1; i++)
		buf[i] = string[i] & 0x7f;
	buf[i] = 0;
	fputs (buf, stdout);
	fflush (stdout);
}

#endif	// !_WIN32

/*
================
Sys_Microseconds

High-resolution time for frame pacing (the game clock stays in
milliseconds).
================
*/
unsigned long long Sys_Microseconds (void)
{
	return SDL_GetTicksNS () / 1000;
}

/*
================
Sys_SendKeyEvents

Send Key_Event calls
================
*/
void Sys_SendKeyEvents (void)
{
	IN_PumpEvents ();

	// grab frame time
	sys_frame_time = Sys_Milliseconds ();
}

/*
================
Sys_GetClipboardData

The caller frees the result with free().
================
*/
char *Sys_GetClipboardData (void)
{
	char	*text, *data = NULL;

	text = SDL_GetClipboardText ();
	if (text)
	{
		if (*text)
		{
			data = malloc (strlen (text) + 1);
			if (data)
				strcpy (data, text);
		}
		SDL_free (text);
	}
	return data;
}

/*
=================
Sys_AppActivate
=================
*/
void Sys_AppActivate (void)
{
	SDL_Window *w = VID_GetWindow ();

	if (w && !SDL_GetHint ("Q2_TEST_BACKGROUND"))
	{
		SDL_RestoreWindow (w);
		SDL_RaiseWindow (w);
	}
}

/*
========================================================================

GAME DLL

========================================================================
*/

static SDL_SharedObject	*game_library;

/*
=================
Sys_UnloadGame
=================
*/
void Sys_UnloadGame (void)
{
	if (game_library)
		SDL_UnloadObject (game_library);
	game_library = NULL;
}

/*
=================
Sys_GetGameAPI

Loads the game library from the game directories (baseq2, a mod's folder).
32-bit Windows keeps id's name, gamex86.dll, so existing mods still load;
other builds use game.dll / game.dylib / game.so.
=================
*/
const char *Sys_GameLibraryName (void)
{
#if defined(_WIN32) && (defined(_M_IX86) || defined(__i386__))
	return "gamex86.dll";
#else
	return "game" SYS_LIBEXT;
#endif
}

void *Sys_GetGameAPI (void *parms)
{
	void	*(*GetGameAPI) (void *);
	char	name[MAX_OSPATH];
	char	*path;
	const char *gamename = Sys_GameLibraryName ();

	if (game_library)
		Com_Error (ERR_FATAL, "Sys_GetGameAPI without Sys_UnloadingGame");

	// run through the search paths
	path = NULL;
	while (1)
	{
		path = FS_NextPath (path);
		if (!path)
			return NULL;		// couldn't find one anywhere
		Com_sprintf (name, sizeof(name), "%s/%s", path, gamename);
		game_library = SDL_LoadObject (name);
		if (game_library)
		{
			Com_DPrintf ("LoadLibrary (%s)\n", name);
			break;
		}
	}

	GetGameAPI = (void *(*)(void *))SDL_LoadFunction (game_library, "GetGameAPI");
	if (!GetGameAPI)
	{
		Sys_UnloadGame ();
		return NULL;
	}

	return GetGameAPI (parms);
}

//=======================================================================

/*
==================
Sys_FindGameDir

The game looks for baseq2 in the current folder.  When started from a
file manager (or the Finder on a Mac) that folder can be anything, so if
there is no baseq2 here, use the executable's folder instead.
==================
*/
static void Sys_FindGameDir (void)
{
	const char	*base;
	char		test[MAX_OSPATH];
	SDL_PathInfo info;

	if (SDL_GetPathInfo ("baseq2", &info) && info.type == SDL_PATHTYPE_DIRECTORY)
		return;

	base = SDL_GetBasePath ();
	if (!base)
		return;

	Com_sprintf (test, sizeof(test), "%sbaseq2", base);
	if (SDL_GetPathInfo (test, &info) && info.type == SDL_PATHTYPE_DIRECTORY)
	{
#ifdef _WIN32
		_chdir (base);
#else
		if (chdir (base) != 0)
			fprintf (stderr, "chdir %s failed\n", base);
#endif
	}
}

/*
==================
main
==================
*/
int main (int argc, char **argv)
{
	int		time, oldtime, newtime;
	cvar_t	*timedemo;

	SDL_SetAppMetadata ("Quake 2", "3.21", "quake2");

	// SDL is initialized subsystem by subsystem as they are needed
	if (!SDL_Init (0))
	{
		fprintf (stderr, "SDL_Init failed: %s\n", SDL_GetError ());
		return 1;
	}

	Sys_FindGameDir ();

	Qcommon_Init (argc, argv);
	oldtime = Sys_Milliseconds ();
	timedemo = Cvar_Get ("timedemo", "0", 0);

	/* main loop */
	while (1)
	{
		// if at a full screen console, don't update unless needed
		if (Minimized || (dedicated && dedicated->value))
		{
			SDL_Delay (1);
		}

		// at least 1 ms a frame, except in a timedemo: there every frame
		// counts and a fast GPU would be held to 1000 fps
		do
		{
			newtime = Sys_Milliseconds ();
			time = newtime - oldtime;
		} while (time < 1 && !timedemo->value);

		Qcommon_Frame (time);

		oldtime = newtime;
	}

	// never gets here
	return 0;
}
