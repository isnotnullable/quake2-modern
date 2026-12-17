/*
Copyright (C) 2026 isnotnullable

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

See the GNU General Public License for more details.
*/
// sv_gamebench.c -- time the game DLL on a scripted run
//
// "gamebench <frames> [file [dumpfrom]]" on a running map puts a scripted player in
// client slot 1 (no network: the game API is called directly), gives it
// god mode, and runs that many 100 ms game frames as fast as it can.  The
// player runs, turns, jumps and fires on a fixed script, so monsters wake
// up and fight.  It times each frame's ClientThink + RunFrame, which is
// all game code (and, for a bridged 32-bit game, the emulator), and
// checksums the world after every frame.  The same DLL on the same map
// must give the same checksums natively and through bridge32; [file]
// gets one line per frame so two runs can be compared, and from frame
// [dumpfrom] on, every edict as well, to see where two runs part ways.
// (On the command line a '-' ends a + command, so keep dashes out of the
// file name: +gamebench 1000 bench.txt.)

#include "server.h"

static void B32_strncpyz (char *dst, const char *src, int size)
{
	strncpy (dst, src ? src : "", size - 1);
	dst[size - 1] = 0;
}

static int B_CompareUs (const void *a, const void *b)
{
	unsigned long long x = *(const unsigned long long *)a;
	unsigned long long y = *(const unsigned long long *)b;
	return x < y ? -1 : x > y;
}

static unsigned B_Hash (unsigned h, const void *data, int len)
{
	const byte *p = data;
	while (len--)
		h = (h ^ *p++) * 16777619u;
	return h;
}

// every edict in use: entity state, solidity and the client's player state
static unsigned B_WorldHash (int *count)
{
	unsigned	h = 2166136261u;
	edict_t		*e;
	int			i, n = 0;

	for (i = 0; i < ge->num_edicts; i++)
	{
		e = EDICT_NUM (i);
		if (!e->inuse)
			continue;
		n++;
		h = B_Hash (h, &i, sizeof(i));
		h = B_Hash (h, &e->s, sizeof(e->s));
		h = B_Hash (h, &e->solid, sizeof(e->solid));
		h = B_Hash (h, &e->svflags, sizeof(e->svflags));
		h = B_Hash (h, e->mins, sizeof(vec3_t) * 2);
		if (e->client)
			h = B_Hash (h, &e->client->ps, sizeof(player_state_t));
	}
	*count = n;
	return h;
}

// the player's script: run in a slowly turning circle, look up and down,
// fire in bursts and jump now and then
static void B_ScriptCmd (int frame, usercmd_t *cmd)
{
	float	yaw = frame * 7.0f;
	float	pitch = (frame % 40 < 20) ? (frame % 20) - 10.0f : 10.0f - (frame % 20);

	memset (cmd, 0, sizeof(*cmd));
	cmd->msec = 100;
	cmd->angles[YAW] = ANGLE2SHORT (yaw);
	cmd->angles[PITCH] = ANGLE2SHORT (pitch);
	cmd->forwardmove = (frame % 60 < 50) ? 400 : -200;
	cmd->sidemove = (frame % 90 < 30) ? 200 : 0;
	if (frame % 25 == 0)
		cmd->upmove = 200;
	if (frame % 10 < 6)
		cmd->buttons = BUTTON_ATTACK;
	cmd->lightlevel = 128;
}

static void B_Command (edict_t *ent, char *text)
{
	Cmd_TokenizeString (text, false);
	ge->ClientCommand (ent);
}

// every edict in use, one line each, for finding where two runs part ways
static void B_Dump (FILE *f, int frame)
{
	edict_t		*e;
	int			j;

	for (j = 0; j < ge->num_edicts; j++)
	{
		e = EDICT_NUM (j);
		if (!e->inuse)
			continue;
		fprintf (f, "# %d ent %d model %d frame %d event %d effects %x solid %d svflags %x"
			" origin %.9g %.9g %.9g angles %.9g %.9g %.9g mins %.9g %.9g %.9g maxs %.9g %.9g %.9g\n",
			frame, j, e->s.modelindex, e->s.frame, e->s.event, e->s.effects, e->solid, e->svflags,
			e->s.origin[0], e->s.origin[1], e->s.origin[2], e->s.angles[0], e->s.angles[1], e->s.angles[2],
			e->mins[0], e->mins[1], e->mins[2], e->maxs[0], e->maxs[1], e->maxs[2]);
		if (e->client)
			fprintf (f, "# %d ent %d pm_type %d origin %d %d %d velocity %d %d %d flags %d viewangles %.9g %.9g %.9g kick %.9g %.9g %.9g health %d\n",
				frame, j, e->client->ps.pmove.pm_type,
				e->client->ps.pmove.origin[0], e->client->ps.pmove.origin[1], e->client->ps.pmove.origin[2],
				e->client->ps.pmove.velocity[0], e->client->ps.pmove.velocity[1], e->client->ps.pmove.velocity[2],
				e->client->ps.pmove.pm_flags,
				e->client->ps.viewangles[0], e->client->ps.viewangles[1], e->client->ps.viewangles[2],
				e->client->ps.kick_angles[0], e->client->ps.kick_angles[1], e->client->ps.kick_angles[2],
				e->client->ps.stats[STAT_HEALTH]);
	}
}

void SV_GameBench_f (void)
{
	int					frames, i, count;
	edict_t				*ent;
	client_t			*cl;
	usercmd_t			cmd;
	char				userinfo[MAX_INFO_STRING];
	unsigned long long	t0, t1, total, *times;
	unsigned			hash;
	FILE				*out = NULL;
	int					dumpfrom;

	if (Cmd_Argc () < 2)
	{
		Com_Printf ("usage: gamebench <frames> [file [dumpfrom]]\n");
		return;
	}
	if (sv.state != ss_game || !ge)
	{
		Com_Printf ("gamebench: start a map first (map base1)\n");
		return;
	}
	frames = atoi (Cmd_Argv (1));
	dumpfrom = Cmd_Argc () > 3 ? atoi (Cmd_Argv (3)) : frames;
	if (frames < 1)
		frames = 1;
	if (Cmd_Argc () > 2)
	{
		out = fopen (Cmd_Argv (2), "w");
		if (!out)
			Com_Printf ("gamebench: couldn't write %s\n", Cmd_Argv (2));
	}

	cl = svs.clients;
	if (cl->state != cs_free)
	{
		Com_Printf ("gamebench: client slot 1 is taken; use a dedicated server\n");
		if (out)
			fclose (out);
		return;
	}

	// a client slot with no connection: messages to it are dropped
	ent = EDICT_NUM (1);
	cl->edict = ent;
	SZ_Init (&cl->netchan.message, cl->netchan.message_buf, sizeof(cl->netchan.message_buf));
	cl->netchan.message.allowoverflow = true;
	SZ_Init (&cl->datagram, cl->datagram_buf, sizeof(cl->datagram_buf));
	cl->datagram.allowoverflow = true;

	// A real connect gets an "ip" key from SV_DirectConnect; mods such as Gloom
	// refuse a player without it, so the scripted one comes from loopback.
	B32_strncpyz (userinfo, "\\name\\bench\\skin\\male/grunt\\hand\\2\\fov\\90\\rate\\25000\\ip\\127.0.0.1", sizeof(userinfo));
	if (!ge->ClientConnect (ent, userinfo))
	{
		Com_Printf ("gamebench: the game refused the player: %s\n", Info_ValueForKey (userinfo, "rejmsg"));
		if (out)
			fclose (out);
		return;
	}
	ge->ClientBegin (ent);
	B_Command (ent, "god");

	times = Z_Malloc (frames * sizeof(*times));
	total = 0;
	hash = 0;
	count = 0;
	if (out)
		fprintf (out, "frame hash edicts x y z health us\n");

	for (i = 0; i < frames; i++)
	{
		edict_t		*e;
		int			j;

		B_ScriptCmd (i, &cmd);

		// what SV_PrepWorldFrame and SV_RunGameFrame do
		for (j = 0; j < ge->num_edicts; j++)
		{
			e = EDICT_NUM (j);
			e->s.event = 0;
		}
		sv.framenum++;
		sv.time = sv.framenum * 100;

		t0 = Sys_Microseconds ();
		ge->ClientThink (ent, &cmd);
		ge->RunFrame ();
		t1 = Sys_Microseconds ();

		times[i] = t1 - t0;
		total += times[i];

		SZ_Clear (&sv.multicast);
		SZ_Clear (&cl->netchan.message);
		SZ_Clear (&cl->datagram);

		hash = B_WorldHash (&count);
		if (out && i >= dumpfrom)
			B_Dump (out, i);
		if (out)
			fprintf (out, "%d %08x %d %.3f %.3f %.3f %d %llu\n", i, hash, count,
				ent->s.origin[0], ent->s.origin[1], ent->s.origin[2],
				ent->client ? ent->client->ps.stats[STAT_HEALTH] : 0, times[i]);
	}

	ge->ClientDisconnect (ent);
	cl->edict = NULL;
	SZ_Clear (&sv.multicast);

	qsort (times, frames, sizeof(*times), B_CompareUs);
	Com_Printf ("gamebench: %d frames, %.1f ms of game code, %.1f us a frame "
		"(median %llu, 99th %llu, max %llu), %d edicts, checksum %08x\n",
		frames, total / 1000.0, (double)total / frames,
		times[frames / 2], times[frames * 99 / 100], times[frames - 1], count, hash);
	if (out)
	{
		fprintf (out, "# frames %d total_us %llu median_us %llu p99_us %llu max_us %llu edicts %d checksum %08x\n",
			frames, total, times[frames / 2], times[frames * 99 / 100], times[frames - 1], count, hash);
		fclose (out);
	}
	Z_Free (times);
}
