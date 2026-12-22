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
/*
The library is freed only when the next one is loaded (or at exit), not
here.  An error in game code (gi.error) shuts the server down, which
unloads the game, and then longjmps back to the main loop across the
game's own stack frames.  On 64-bit Windows longjmp unwinds those frames
through their unwind tables, which are gone once the library is freed:
the unwind then fails (STATUS_BAD_FUNCTION_TABLE) and the process dies.
*/
static SDL_SharedObject	*game_library_old;

void Sys_UnloadGame (void)
{
	if (game_library)
	{
		if (game_library_old)
			SDL_UnloadObject (game_library_old);
		game_library_old = game_library;
	}
	game_library = NULL;
}

static void Sys_FreeOldGame (void)
{
	if (game_library_old)
		SDL_UnloadObject (game_library_old);
	game_library_old = NULL;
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

// loads the game library from one directory; NULL when it isn't there or
// isn't a game library
void *Sys_GetGameAPIFrom (void *parms, const char *dir)
{
	void	*(*GetGameAPI) (void *);
	char	name[MAX_OSPATH];

	if (game_library)
		Com_Error (ERR_FATAL, "Sys_GetGameAPI without Sys_UnloadingGame");
	Sys_FreeOldGame ();	// safe now: no game frames are on the stack

	Com_sprintf (name, sizeof(name), "%s/%s", dir, Sys_GameLibraryName ());
	game_library = SDL_LoadObject (name);
	if (!game_library)
		return NULL;
	Com_DPrintf ("LoadLibrary (%s)\n", name);

	GetGameAPI = (void *(*)(void *))SDL_LoadFunction (game_library, "GetGameAPI");
	if (!GetGameAPI)
	{
		Sys_UnloadGame ();
		return NULL;
	}

	return GetGameAPI (parms);
}

void *Sys_GetGameAPI (void *parms)
{
	char	*path;
	void	*ge;

	// run through the search paths
	for (path = FS_NextPath (NULL); path; path = FS_NextPath (path))
	{
		ge = Sys_GetGameAPIFrom (parms, path);
		if (ge)
			return ge;
	}
	return NULL;		// couldn't find one anywhere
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
Sys_CopyText

To the clipboard (the invite command); 1 on success.
==================
*/
int Sys_CopyText (const char *text)
{
	return SDL_SetClipboardText (text) ? 1 : 0;
}

/*
==================
Sys_PrepareStart

Before the engine starts:
  - a q2modern:// link on the command line becomes "+connect <address>",
    or, when the game is already running, is handed to it (and this copy
    quits: returns false)
  - when there's no game data here, the player's own install is found
    (gamedata.c) and read through "+set cddir"
==================
*/
int  Sys_IsLink (const char *arg);
int  Sys_LinkAddress (const char *link, char *out, int size);
int  Sys_FirstInstance (void);
int  Sys_PassLink (const char *address);
int  Sys_FindGameData (int may_ask, char *out, int size);

static qboolean Sys_PrepareStart (int *pargc, char ***pargv)
{
	static char		*args[50];		// common.c's MAX_NUM_ARGVS
	static char		address[300], data[1024], quoted[1030];
	int				argc = *pargc, n = 0, i, found;
	char			**argv = *pargv;
	qboolean		dedicated = false, has_cddir = false, has_basedir = false;
	const char		*link = NULL;

	for (i = 1 ; i < argc ; i++)
	{
		if (Sys_IsLink (argv[i]))
			link = argv[i];
		else if (!strcmp (argv[i], "dedicated") && i + 1 < argc && atoi (argv[i+1]))
			dedicated = true;
		else if (!strcmp (argv[i], "cddir"))
			has_cddir = true;
		else if (!strcmp (argv[i], "basedir"))
			has_basedir = true;
	}

	address[0] = 0;
	if (link && !Sys_LinkAddress (link, address, sizeof(address)))
		address[0] = 0;		// a bad link: just start

	// one copy per install: a second one started by a link passes it on
	if (!Sys_FirstInstance () && link)
	{
		if (address[0])
			Sys_PassLink (address);
		return false;
	}

	data[0] = 0;
	if (!has_cddir && !has_basedir)
	{
		found = Sys_FindGameData (!dedicated, data, sizeof(data));
		if (found < 0)
			return false;		// the player chose Quit
		if (strchr (data, '"'))
			data[0] = 0;
	}

	if (!link && !data[0])
		return true;			// nothing to change

	args[n++] = argv[0];
	if (data[0])
	{
		args[n++] = "+set";
		args[n++] = "cddir";
		Com_sprintf (quoted, sizeof(quoted), "\"%s\"", data);	// may hold spaces
		args[n++] = quoted;
	}
	for (i = 1 ; i < argc && n < 50 - 2 ; i++)
		if (argv[i] != link)
			args[n++] = argv[i];
	if (address[0])
	{
		args[n++] = "+connect";
		args[n++] = address;
	}
	*pargc = n;
	*pargv = args;
	return true;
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

	// game data, q2modern:// links (see gamedata.c and links_sdl.c)
	if (!Sys_PrepareStart (&argc, &argv))
		return 0;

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
