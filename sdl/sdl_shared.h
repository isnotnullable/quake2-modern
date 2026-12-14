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
*/
/*
** SDL_SHARED.H
**
** Window helpers shared by the client and both refresh libraries.  SDL is
** one shared library, so the window a refresh library creates is visible
** to the client (input, focus) through the same SDL instance.
**
**   vid_fullscreen 0 = windowed
**   vid_fullscreen 1 = exclusive fullscreen (changes the display mode)
**   vid_fullscreen 2 = borderless fullscreen on the desktop (no mode change,
**                      on the monitor that holds vid_xpos/vid_ypos)
*/
#ifndef __SDL_SHARED_H__
#define __SDL_SHARED_H__

#include <SDL3/SDL.h>

#define VIDFS_WINDOWED		0
#define VIDFS_EXCLUSIVE		1
#define VIDFS_BORDERLESS	2

#define	SDLW_WINDOW_TITLE	"Quake 2"

/*
** Test runs in the background (test_background 1 or 2, set on the command
** line).  The client sets this hint before any refresh library makes its
** window, so every renderer sees it through the one shared SDL instance.
**   1 = a borderless window at vid_xpos,vid_ypos that never takes focus,
**       is never raised and never grabs the mouse
**   2 = the same, hidden (for timedemos; nothing appears on screen)
*/
#define SDLW_HINT_TEST_BACKGROUND	"Q2_TEST_BACKGROUND"

static int SDLW_TestBackground( void )
{
	const char *h = SDL_GetHint( SDLW_HINT_TEST_BACKGROUND );

	return h ? SDL_atoi( h ) : 0;
}

static int VIDW_FullscreenMode( float value )
{
	int v = ( int ) value;

	if ( v <= 0 )
		return VIDFS_WINDOWED;
	if ( v >= 2 )
		return VIDFS_BORDERLESS;
	return VIDFS_EXCLUSIVE;
}

/*
** SDLW_DisplayForPoint
**
** The monitor that holds x,y (the window's last windowed position), or the
** primary monitor if the point is on none.
*/
static SDL_DisplayID SDLW_DisplayForPoint( int x, int y )
{
	SDL_Point		pt;
	SDL_DisplayID	id;

	pt.x = x;
	pt.y = y;
	id = SDL_GetDisplayForPoint( &pt );
	if ( !id )
		id = SDL_GetPrimaryDisplay();
	return id;
}

/*
** SDLW_DesktopSize
**
** Native size in pixels of the monitor holding x,y.
*/
static void SDLW_DesktopSize( int x, int y, int *w, int *h )
{
	const SDL_DisplayMode *dm = SDL_GetDesktopDisplayMode( SDLW_DisplayForPoint( x, y ) );

	if ( dm )
	{
		// w/h are in screen coordinates; pixel_density gives real pixels
		// (2.0 on a Retina Mac, 1.0 on Windows where SDL is DPI aware)
		*w = ( int ) ( dm->w * dm->pixel_density + 0.5f );
		*h = ( int ) ( dm->h * dm->pixel_density + 0.5f );
	}
	else
	{
		*w = 640;
		*h = 480;
	}
}

/*
** SDLW_CreateWindow
**
** Creates the game window.  width/height are the size wanted in pixels for
** the windowed and exclusive styles; borderless always covers the monitor.
** On return *pw/*ph hold the window's real size in pixels.
*/
static SDL_Window *SDLW_CreateWindow( int width, int height, int fsmode, int xpos, int ypos,
									  SDL_WindowFlags extraflags, int *pw, int *ph )
{
	SDL_Window		*win;
	SDL_DisplayID	display = SDLW_DisplayForPoint( xpos + 1, ypos + 1 );
	SDL_PropertiesID props;
	float			density = 1.0f;
	const SDL_DisplayMode *dm;
	int				bg = SDLW_TestBackground();

	if ( bg )
	{
		// never cover the screen or take focus from whoever is using the PC
		fsmode = VIDFS_WINDOWED;
		extraflags |= SDL_WINDOW_BORDERLESS | SDL_WINDOW_NOT_FOCUSABLE;
		SDL_SetHint( SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0" );
	}

	dm = SDL_GetDesktopDisplayMode( display );
	if ( dm && dm->pixel_density > 0 )
		density = dm->pixel_density;

	props = SDL_CreateProperties();
	SDL_SetStringProperty( props, SDL_PROP_WINDOW_CREATE_TITLE_STRING, SDLW_WINDOW_TITLE );
	SDL_SetNumberProperty( props, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER,
		SDL_WINDOW_HIDDEN | SDL_WINDOW_HIGH_PIXEL_DENSITY | extraflags );

	if ( fsmode == VIDFS_WINDOWED )
	{
		SDL_SetNumberProperty( props, SDL_PROP_WINDOW_CREATE_X_NUMBER, xpos );
		SDL_SetNumberProperty( props, SDL_PROP_WINDOW_CREATE_Y_NUMBER, ypos );
		SDL_SetNumberProperty( props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, ( int ) ( width / density + 0.5f ) );
		SDL_SetNumberProperty( props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, ( int ) ( height / density + 0.5f ) );
	}
	else
	{
		SDL_Rect r;

		if ( !SDL_GetDisplayBounds( display, &r ) )
		{
			r.x = r.y = 0;
			r.w = width;
			r.h = height;
		}
		SDL_SetNumberProperty( props, SDL_PROP_WINDOW_CREATE_X_NUMBER, r.x );
		SDL_SetNumberProperty( props, SDL_PROP_WINDOW_CREATE_Y_NUMBER, r.y );
		SDL_SetNumberProperty( props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, r.w );
		SDL_SetNumberProperty( props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, r.h );
	}

	win = SDL_CreateWindowWithProperties( props );
	SDL_DestroyProperties( props );
	if ( !win )
		return NULL;

	if ( fsmode == VIDFS_EXCLUSIVE )
	{
		SDL_DisplayMode mode;

		// closest real display mode to the requested size; fails (and we
		// fall back to borderless) if the monitor has nothing close
		if ( SDL_GetClosestFullscreenDisplayMode( display, width / density, height / density, 0.0f, true, &mode ) )
			SDL_SetWindowFullscreenMode( win, &mode );
		else
			SDL_SetWindowFullscreenMode( win, NULL );
		SDL_SetWindowFullscreen( win, true );
	}
	else if ( fsmode == VIDFS_BORDERLESS )
	{
		SDL_SetWindowFullscreenMode( win, NULL );		// desktop: no mode change
		SDL_SetWindowFullscreen( win, true );
	}

	if ( bg != 2 )
		SDL_ShowWindow( win );
	SDL_SyncWindow( win );
	if ( !bg )
		SDL_RaiseWindow( win );

	SDL_GetWindowSizeInPixels( win, pw, ph );
	return win;
}

static const char *SDLW_ModeName( int fsmode )
{
	static const char *names[] = { "W", "FS", "BORDERLESS" };

	if ( fsmode < 0 || fsmode > 2 )
		return "?";
	return names[fsmode];
}

#endif
