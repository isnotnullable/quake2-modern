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
// vid_sdl.c -- the client side of video: loads the refresh library
// (ref_soft or ref_gl) and keeps track of the mode list.  The refresh
// library creates the window itself through the shared SDL instance.

#include "../client/client.h"
#include "sdl_shared.h"
#include "sdl_local.h"

// Structure containing functions exported from refresh DLL
refexport_t	re;

// Console variables that we need to access from this module
cvar_t		*vid_gamma;
cvar_t		*vid_ref;			// Name of Refresh DLL loaded
cvar_t		*vid_xpos;			// X coordinate of window position
cvar_t		*vid_ypos;			// Y coordinate of window position
cvar_t		*vid_fullscreen;
cvar_t		*test_background;	// test runs: never take focus (1) or stay hidden (2)

// Global variables used internally by this module
viddef_t	viddef;				// global video state; used by other modules
static SDL_SharedObject	*reflib_library;	// Handle to refresh DLL
qboolean	reflib_active = 0;

#define VID_NUM_MODES ( sizeof( vid_modes ) / sizeof( vid_modes[0] ) )

/*
==========================================================================

DLL GLUE

==========================================================================
*/

#define	MAXPRINTMSG	4096
void VID_Printf (int print_level, char *fmt, ...)
{
	va_list		argptr;
	char		msg[MAXPRINTMSG];

	va_start (argptr,fmt);
	vsnprintf (msg,sizeof(msg),fmt,argptr);
	va_end (argptr);

	if (print_level == PRINT_ALL)
	{
		Com_Printf ("%s", msg);
	}
	else if ( print_level == PRINT_DEVELOPER )
	{
		Com_DPrintf ("%s", msg);
	}
	else if ( print_level == PRINT_ALERT )
	{
		Com_Printf ("%s", msg);
		SDL_ShowSimpleMessageBox( SDL_MESSAGEBOX_WARNING, "PRINT_ALERT", msg, NULL );
	}
}

void VID_Error (int err_level, char *fmt, ...)
{
	va_list		argptr;
	char		msg[MAXPRINTMSG];

	va_start (argptr,fmt);
	vsnprintf (msg,sizeof(msg),fmt,argptr);
	va_end (argptr);

	Com_Error (err_level,"%s", msg);
}

/*
** VID_GetWindow
**
** The game window, created by the refresh library (NULL if there is none).
*/
SDL_Window *VID_GetWindow( void )
{
	SDL_Window	**list, *w = NULL;
	int			count = 0;

	list = SDL_GetWindows( &count );
	if ( list )
	{
		if ( count > 0 )
			w = list[0];
		SDL_free( list );
	}
	return w;
}

/*
** VID_GetRefreshRate
**
** Refresh rate of the monitor the game window is on, in Hz (60 when it
** can't be read).  Used by vid_maxfps -1.
*/
float VID_GetRefreshRate( void )
{
	static Uint64		last;
	static float		rate = 60;
	SDL_Window			*w;
	const SDL_DisplayMode	*dm;
	Uint64				now = SDL_GetTicks();

	// a mode lookup each frame is cheap, but there is no need for it
	if ( last && now - last < 500 )
		return rate;
	last = now;

	w = VID_GetWindow();
	dm = SDL_GetCurrentDisplayMode( w ? SDL_GetDisplayForWindow( w ) : SDL_GetPrimaryDisplay() );
	rate = ( dm && dm->refresh_rate > 1 ) ? dm->refresh_rate : 60;
	return rate;
}

/*
** VID_ToggleFullscreen
**
** Alt+Enter: switch between windowed and the last fullscreen style used
** (borderless by default).
*/
void VID_ToggleFullscreen( void )
{
	static int last_fs = VIDFS_BORDERLESS;
	int fs;

	if ( !vid_fullscreen )
		return;

	fs = VIDW_FullscreenMode( vid_fullscreen->value );
	if ( fs != VIDFS_WINDOWED )
	{
		last_fs = fs;
		Cvar_SetValue( "vid_fullscreen", VIDFS_WINDOWED );
	}
	else
		Cvar_SetValue( "vid_fullscreen", last_fs );
}

/*
** VID_WindowMoved
**
** Remember where a windowed window is, so it comes back there and
** borderless fullscreen picks that monitor.
*/
void VID_WindowMoved( int x, int y )
{
	if ( !vid_fullscreen || vid_fullscreen->value )
		return;

	Cvar_SetValue( "vid_xpos", x );
	Cvar_SetValue( "vid_ypos", y );
	vid_xpos->modified = false;
	vid_ypos->modified = false;
}

/*
============
VID_Restart_f

Console command to re-start the video mode and refresh DLL. We do this
simply by setting the modified flag for the vid_ref variable, which will
cause the entire video mode and refresh DLL to be reset on the next frame.
============
*/
void VID_Restart_f (void)
{
	vid_ref->modified = true;
}

void VID_Front_f( void )
{
	SDL_Window *w = VID_GetWindow();

	if ( w && !SDLW_TestBackground() )
	{
		SDL_SetWindowAlwaysOnTop( w, true );
		SDL_RaiseWindow( w );
	}
}

/*
** VID_GetModeInfo
*/
typedef struct vidmode_s
{
	const char *description;
	int         width, height;
	int         mode;
} vidmode_t;

vidmode_t vid_modes[] =
{
	// original 4:3 / 5:4 modes (indices kept so old configs still work)
	{ "Mode 0: 320x240",    320,  240,  0 },
	{ "Mode 1: 400x300",    400,  300,  1 },
	{ "Mode 2: 512x384",    512,  384,  2 },
	{ "Mode 3: 640x480",    640,  480,  3 },
	{ "Mode 4: 800x600",    800,  600,  4 },
	{ "Mode 5: 960x720",    960,  720,  5 },
	{ "Mode 6: 1024x768",   1024, 768,  6 },
	{ "Mode 7: 1152x864",   1152, 864,  7 },
	{ "Mode 8: 1280x960",   1280, 960,  8 },
	{ "Mode 9: 1600x1200",  1600, 1200, 9 },
	// 16:9
	{ "Mode 10: 640x360",   640,  360,  10 },
	{ "Mode 11: 854x480",   854,  480,  11 },
	{ "Mode 12: 960x540",   960,  540,  12 },
	{ "Mode 13: 1280x720",  1280, 720,  13 },
	{ "Mode 14: 1366x768",  1366, 768,  14 },
	{ "Mode 15: 1600x900",  1600, 900,  15 },
	{ "Mode 16: 1920x1080", 1920, 1080, 16 },
	{ "Mode 17: 2560x1440", 2560, 1440, 17 },
	{ "Mode 18: 3840x2160", 3840, 2160, 18 },
	// 16:10
	{ "Mode 19: 1280x800",  1280, 800,  19 },
	{ "Mode 20: 1440x900",  1440, 900,  20 },
	{ "Mode 21: 1680x1050", 1680, 1050, 21 },
	{ "Mode 22: 1920x1200", 1920, 1200, 22 },
	// 21:9
	{ "Mode 23: 2560x1080", 2560, 1080, 23 },
	{ "Mode 24: 3440x1440", 3440, 1440, 24 },
	// native resolution of the monitor the game window is on
	{ "Mode 25: desktop",   0,    0,    25 }
};

/*
** VID_GetModeInfo
**
** mode -1 is a custom size taken from r_customwidth / r_customheight.
** The "desktop" mode returns the size of the monitor the window lives on.
*/
qboolean VID_GetModeInfo( int *width, int *height, int mode )
{
	if ( mode == -1 )
	{
		cvar_t *cw = Cvar_Get( "r_customwidth", "1920", CVAR_ARCHIVE );
		cvar_t *ch = Cvar_Get( "r_customheight", "1080", CVAR_ARCHIVE );

		if ( cw->value < 320 || ch->value < 240 )
			return false;
		*width  = ( int ) cw->value;
		*height = ( int ) ch->value;
		return true;
	}

	if ( mode < 0 || mode >= VID_NUM_MODES )
		return false;

	if ( vid_modes[mode].width == 0 )
	{
		SDLW_DesktopSize( ( int ) vid_xpos->value + 1, ( int ) vid_ypos->value + 1, width, height );
		return true;
	}

	*width  = vid_modes[mode].width;
	*height = vid_modes[mode].height;

	return true;
}

/*
** VID_NewWindow
*/
void VID_NewWindow ( int width, int height)
{
	SCR_SetVideoSize (width, height);	// sets the (UI scaled) viddef too

	cl.force_refdef = true;		// can't use a paused refdef

	IN_NewWindow ();
}

void VID_FreeReflib (void)
{
	SDL_UnloadObject( reflib_library );
	memset (&re, 0, sizeof(re));
	reflib_library = NULL;
	reflib_active  = false;
}

/*
==============
VID_LoadRefresh

name is "soft", "gl" or "vk"; the library is ref_<name> next to the executable.
==============
*/
qboolean VID_LoadRefresh( char *name )
{
	refimport_t	ri;
	GetRefAPI_t	GetRefAPI;
	char		path[MAX_OSPATH];

	if ( reflib_active )
	{
		re.Shutdown();
		VID_FreeReflib ();
	}

	Com_sprintf( path, sizeof( path ), "%sref_%s%s", Sys_BinaryDir(), name, SYS_LIBEXT );
	Com_Printf( "------- Loading ref_%s%s -------\n", name, SYS_LIBEXT );

	if ( ( reflib_library = SDL_LoadObject( path ) ) == 0 )
	{
		Com_Printf( "Loading %s failed: %s\n", path, SDL_GetError() );

		return false;
	}

	ri.Cmd_AddCommand = Cmd_AddCommand;
	ri.Cmd_RemoveCommand = Cmd_RemoveCommand;
	ri.Cmd_Argc = Cmd_Argc;
	ri.Cmd_Argv = Cmd_Argv;
	ri.Cmd_ExecuteText = Cbuf_ExecuteText;
	ri.Con_Printf = VID_Printf;
	ri.Sys_Error = VID_Error;
	ri.FS_LoadFile = FS_LoadFile;
	ri.FS_FreeFile = FS_FreeFile;
	ri.FS_Gamedir = FS_Gamedir;
	ri.Cvar_Get = Cvar_Get;
	ri.Cvar_Set = Cvar_Set;
	ri.Cvar_SetValue = Cvar_SetValue;
	ri.Vid_GetModeInfo = VID_GetModeInfo;
	ri.Vid_MenuInit = VID_MenuInit;
	ri.Vid_NewWindow = VID_NewWindow;

	if ( ( GetRefAPI = (GetRefAPI_t) SDL_LoadFunction( reflib_library, "GetRefAPI" ) ) == 0 )
		Com_Error( ERR_FATAL, "GetRefAPI not found in %s", path );

	re = GetRefAPI( ri );

	if (re.api_version != API_VERSION)
	{
		VID_FreeReflib ();
		Com_Error (ERR_FATAL, "%s has incompatible api_version", path);
	}

	if ( re.Init( NULL, NULL ) == -1 )
	{
		re.Shutdown();
		VID_FreeReflib ();
		return false;
	}

	Com_Printf( "------------------------------------\n");
	reflib_active = true;

	SCR_WrapRefresh ();		// high resolution UI scaling layer

//======
//PGM
	vidref_val = VIDREF_OTHER;
	if(vid_ref)
	{
		// ref_vk draws with ref_gl's code, so the GL effect paths fit it
		if(!strcmp (vid_ref->string, "gl") || !strcmp (vid_ref->string, "vk"))
			vidref_val = VIDREF_GL;
		else if(!strcmp(vid_ref->string, "soft"))
			vidref_val = VIDREF_SOFT;
	}
//PGM
//======

	return true;
}

/*
============
VID_CheckChanges

This function gets called once just before drawing each frame, and it's sole purpose in life
is to check to see if any of the video mode parameters have changed, and if they have to
update the rendering DLL and/or video mode to match.
============
*/
void VID_CheckChanges (void)
{
	if ( vid_ref->modified )
	{
		cl.force_refdef = true;		// can't use a paused refdef
		S_StopAllSounds();
	}
	while (vid_ref->modified)
	{
		/*
		** refresh has changed
		*/
		vid_ref->modified = false;
		vid_fullscreen->modified = true;
		cl.refresh_prepped = false;
		cls.disable_screen = true;

		if ( !VID_LoadRefresh( vid_ref->string ) )
		{
			if ( strcmp (vid_ref->string, "soft") == 0 )
				Com_Error (ERR_FATAL, "Couldn't fall back to software refresh!");
			// no Vulkan driver: OpenGL is the closest look, then software
			if ( strcmp (vid_ref->string, "vk") == 0 )
				Cvar_Set( "vid_ref", "gl" );
			else
				Cvar_Set( "vid_ref", "soft" );

			/*
			** drop the console if we fail to load a refresh
			*/
			if ( cls.key_dest != key_console )
			{
				Con_ToggleConsole_f();
			}
		}
		cls.disable_screen = false;
	}

	/*
	** update our window position
	*/
	if ( vid_xpos->modified || vid_ypos->modified )
	{
		SDL_Window *w = VID_GetWindow();

		if ( w && !vid_fullscreen->value )
			SDL_SetWindowPosition( w, ( int ) vid_xpos->value, ( int ) vid_ypos->value );

		vid_xpos->modified = false;
		vid_ypos->modified = false;
	}
}

/*
============
VID_Init
============
*/
void VID_Init (void)
{
	/* Create the video variables so we know how to start the graphics drivers */
	vid_ref = Cvar_Get ("vid_ref", "soft", CVAR_ARCHIVE);
	vid_xpos = Cvar_Get ("vid_xpos", "3", CVAR_ARCHIVE);
	vid_ypos = Cvar_Get ("vid_ypos", "22", CVAR_ARCHIVE);
	vid_fullscreen = Cvar_Get ("vid_fullscreen", "2", CVAR_ARCHIVE);
	vid_gamma = Cvar_Get( "vid_gamma", "1", CVAR_ARCHIVE );

	/* test runs: stay in the background (see sdl_shared.h); not archived,
	   and only read here, so it has to be set on the command line */
	test_background = Cvar_Get( "test_background", "0", CVAR_NOSET );
	if ( test_background->value )
		SDL_SetHint( SDLW_HINT_TEST_BACKGROUND, test_background->string );

	/* Add some console commands that we want to handle */
	Cmd_AddCommand ("vid_restart", VID_Restart_f);
	Cmd_AddCommand ("vid_front", VID_Front_f);

	if ( !SDL_InitSubSystem( SDL_INIT_VIDEO ) )
		Com_Error( ERR_FATAL, "Couldn't initialize SDL video: %s", SDL_GetError() );

	/* Start the graphics mode and load refresh DLL */
	VID_CheckChanges();
}

/*
============
VID_Shutdown
============
*/
void VID_Shutdown (void)
{
	if ( reflib_active )
	{
		re.Shutdown ();
		VID_FreeReflib ();
	}
}
