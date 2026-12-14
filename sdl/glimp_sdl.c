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
** GLIMP_SDL.C
**
** SDL3 window and OpenGL context for the GL refresh.  Must provide:
**   GLimp_Init, GLimp_Shutdown, GLimp_SetMode, GLimp_BeginFrame,
**   GLimp_EndFrame, GLimp_AppActivate, GLimp_SetSwapInterval
**
** The context is a plain compatibility one (fixed function, as id wrote the
** renderer).  On macOS that means the legacy 2.1 profile, which Apple still
** ships.
*/
#include <assert.h>
#include "../ref_gl/gl_local.h"
#include "sdl_shared.h"

static SDL_Window		*glw_window;
static SDL_GLContext	glw_context;
static cvar_t			*gl_stereo;

/*
** GLimp_Init
*/
qboolean GLimp_Init( void *hinstance, void *wndproc )
{
	if ( !SDL_InitSubSystem( SDL_INIT_VIDEO ) )
	{
		ri.Con_Printf( PRINT_ALL, "GLimp_Init: SDL video init failed: %s\n", SDL_GetError() );
		return false;
	}
	gl_stereo = ri.Cvar_Get( "gl_stereo", "0", 0 );
	return true;
}

/*
** GLimp_Shutdown
*/
void GLimp_Shutdown( void )
{
	if ( glw_context )
	{
		SDL_GL_MakeCurrent( glw_window, NULL );
		SDL_GL_DestroyContext( glw_context );
		glw_context = NULL;
	}
	if ( glw_window )
	{
		SDL_DestroyWindow( glw_window );
		glw_window = NULL;
	}
	gl_state.fullscreen = false;
}

/*
** GLimp_SetSwapInterval
*/
void GLimp_SetSwapInterval( int interval )
{
	// vid_vsync: 0 off, 1 on, 2 adaptive (falls back to on)
	if ( !glw_context )
		return;
	if ( interval == 2 && SDL_GL_SetSwapInterval( -1 ) )
		return;
	SDL_GL_SetSwapInterval( interval ? 1 : 0 );
}

/*
** GLimp_SetMode
*/
rserr_t GLimp_SetMode( int *pwidth, int *pheight, int mode, qboolean fullscreen_ )
{
	int		width, height, pw, ph, stereo = 0;
	int		fullscreen = VIDW_FullscreenMode( ( float ) fullscreen_ );
	cvar_t	*vid_xpos = ri.Cvar_Get( "vid_xpos", "3", CVAR_ARCHIVE );
	cvar_t	*vid_ypos = ri.Cvar_Get( "vid_ypos", "22", CVAR_ARCHIVE );

	ri.Con_Printf( PRINT_ALL, "Initializing OpenGL display\n" );
	ri.Con_Printf( PRINT_ALL, "...setting mode %d:", mode );

	if ( !ri.Vid_GetModeInfo( &width, &height, mode ) )
	{
		ri.Con_Printf( PRINT_ALL, " invalid mode\n" );
		return rserr_invalid_mode;
	}

	// borderless: no display mode change, the window covers the whole
	// monitor and we render at its native resolution (gl_mode is ignored;
	// the GPU does not care and it keeps the picture sharp)
	if ( fullscreen == VIDFS_BORDERLESS )
		SDLW_DesktopSize( ( int ) vid_xpos->value + 1, ( int ) vid_ypos->value + 1, &width, &height );

	ri.Con_Printf( PRINT_ALL, " %d %d %s\n", width, height, SDLW_ModeName( fullscreen ) );

	// destroy the existing window
	GLimp_Shutdown();

	SDL_GL_ResetAttributes();
	SDL_GL_SetAttribute( SDL_GL_RED_SIZE, 8 );
	SDL_GL_SetAttribute( SDL_GL_GREEN_SIZE, 8 );
	SDL_GL_SetAttribute( SDL_GL_BLUE_SIZE, 8 );
	SDL_GL_SetAttribute( SDL_GL_DEPTH_SIZE, 24 );
	SDL_GL_SetAttribute( SDL_GL_STENCIL_SIZE, 8 );
	SDL_GL_SetAttribute( SDL_GL_DOUBLEBUFFER, 1 );
	if ( gl_stereo->value )
	{
		ri.Con_Printf( PRINT_ALL, "...attempting to use stereo\n" );
		SDL_GL_SetAttribute( SDL_GL_STEREO, 1 );
	}

	glw_window = SDLW_CreateWindow( width, height, fullscreen,
		( int ) vid_xpos->value, ( int ) vid_ypos->value, SDL_WINDOW_OPENGL, &pw, &ph );

	if ( !glw_window && gl_stereo->value )
	{
		ri.Con_Printf( PRINT_ALL, "...stereo not available\n" );
		ri.Cvar_SetValue( "gl_stereo", 0 );
		SDL_GL_SetAttribute( SDL_GL_STEREO, 0 );
		glw_window = SDLW_CreateWindow( width, height, fullscreen,
			( int ) vid_xpos->value, ( int ) vid_ypos->value, SDL_WINDOW_OPENGL, &pw, &ph );
	}
	if ( !glw_window )
	{
		ri.Con_Printf( PRINT_ALL, "...couldn't create window: %s\n", SDL_GetError() );
		return fullscreen ? rserr_invalid_fullscreen : rserr_invalid_mode;
	}

	glw_context = SDL_GL_CreateContext( glw_window );
	if ( !glw_context )
	{
		ri.Con_Printf( PRINT_ALL, "...couldn't create GL context: %s\n", SDL_GetError() );
		SDL_DestroyWindow( glw_window );
		glw_window = NULL;
		return fullscreen ? rserr_invalid_fullscreen : rserr_invalid_mode;
	}
	SDL_GL_MakeCurrent( glw_window, glw_context );

	if ( SDL_GL_GetAttribute( SDL_GL_STEREO, &stereo ) && stereo )
		gl_state.stereo_enabled = true;
	else
	{
		gl_state.stereo_enabled = false;
		if ( gl_stereo->value )
			ri.Cvar_SetValue( "gl_stereo", 0 );
	}

	gl_state.fullscreen = ( fullscreen == VIDFS_EXCLUSIVE );

	GLimp_SetSwapInterval( ( int ) gl_swapinterval->value );
	gl_swapinterval->modified = false;

	// the real size: an exclusive mode may differ from the one asked for,
	// and a high-density (Retina) window has more pixels than points
	*pwidth = pw;
	*pheight = ph;
	ri.Con_Printf( PRINT_ALL, "...window %dx%d pixels\n", pw, ph );

	// let the sound and input subsystems know about the new window
	ri.Vid_NewWindow( pw, ph );

	return rserr_ok;
}

/*
** GLimp_BeginFrame
*/
void GLimp_BeginFrame( float camera_separation )
{
	if ( gl_bitdepth->modified )
	{
		if ( gl_bitdepth->value != 0 )
		{
			ri.Cvar_SetValue( "gl_bitdepth", 0 );
			ri.Con_Printf( PRINT_ALL, "gl_bitdepth is not supported; the desktop depth is used\n" );
		}
		gl_bitdepth->modified = false;
	}

	if ( camera_separation < 0 && gl_state.stereo_enabled )
	{
		qglDrawBuffer( GL_BACK_LEFT );
	}
	else if ( camera_separation > 0 && gl_state.stereo_enabled )
	{
		qglDrawBuffer( GL_BACK_RIGHT );
	}
	else
	{
		qglDrawBuffer( GL_BACK );
	}
}

/*
** GLimp_EndFrame
**
** Responsible for doing a swapbuffers.
*/
void GLimp_EndFrame( void )
{
	if ( Q_stricmp( gl_drawbuffer->string, "GL_BACK" ) == 0 )
		SDL_GL_SwapWindow( glw_window );
}

/*
** GLimp_AppActivate
**
** SDL minimizes an exclusive fullscreen window by itself when it loses
** focus; borderless and windowed stay on screen.
*/
void GLimp_AppActivate( qboolean active )
{
	if ( active && glw_window )
		SDL_RaiseWindow( glw_window );
}
