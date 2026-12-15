/*
Copyright (C) 2026 quake2-modern contributors

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

See the GNU General Public License for more details.
*/
// cl_portmap.c -- the on-screen "others can join you at ..." notice when
// hosting a multiplayer game (the router work is in qcommon/net_portmap.c)

#include "client.h"

#define NOTICE_MS	12000

static int	notice_serial;
static int	notice_until;		// cls.realtime; 0 = waiting to start

/*
================
SCR_DrawPortMapNotice

Shows the router result for a few seconds near the top of the screen once
the host is in the game: where others can join, or what to do if the port
couldn't be opened.
================
*/
void SCR_DrawPortMapNotice (void)
{
	pmstate_t	state;
	int			port, serial, i, y, cols;
	char		lines[2][160];

	if (!Com_ServerState () || Cvar_VariableValue ("maxclients") <= 1)
		return;

	serial = NET_PortMap_Status (&state, &port, NULL, NULL, 0, NULL);
	if (state == PM_IDLE || state == PM_WORKING)
		return;
	if (serial != notice_serial)
	{
		notice_serial = serial;
		notice_until = 0;
	}
	if (cls.state != ca_active || cls.key_dest == key_menu)
		return;
	if (!notice_until)
		notice_until = cls.realtime + NOTICE_MS;
	if (cls.realtime > notice_until)
		return;

	NET_PortMap_Describe (lines[0], sizeof(lines[0]), lines[1], sizeof(lines[1]));
	cols = viddef.width / 8 - 2;
	y = 32;
	for (i = 0 ; i < 2 ; i++)
	{
		char	*s = lines[i];
		// word-wrap to the screen width
		while (*s)
		{
			int		len = (int)strlen (s), n = len, x, k;
			if (len > cols)
			{
				for (n = cols ; n > 0 && s[n] != ' ' ; n--)
					;
				if (n <= 0)
					n = cols;
			}
			x = (viddef.width - n * 8) / 2;
			for (k = 0 ; k < n ; k++)
				re.DrawChar (x + k * 8, y, i == 0 ? (s[k] ^ 0x80) : s[k]);
			y += 10;
			s += n;
			while (*s == ' ')
				s++;
		}
	}
}
