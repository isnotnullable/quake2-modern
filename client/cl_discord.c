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
// cl_discord.c -- Discord Rich Presence, Join and Ask to Join (Modern only,
// off by default).  Talks to the Discord app over its local IPC protocol
// (discord_rpc.c, sdl/discord_ipc.c); no Discord SDK is linked.
//
//   cl_discord 0          off (the default, and always in Pure Q2)
//   cl_discord 1          Rich Presence
//   cl_discord 2          Rich Presence, Join and Ask to Join
//   cl_discord 3          Rich Presence and a "Join game" button with the
//                         invite link (cl_links.c): works for friends who
//                         don't have Q2 Modern yet, but no Ask to Join
//   cl_discord_appid      the Discord application id (the project's "q2-modern"
//                         application by default; "" turns it all off)
//   cl_discord_address    public ip:port to advertise when hosting
//
// When Discord isn't running nothing is printed (except with developer 1)
// and nothing waits: the connection is retried every 15 s, doubling to 2 min.

#include "client.h"
#include "discord_rpc.h"
#include <time.h>

// the project's Discord application, "q2-modern" (registered 2026-12-16)
#define DISCORD_APPID		"1582584593607819356"

#define RETRY_FIRST_MS		15000
#define RETRY_MAX_MS		120000
#define UPDATE_MIN_MS		5000	// Discord allows 5 presence updates in 20 s
#define REQUEST_LIFE_MS		30000
#define MAX_REQUESTS		4

typedef enum { DS_OFF, DS_WAITING, DS_HANDSHAKE, DS_READY } dstate_t;

typedef struct
{
	char	user_id[32];
	char	name[40];
	int		expires;
} joinreq_t;

static cvar_t	*cl_discord;
static cvar_t	*cl_discord_appid;
static cvar_t	*cl_discord_address;

static struct
{
	dstate_t		state;
	int				retry_at, retry_ms;
	int				nonce;
	unsigned char	rbuf[DRPC_MAX_PAYLOAD + 8];
	int				rlen;

	char			sent[2048];		// the last presence sent (without nonce)
	int				last_update;
	qboolean		subscribed;

	char			place[160];		// what the start time belongs to
	long long		start;

	char			conn_id[32];		// the application id connected as
	char			registered_id[32];	// the URL scheme registered for

	joinreq_t		req[MAX_REQUESTS];
	int				numreq;
} ds;

static void DS_Copy (char *dst, const char *src, int size)
{
	strncpy (dst, src, size - 1);
	dst[size - 1] = 0;
}

static void DS_Print (char *fmt, ...)
{
	va_list		argptr;
	char		msg[1024];

	if (!Cvar_VariableValue ("developer"))
		return;
	va_start (argptr, fmt);
	vsnprintf (msg, sizeof(msg), fmt, argptr);
	va_end (argptr);
	Com_Printf ("discord: %s\n", msg);
}

static int DS_Mode (void)
{
	int		m = (int)cl_discord->value;

	if (!cl_discord_appid->string[0])
		return 0;
	return m < 0 ? 0 : m > 3 ? 3 : m;
}

static qboolean DS_Send (int op, const char *json)
{
	unsigned char	frame[4096];
	int				len;

	len = DRPC_EncodeFrame (op, json, frame, sizeof(frame));
	if (len < 0 || !DIPC_Write (frame, len))
		return false;
	return true;
}

static void DS_Disconnect (qboolean retry_soon)
{
	DIPC_Close ();
	ds.state = DS_WAITING;
	ds.rlen = 0;
	ds.sent[0] = 0;
	ds.subscribed = false;
	ds.numreq = 0;
	if (retry_soon)
	{
		ds.retry_ms = RETRY_FIRST_MS / 2;
		ds.retry_at = Sys_Milliseconds ();
		return;
	}
	ds.retry_ms *= 2;
	if (ds.retry_ms > RETRY_MAX_MS)
		ds.retry_ms = RETRY_MAX_MS;
	ds.retry_at = Sys_Milliseconds () + ds.retry_ms;
}

/*
==============================================================================

WHAT THE PLAYER IS DOING

==============================================================================
*/

// "maps/base1.bsp" -> "base1"
static void DS_MapName (char *out, int size)
{
	char	*s = cl.configstrings[CS_MODELS+1], *slash, *dot;

	out[0] = 0;
	if (!s[0])
		return;
	slash = strrchr (s, '/');
	DS_Copy (out, slash ? slash + 1 : s, size);
	dot = strrchr (out, '.');
	if (dot)
		*dot = 0;
}

static int DS_PlayerCount (int maxclients)
{
	int		i, n = 0;

	if (maxclients > MAX_CLIENTS)
		maxclients = MAX_CLIENTS;
	for (i = 0 ; i < maxclients ; i++)
		if (cl.configstrings[CS_PLAYERSKINS+i][0])
			n++;
	return n;
}

// the public address to put in the join secret, or false for none
static void DS_Build (int mode, char *details, char *state, int size,
					  char *party, char *secret, char *joinurl, int *count, int *max)
{
	static const char *skills[] = {"Easy", "Medium", "Hard", "Nightmare"};
	char	map[64], title[80], addr[128], *mode_name, *why;
	int		maxclients, sv, skill;

	details[0] = state[0] = party[0] = secret[0] = joinurl[0] = 0;
	*count = *max = 0;

	sv = Com_ServerState ();
	if (cls.state == ca_disconnected)
	{
		DS_Copy (details, "In the menus", size);
		return;
	}
	if (cls.state != ca_active)
	{
		DS_Copy (details, "Connecting", size);
		return;
	}
	if (sv == 3 || cl.cinematictime > 0)	// ss_cinematic
	{
		DS_Copy (details, "Watching a cinematic", size);
		return;
	}

	DS_MapName (map, sizeof(map));
	DS_Copy (title, cl.configstrings[CS_NAME], sizeof(title));
	if (!title[0])
		DS_Copy (title, map, sizeof(title));
	if (sv == 4)	// ss_demo
	{
		DS_Copy (details, "Watching a demo", size);
		Com_sprintf (state, size, "%s (%s)", title, map);
		return;
	}

	maxclients = atoi (cl.configstrings[CS_MAXCLIENTS]);
	if (maxclients <= 1)
	{
		skill = (int)Cvar_VariableValue ("skill");
		if (skill < 0) skill = 0;
		if (skill > 3) skill = 3;
		Com_sprintf (details, size, "Single player: %s (%s)", title, map);
		DS_Copy (state, skills[skill], size);
		return;
	}

	// multiplayer: the mode is only known when hosting
	mode_name = "Multiplayer";
	if (sv)
	{
		if (Cvar_VariableValue ("deathmatch"))
			mode_name = "Deathmatch";
		else if (Cvar_VariableValue ("coop"))
			mode_name = "Co-op";
	}
	Com_sprintf (details, size, "%s: %s (%s)", mode_name, title, map);
	DS_Copy (state, sv ? "Hosting" : "In a server", size);
	*count = DS_PlayerCount (maxclients);
	*max = maxclients;

	// everyone on the same server is in the same party.  Mode 2 offers
	// Discord's own Join (needs Q2 Modern installed), mode 3 a button with
	// the invite link, which also works for friends who don't have it yet;
	// Discord takes one or the other, not both
	if (mode >= 2 && CL_InviteAddress (addr, sizeof(addr), &why))
	{
		if (mode == 2)
			DRPC_MakeSecret (secret, 128, addr);
		else
			Com_sprintf (joinurl, 256, "%sjoin/#%s", INVITE_PAGE, addr);
		Com_sprintf (party, 64, "q2m1-%08x", DRPC_Hash (addr));
	}
	else
		Com_sprintf (party, 64, "q2m1-%08x",
			DRPC_Hash (NET_AdrToString (cls.netchan.remote_address)));
}

static void DS_UpdatePresence (int mode, qboolean force)
{
	char			details[160], state[160], party[64], secret[160], joinurl[256];
	char			json[2048], place[160];
	drpc_activity_t	a;
	int				count, max, now, nb = 0;

	DS_Build (mode, details, state, sizeof(details), party, secret, joinurl, &count, &max);

	// the clock restarts when the place changes (a new map, the menus)
	Com_sprintf (place, sizeof(place), "%s", details);
	if (strcmp (place, ds.place))
	{
		DS_Copy (ds.place, place, sizeof(ds.place));
		ds.start = (long long)time (NULL);
	}

	memset (&a, 0, sizeof(a));
	a.details = details;
	a.state = state;
	a.start = ds.start;
	a.party_id = party[0] ? party : NULL;
	a.party_size = count;
	a.party_max = max;
	a.join_secret = secret[0] ? secret : NULL;
	if (!a.join_secret)
	{
		// buttons, seen by others: the invite, and where to get the game
		if (joinurl[0])
		{
			a.button_label[nb] = "Join game";
			a.button_url[nb++] = joinurl;
		}
		a.button_label[nb] = "Get Q2 Modern";
		a.button_url[nb++] = INVITE_PAGE;
	}
	a.num_buttons = nb;

	// compare without the nonce
	if (DRPC_SetActivity (json, sizeof(json), DIPC_Pid (), &a, 0) < 0)
		return;
	if (!strcmp (json, ds.sent))
		return;
	now = Sys_Milliseconds ();
	if (!force && ds.sent[0] && now - ds.last_update < UPDATE_MIN_MS)
		return;		// sent when the limit allows

	DS_Copy (ds.sent, json, sizeof(ds.sent));
	ds.last_update = now;
	DRPC_SetActivity (json, sizeof(json), DIPC_Pid (), &a, ++ds.nonce);
	if (!DS_Send (DRPC_OP_FRAME, json))
		DS_Disconnect (false);
}

/*
==============================================================================

JOIN AND ASK TO JOIN

==============================================================================
*/

static void DS_Subscribe (qboolean on)
{
	char	json[256];

	if (ds.subscribed == on)
		return;
	DRPC_Subscribe (json, sizeof(json), "ACTIVITY_JOIN", on, ++ds.nonce);
	DS_Send (DRPC_OP_FRAME, json);
	DRPC_Subscribe (json, sizeof(json), "ACTIVITY_JOIN_REQUEST", on, ++ds.nonce);
	DS_Send (DRPC_OP_FRAME, json);
	ds.subscribed = on;
	if (!on)
		ds.numreq = 0;
}

static void DS_Reply (int i, qboolean accept)
{
	char	json[256];

	if (i < 0 || i >= ds.numreq)
		return;
	if (ds.state == DS_READY)
	{
		DRPC_ReplyJoinRequest (json, sizeof(json), ds.req[i].user_id, accept, ++ds.nonce);
		DS_Send (DRPC_OP_FRAME, json);
	}
	if (accept)
		Com_Printf ("Discord: invited %s to join.\n", ds.req[i].name);
	memmove (&ds.req[i], &ds.req[i+1], (ds.numreq - i - 1) * sizeof(ds.req[0]));
	ds.numreq--;
}

static void DS_OnJoin (const char *json, int len)
{
	char	secret[160], addr[160];

	if (!DRPC_JsonGet (json, len, "data.secret", secret, sizeof(secret))
		|| !DRPC_ParseSecret (secret, addr, sizeof(addr)))
	{
		DS_Print ("join with a bad secret");
		return;
	}
	Com_Printf ("Discord: joining %s\n", addr);
	Cbuf_AddText (va("connect %s\n", addr));
}

static void DS_OnJoinRequest (const char *json, int len)
{
	joinreq_t	*r;
	char		*s;
	int			i;

	if (ds.numreq == MAX_REQUESTS)
		DS_Reply (0, false);		// the oldest goes
	r = &ds.req[ds.numreq];
	if (!DRPC_JsonGet (json, len, "data.user.id", r->user_id, sizeof(r->user_id)))
		return;
	for (s = r->user_id ; *s ; s++)
		if (*s < '0' || *s > '9')
			return;
	for (i = 0 ; i < ds.numreq ; i++)
		if (!strcmp (ds.req[i].user_id, r->user_id))
			return;		// already listed
	if (!DRPC_JsonGet (json, len, "data.user.global_name", r->name, sizeof(r->name))
		|| !r->name[0])
		if (!DRPC_JsonGet (json, len, "data.user.username", r->name, sizeof(r->name)))
			DS_Copy (r->name, "Someone", sizeof(r->name));
	r->expires = Sys_Milliseconds () + REQUEST_LIFE_MS;
	ds.numreq++;
	Com_Printf ("Discord: %s asks to join. discord_accept or discord_decline\n", r->name);
	S_StartLocalSound ("misc/talk.wav");
}

static void DS_HandleFrame (const char *json, int len)
{
	char	cmd[48], evt[48], msg[128];

	DRPC_JsonGet (json, len, "cmd", cmd, sizeof(cmd));
	DRPC_JsonGet (json, len, "evt", evt, sizeof(evt));

	if (!strcmp (evt, "READY"))
	{
		ds.state = DS_READY;
		ds.retry_ms = RETRY_FIRST_MS;
		ds.sent[0] = 0;
		DS_Print ("connected");
		return;
	}
	if (!strcmp (evt, "ERROR"))
	{
		DRPC_JsonGet (json, len, "data.message", msg, sizeof(msg));
		DS_Print ("%s error: %s", cmd, msg);
		return;
	}
	if (strcmp (cmd, "DISPATCH"))
		return;		// replies to our own commands
	if (!strcmp (evt, "ACTIVITY_JOIN"))
		DS_OnJoin (json, len);
	else if (!strcmp (evt, "ACTIVITY_JOIN_REQUEST"))
		DS_OnJoinRequest (json, len);
}

/*
==============================================================================

THE CONNECTION

==============================================================================
*/

static void DS_Connect (void)
{
	char	json[128];

	if (!DIPC_Open ())
	{
		DS_Disconnect (false);
		return;
	}
	DS_Copy (ds.conn_id, cl_discord_appid->string, sizeof(ds.conn_id));
	DRPC_Handshake (json, sizeof(json), ds.conn_id);
	if (!DS_Send (DRPC_OP_HANDSHAKE, json))
	{
		DS_Disconnect (false);
		return;
	}
	ds.state = DS_HANDSHAKE;
	ds.rlen = 0;
}

static void DS_ReadAll (void)
{
	static char	text[DRPC_MAX_PAYLOAD + 1];
	const char	*json;
	int			n, op, jlen;

	for (;;)
	{
		n = DIPC_Read (ds.rbuf + ds.rlen, sizeof(ds.rbuf) - ds.rlen);
		if (n < 0)
		{
			DS_Print ("connection closed");
			DS_Disconnect (false);
			return;
		}
		if (!n)
			return;
		ds.rlen += n;

		while ((n = DRPC_DecodeFrame (ds.rbuf, ds.rlen, &op, &json, &jlen)) > 0)
		{
			memcpy (text, json, jlen);
			text[jlen] = 0;
			memmove (ds.rbuf, ds.rbuf + n, ds.rlen - n);
			ds.rlen -= n;
			switch (op)
			{
			case DRPC_OP_FRAME:
				DS_HandleFrame (text, jlen);
				break;
			case DRPC_OP_PING:
				DS_Send (DRPC_OP_PONG, text);
				break;
			case DRPC_OP_CLOSE:
				DS_Print ("closed by Discord: %s", text);
				DS_Disconnect (false);
				return;
			}
		}
		if (n < 0 || ds.rlen == sizeof(ds.rbuf))
		{
			DS_Print ("bad data");
			DS_Disconnect (false);
			return;
		}
	}
}

// the discord-<appid> URL scheme, so a Join can start the game: there
// while cl_discord is 2, removed when it's set lower
static void DS_Register (int mode)
{
	const char	*id = cl_discord_appid->string;

	if (ds.registered_id[0] && strcmp (ds.registered_id, id))
	{
		DIPC_RegisterScheme (ds.registered_id, 0);
		ds.registered_id[0] = 0;
	}
	if (mode == 2)
	{
		if (!ds.registered_id[0])
		{
			DS_Print ("launch command %s", DIPC_RegisterScheme (id, 1)
				? "registered" : "not registered");
			DS_Copy (ds.registered_id, id, sizeof(ds.registered_id));
		}
	}
	else
	{
		if (id[0])
			DIPC_RegisterScheme (id, 0);
		ds.registered_id[0] = 0;
	}
}

/*
==================
CL_Discord_Frame

Once a client frame.  Costs nothing while off or while Discord is away.
==================
*/
void CL_Discord_Frame (void)
{
	int		mode, now, i;
	char	json[512];

	if (!cl_discord)
		return;
	mode = DS_Mode ();

	// the launch command follows the setting, also while Discord is closed
	if (cl_discord->modified || cl_discord_appid->modified)
	{
		cl_discord->modified = cl_discord_appid->modified = false;
		if (ds.state >= DS_HANDSHAKE && strcmp (ds.conn_id, cl_discord_appid->string))
			DS_Disconnect (true);		// another application: start over
		DS_Register (mode);
	}

	if (!mode)
	{
		if (ds.state == DS_READY)
		{
			DRPC_SetActivity (json, sizeof(json), DIPC_Pid (), NULL, ++ds.nonce);
			DS_Send (DRPC_OP_FRAME, json);
		}
		if (ds.state != DS_OFF)
		{
			DIPC_Close ();
			memset (&ds, 0, sizeof(ds));
		}
		return;
	}

	now = Sys_Milliseconds ();
	if (ds.state == DS_OFF)
	{
		ds.state = DS_WAITING;
		ds.retry_ms = RETRY_FIRST_MS / 2;	// doubled on the first miss
		ds.retry_at = now;
	}
	if (ds.state == DS_WAITING)
	{
		if (now - ds.retry_at < 0)
			return;
		DS_Connect ();
		if (ds.state == DS_WAITING)
			return;
	}

	DS_ReadAll ();
	if (ds.state == DS_HANDSHAKE && now - ds.retry_at > 10000)
	{
		DS_Print ("no answer to the handshake");
		DS_Disconnect (false);
	}
	if (ds.state != DS_READY)
		return;

	DS_Subscribe (mode == 2);
	DS_UpdatePresence (mode, false);

	for (i = 0 ; i < ds.numreq ; )
		if (now - ds.req[i].expires >= 0)
			DS_Reply (i, false);
		else
			i++;
}

/*
==================
CL_Discord_Draw

The Ask to Join request, on screen while it waits.
==================
*/
void CL_Discord_Draw (void)
{
	char	line[160], *key;
	int		i, k, y;

	if (!ds.numreq || cls.key_dest == key_console)
		return;

	key = NULL;
	for (k = 0 ; k < 256 ; k++)
		if (keybindings[k] && !Q_stricmp (keybindings[k], "discord_accept"))
		{
			key = Key_KeynumToString (k);
			break;
		}

	Com_sprintf (line, sizeof(line), "%s asks to join (Discord)", ds.req[0].name);
	y = viddef.height / 4;
	DrawAltString ((viddef.width - (int)strlen (line) * 8) / 2, y, line);
	if (key)
	{
		char	*dkey = "?";

		for (i = 0 ; i < 256 ; i++)
			if (keybindings[i] && !Q_stricmp (keybindings[i], "discord_decline"))
			{
				dkey = Key_KeynumToString (i);
				break;
			}
		Com_sprintf (line, sizeof(line), "%s accept, %s decline", key, dkey);
	}
	else
		DS_Copy (line, "console: discord_accept / discord_decline", sizeof(line));
	DrawString ((viddef.width - (int)strlen (line) * 8) / 2, y + 10, line);
}

static void CL_Discord_Accept_f (void)
{
	if (!ds.numreq)
		Com_Printf ("No one is asking to join.\n");
	DS_Reply (0, true);
}

static void CL_Discord_Decline_f (void)
{
	if (!ds.numreq)
		Com_Printf ("No one is asking to join.\n");
	DS_Reply (0, false);
}

static void CL_Discord_Status_f (void)
{
	static const char *names[] = {"off", "Discord not found", "connecting", "connected"};

	if (!cl_discord_appid->string[0])
		Com_Printf ("Discord: no application id (cl_discord_appid)\n");
	Com_Printf ("Discord: cl_discord %i, %s\n", DS_Mode (), names[ds.state]);
	if (ds.sent[0])
		Com_Printf ("presence: %s\n", ds.sent);
	if (ds.numreq)
		Com_Printf ("%s asks to join\n", ds.req[0].name);
}

void CL_Discord_Init (void)
{
	cl_discord = Cvar_Get ("cl_discord", "0", CVAR_ARCHIVE);
	// not archived: config.cfg would otherwise keep an old value over a new
	// default.  Forks or tests set their own from autoexec.cfg.
	cl_discord_appid = Cvar_Get ("cl_discord_appid", DISCORD_APPID, 0);
	cl_discord_address = Cvar_Get ("cl_discord_address", "", CVAR_ARCHIVE);
	cl_discord->modified = true;

	Cmd_AddCommand ("discord_accept", CL_Discord_Accept_f);
	Cmd_AddCommand ("discord_decline", CL_Discord_Decline_f);
	Cmd_AddCommand ("discord_status", CL_Discord_Status_f);
}

void CL_Discord_Shutdown (void)
{
	char	json[512];

	if (ds.state == DS_READY)
	{
		DRPC_SetActivity (json, sizeof(json), DIPC_Pid (), NULL, ++ds.nonce);
		DS_Send (DRPC_OP_FRAME, json);
	}
	DIPC_Close ();
	ds.state = DS_OFF;
}
