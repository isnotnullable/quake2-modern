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
** VKIMP_SDL.C
**
** SDL3 window for the Vulkan refresh (ref_vk).  The same GLimp_* entry
** points as glimp_sdl.c, since ref_vk runs ref_gl's code: here they create
** an SDL_WINDOW_VULKAN window and hand it to the Vulkan back end.
*/
#include "../ref_gl/gl_local.h"
#include "../ref_vk/vk_local.h"
#include "sdl_shared.h"

static SDL_Window	*vkw_window;

qboolean GLimp_Init( void *hinstance, void *wndproc )
{
	if ( !SDL_InitSubSystem( SDL_INIT_VIDEO ) )
	{
		ri.Con_Printf( PRINT_ALL, "GLimp_Init: SDL video init failed: %s\n", SDL_GetError() );
		return false;
	}
	if ( !VKB_Init() )
	{
		ri.Con_Printf( PRINT_ALL, "ref_vk: Vulkan is not available\n" );
		return false;
	}
	gl_state.stereo_enabled = false;
	return true;
}

void GLimp_Shutdown( void )
{
	VKB_Shutdown();
	if ( vkw_window )
	{
		SDL_DestroyWindow( vkw_window );
		vkw_window = NULL;
	}
	gl_state.fullscreen = false;
}

void GLimp_SetSwapInterval( int interval )
{
	VKB_SetSwapInterval( interval );
}

rserr_t GLimp_SetMode( int *pwidth, int *pheight, int mode, qboolean fullscreen_ )
{
	int		width, height, pw, ph;
	int		fullscreen = VIDW_FullscreenMode( ( float ) fullscreen_ );
	cvar_t	*vid_xpos = ri.Cvar_Get( "vid_xpos", "3", CVAR_ARCHIVE );
	cvar_t	*vid_ypos = ri.Cvar_Get( "vid_ypos", "22", CVAR_ARCHIVE );

	ri.Con_Printf( PRINT_ALL, "Initializing Vulkan display\n" );
	ri.Con_Printf( PRINT_ALL, "...setting mode %d:", mode );

	if ( !ri.Vid_GetModeInfo( &width, &height, mode ) )
	{
		ri.Con_Printf( PRINT_ALL, " invalid mode\n" );
		return rserr_invalid_mode;
	}
	if ( fullscreen == VIDFS_BORDERLESS )
		SDLW_DesktopSize( ( int ) vid_xpos->value + 1, ( int ) vid_ypos->value + 1, &width, &height );

	ri.Con_Printf( PRINT_ALL, " %d %d %s\n", width, height, SDLW_ModeName( fullscreen ) );

	// the old window goes, with its surface and swapchain
	VKB_ReleaseWindow();
	if ( vkw_window )
	{
		SDL_DestroyWindow( vkw_window );
		vkw_window = NULL;
	}

	vkw_window = SDLW_CreateWindow( width, height, fullscreen,
		( int ) vid_xpos->value, ( int ) vid_ypos->value, SDL_WINDOW_VULKAN, &pw, &ph );
	if ( !vkw_window )
	{
		ri.Con_Printf( PRINT_ALL, "...couldn't create window: %s\n", SDL_GetError() );
		return fullscreen ? rserr_invalid_fullscreen : rserr_invalid_mode;
	}

	if ( !VKB_SetWindow( vkw_window, pw, ph ) )
	{
		SDL_DestroyWindow( vkw_window );
		vkw_window = NULL;
		return rserr_unknown;
	}
	VKB_SetSwapInterval( ( int ) gl_swapinterval->value );
	gl_swapinterval->modified = false;

	gl_state.fullscreen = ( fullscreen == VIDFS_EXCLUSIVE );
	*pwidth = pw;
	*pheight = ph;
	ri.Con_Printf( PRINT_ALL, "...window %dx%d pixels\n", pw, ph );

	ri.Vid_NewWindow( pw, ph );
	return rserr_ok;
}

void GLimp_BeginFrame( float camera_separation )
{
	if ( gl_bitdepth->modified )
	{
		if ( gl_bitdepth->value != 0 )
			ri.Cvar_SetValue( "gl_bitdepth", 0 );
		gl_bitdepth->modified = false;
	}
	VKB_BeginFrame();
}

void GLimp_EndFrame( void )
{
	VKB_EndFrame();
}

void GLimp_AppActivate( qboolean active )
{
	if ( active && vkw_window )
		SDL_RaiseWindow( vkw_window );
}
