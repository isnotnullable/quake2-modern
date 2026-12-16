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
// cl_links.c -- invite links.
//
//   invite        copies a link to the game you're in, for pasting into
//                 Discord or anywhere: https://.../join/#<host:port>.  The
//                 page opens Q2 Modern at that address, or offers the
//                 download to friends who don't have it yet.
//   cl_links 1    the game registers q2modern:// links for the current
//                 user (sdl/links_sdl.c), so the page can start it
//   gamedata      where the game data is read from; "gamedata find" looks
//                 again on the next start
//
// A link opened while the game is running reaches it through a file next to
// the game (sdl/links_sdl.c), checked twice a second.

#include "client.h"
#include "discord_rpc.h"

int  Sys_TakePassedLink (char *out, int size);
int  Sys_RegisterLinks (int on);
void Sys_ForgetGameData (void);
int  Sys_CopyText (const char *text);

static cvar_t	*cl_links;

/*
==================
CL_InviteAddress

The public address others can join the game at: the server you're on, or,
when you host, the router's public address (net_portmap.c) or
cl_discord_address.  false with a reason when there's none.
==================
*/
qboolean CL_InviteAddress (char *out, int size, char **why)
{
	char		ext[48], *a;
	pmstate_t	state;
	int			port, svport = (int)Cvar_VariableValue ("port");

	*why = NULL;
	if (cls.state < ca_connected)
	{
		*why = "You're not in a game.";
		return false;
	}
	if (Com_ServerState () == 3 || Com_ServerState () == 4)	// ss_cinematic, ss_demo
	{
		*why = "That's a demo or a cinematic.";
		return false;
	}
	if (Com_ServerState ())
	{
		if (atoi (cl.configstrings[CS_MAXCLIENTS]) <= 1)
		{
			*why = "Single player games can't be joined.";
			return false;
		}
		a = Cvar_VariableString ("cl_discord_address");
		if (a[0])
		{
			if (!strchr (a, ':'))
				a = va("%s:%i", a, svport ? svport : PORT_SERVER);
		}
		else
		{
			NET_PortMap_Status (&state, &port, ext, NULL, sizeof(ext), NULL);
			if ((state != PM_OPEN && state != PM_DIRECT) || !ext[0])
			{
				*why = "Your router hasn't opened the port, so others can't reach you "
					"(see the message on screen), or set cl_discord_address.";
				return false;
			}
			a = va("%s:%i", ext, port ? port : (svport ? svport : PORT_SERVER));
		}
	}
	else
		a = NET_AdrToString (cls.netchan.remote_address);

	if (DRPC_IsPrivateAddress (a))
	{
		*why = "That server is on your own network; friends elsewhere can't reach it.";
		return false;
	}
	if (!DRPC_MakeSecret (out, size, a))	// checks the form
	{
		*why = "That address can't go in a link.";
		return false;
	}
	memmove (out, out + strlen (DRPC_SECRET_PREFIX), strlen (out) - strlen (DRPC_SECRET_PREFIX) + 1);
	return true;
}

static void CL_Invite_f (void)
{
	char	addr[160], link[300], *why;

	if (!CL_InviteAddress (addr, sizeof(addr), &why))
	{
		Com_Printf ("%s\nFriends can get Q2 Modern at %s\n", why, INVITE_PAGE);
		return;
	}
	Com_sprintf (link, sizeof(link), "%s#%s", INVITE_PAGE "join/", addr);
	if (Sys_CopyText (link))
		Com_Printf ("Copied an invite to %s:\n%s\nPaste it into Discord or anywhere.\n", addr, link);
	else
		Com_Printf ("Invite to %s:\n%s\n", addr, link);
}

static void CL_GameData_f (void)
{
	if (Cmd_Argc () > 1 && !Q_stricmp (Cmd_Argv (1), "find"))
	{
		Sys_ForgetGameData ();
		Com_Printf ("The game data is looked for again when Q2 Modern next starts.\n");
		return;
	}
	if (Cvar_VariableString ("cddir")[0])
		Com_Printf ("Game data from %s (saves and settings stay in %s).\n",
			Cvar_VariableString ("cddir"), FS_Gamedir ());
	else
		Com_Printf ("Game data from this folder.\n");
	Com_Printf ("\"gamedata find\" looks again on the next start.\n");
}

/*
==================
CL_Links_Frame
==================
*/
void CL_Links_Frame (void)
{
	static int	next;
	char		addr[160];
	int			now = Sys_Milliseconds ();

	if (cl_links->modified)
	{
		cl_links->modified = false;
		Sys_RegisterLinks (cl_links->value ? 1 : 0);
	}

	if (now - next < 0)
		return;
	next = now + 500;
	if (Sys_TakePassedLink (addr, sizeof(addr)))
	{
		Com_Printf ("Invite link: joining %s\n", addr);
		Cbuf_AddText (va("connect %s\n", addr));
	}
}

void CL_Links_Init (void)
{
	cl_links = Cvar_Get ("cl_links", "1", CVAR_ARCHIVE);
	cl_links->modified = true;
	Cmd_AddCommand ("invite", CL_Invite_f);
	Cmd_AddCommand ("gamedata", CL_GameData_f);
}
