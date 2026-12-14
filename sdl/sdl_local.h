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
// sdl_local.h -- glue between the SDL platform files of the executable

#ifndef __SDL_LOCAL_H__
#define __SDL_LOCAL_H__

#include <SDL3/SDL.h>

#if defined(_WIN32)
#define SYS_LIBEXT	".dll"
#elif defined(__APPLE__)
#define SYS_LIBEXT	".dylib"
#else
#define SYS_LIBEXT	".so"
#endif

extern qboolean		ActiveApp;
extern qboolean		Minimized;
extern unsigned		sys_msg_time;
extern unsigned		sys_frame_time;

// sys_sdl.c
const char	*Sys_BinaryDir( void );		// with a trailing slash

// vid_sdl.c
SDL_Window	*VID_GetWindow( void );
void		VID_ToggleFullscreen( void );
void		VID_WindowMoved( int x, int y );

// in_sdl.c
void		IN_NewWindow( void );
void		IN_PumpEvents( void );

// cd audio, sound
void		SNDDMA_DeviceRemoved( SDL_AudioDeviceID which );
void		CDAudio_Activate( qboolean active );

#endif
