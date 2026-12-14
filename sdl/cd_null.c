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
// cd_null.c -- no CD audio.  Music from a CD drive is not supported on the
// SDL platform layer; the cd commands and cvars are accepted and ignored.

#include "../client/client.h"

void CDAudio_Play(int track, qboolean looping)
{
}

void CDAudio_Stop(void)
{
}

void CDAudio_Resume(void)
{
}

void CDAudio_Update(void)
{
}

int CDAudio_Init(void)
{
	Cvar_Get ("cd_nocd", "1", 0);
	return 0;
}

void CDAudio_Shutdown(void)
{
}

void CDAudio_Activate (qboolean active)
{
}
