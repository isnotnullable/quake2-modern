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
// The few SDL calls sdl/gamedata.c makes, for testing it without SDL
// (tools/discord-mock/test_discord.c).  There's no display: the video
// subsystem never starts, so the folder picker is never shown.

#ifndef SDL_SHIM_H
#define SDL_SHIM_H

#include <stdio.h>
#include <strings.h>
#include <stdbool.h>
#include <stdint.h>

#define SDLCALL
#define SDL_snprintf		snprintf
#define SDL_strcasecmp		strcasecmp
#define SDL_INIT_VIDEO		0x20u
#define SDL_MESSAGEBOX_INFORMATION					0x40u
#define SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT		0x1u
#define SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT		0x2u

typedef struct { uint32_t flags; int buttonID; const char *text; } SDL_MessageBoxButtonData;
typedef struct {
	uint32_t flags; void *window; const char *title; const char *message;
	int numbuttons; const SDL_MessageBoxButtonData *buttons; const void *colorScheme;
} SDL_MessageBoxData;
typedef void (SDLCALL *SDL_DialogFileCallback)(void *userdata, const char * const *filelist, int filter);

static inline bool SDL_InitSubSystem (uint32_t f) { (void)f; return false; }
static inline void SDL_QuitSubSystem (uint32_t f) { (void)f; }
static inline bool SDL_ShowMessageBox (const SDL_MessageBoxData *d, int *id) { (void)d; (void)id; return false; }
static inline bool SDL_OpenURL (const char *u) { (void)u; return false; }
static inline void SDL_ShowOpenFolderDialog (SDL_DialogFileCallback cb, void *u, void *w, const char *l, bool m)
	{ (void)w; (void)l; (void)m; cb (u, NULL, -1); }
static inline void SDL_PumpEvents (void) { }
static inline void SDL_Delay (uint32_t ms) { (void)ms; }

#endif
