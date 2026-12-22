/*
Copyright (C) 1997-2001 Id Software, Inc.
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
// sv_bridge32.c -- run a 32-bit gamex86.dll in a 64-bit engine through bridge32
//
// bridge32 (github.com/isnotnullable/bridge32, MIT) loads the DLL into a 4 GB
// guest address space and runs its x86-32 code.  This file is the game API
// glue: it gives the guest a 32-bit game_import_t whose functions call the
// engine, and gives the server a host game_export_t whose functions call
// the guest.
//
// Edicts.  The game owns the edict array, in guest memory and in the 32-bit
// layout (4-byte pointers).  The server keeps a host-layout mirror of the
// engine-visible part of every edict (and of each client's player_state),
// and the server's ge->edicts points at the mirror.  Guest memory stays the
// one source of truth:
//   * before each call into the game the mirror is written to the guest
//     (the server changes s.number, s.event, inuse and ping between calls),
//   * after it returns the whole mirror is read back,
//   * inside a call, an edict is read back when the server is about to look
//     at it: the ones passed as arguments, and each edict the area lists
//     touch during a trace or BoxEdicts (sv_edict_touch).  linkentity and
//     setmodel write their edict back straight away.
// Pointer fields (client, owner) are translated, and the area links, which
// only the server uses, live in the mirror; the guest's copy holds a tag so
// a game that wipes an edict with memset unlinks it the way it would natively.

#include "server.h"

#ifdef USE_BRIDGE32

#include <bridge32/bridge32.h>
#include <stddef.h>

static void B32_strncpyz (char *dst, const char *src, int size)
{
	strncpy (dst, src ? src : "", size - 1);
	dst[size - 1] = 0;
}

extern mapsurface_t	map_surfaces[];
extern mapsurface_t	nullsurface;
extern int			numtexinfo;

void SCR_DebugGraph (float value, int color);
void PF_Unicast (edict_t *ent, qboolean reliable);
void PF_Configstring (int index, char *val);
void PF_setmodel (edict_t *ent, char *name);
qboolean PF_inPVS (vec3_t p1, vec3_t p2);
qboolean PF_inPHS (vec3_t p1, vec3_t p2);
void PF_WriteChar (int c);
void PF_WriteByte (int c);
void PF_WriteShort (int c);
void PF_WriteLong (int c);
void PF_WriteFloat (float f);
void PF_WriteString (char *s);
void PF_WritePos (vec3_t pos);
void PF_WriteDir (vec3_t dir);
void PF_WriteAngle (float f);

/*
==============================================================================

32-bit layouts (what a gamex86.dll built by any 32-bit compiler sees)

==============================================================================
*/

// edict_t, the part the engine knows about
#define GE_S			0		// entity_state_t, 84 bytes, no pointers
#define GE_CLIENT		84
#define GE_INUSE		88
#define GE_LINKCOUNT	92
#define GE_AREA			96		// link_t: prev, next
#define GE_NUMCLUSTERS	104
#define GE_CLUSTERNUMS	108
#define GE_HEADNODE		172
#define GE_AREANUM		176
#define GE_AREANUM2		180
#define GE_SVFLAGS		184
#define GE_MINS			188
#define GE_MAXS			200
#define GE_ABSMIN		212
#define GE_ABSMAX		224
#define GE_SIZE			236
#define GE_SOLID		248
#define GE_CLIPMASK		252
#define GE_OWNER		256
#define GE_PREFIX		260

// trace_t
#define GT_PLANE		24		// cplane_t, 20 bytes
#define GT_SURFACE		44
#define GT_CONTENTS		48
#define GT_ENT			52
#define GT_SIZE			56

// pmove_t
#define GP_S			0		// pmove_state_t, 28 bytes
#define GP_CMD			28		// usercmd_t, 16 bytes
#define GP_SNAPINITIAL	44
#define GP_NUMTOUCH		48
#define GP_TOUCHENTS	52
#define GP_VIEWANGLES	180
#define GP_VIEWHEIGHT	192
#define GP_MINS			196
#define GP_MAXS			208
#define GP_GROUNDENTITY	220
#define GP_WATERTYPE	224
#define GP_WATERLEVEL	228
#define GP_TRACE		232
#define GP_POINTCONTENTS 236
#define GP_SIZE			240

// cvar_t
#define GC_NAME			0
#define GC_STRING		4
#define GC_LATCHED		8
#define GC_FLAGS		12
#define GC_MODIFIED		16
#define GC_VALUE		20
#define GC_NEXT			24
#define GC_SIZE			28

// game_export_t
#define GX_APIVERSION	0
#define GX_FUNCS		4		// 15 function pointers
#define GX_EDICTS		64
#define GX_EDICT_SIZE	68
#define GX_NUM_EDICTS	72
#define GX_MAX_EDICTS	76

enum {
	GXF_Init, GXF_Shutdown, GXF_SpawnEntities, GXF_WriteGame, GXF_ReadGame,
	GXF_WriteLevel, GXF_ReadLevel, GXF_ClientConnect, GXF_ClientBegin,
	GXF_ClientUserinfoChanged, GXF_ClientDisconnect, GXF_ClientCommand,
	GXF_ClientThink, GXF_RunFrame, GXF_ServerCommand, GXF_COUNT
};

#define AREA_TAG		0x4c4e4b31	// "LNK1": the mirror holds area links

/*
==============================================================================

state

==============================================================================
*/

typedef struct
{
	cvar_t		*host;
	uint32_t	addr;			// guest cvar_t
	char		*string;		// what the guest was last given
	char		*latched;
	uint32_t	gstring, glatched;
} gcvar_t;

typedef struct
{
	uint32_t	addr;
	int			tag;
} gtag_t;

static struct
{
	b32_process		*proc;
	b32_module		*mod;
	byte			*base;			// host address of guest address 0
	uint32_t		gexport;		// guest game_export_t
	uint32_t		funcs[GXF_COUNT];
	game_export_t	hexport;		// what the server calls

	// edicts
	uint32_t		gedicts;
	int				gsize;			// guest edict_size
	int				max_edicts;
	edict_t			*hedicts;		// host mirror, max_edicts of them
	struct gclient_s *hclients;		// one per edict, used when it has a client
	uint32_t		*gclient_addr;	// the guest client each edict pointed at

	// trace results handed to the guest point at a guest copy of the
	// map's surfaces
	uint32_t		gsurfaces;		// MAX_MAP_TEXINFO + 1 csurface_t, last one null

	gcvar_t			*cvars;
	int				numcvars, maxcvars;

	gtag_t			*tags;
	int				numtags, maxtags;

	uint32_t		argvbuf[MAX_STRING_TOKENS];
	uint32_t		argsbuf;
	uint32_t		scratch;		// strings and structs handed to exports
	uint32_t		scratch_size;

	// Pmove in progress
	uint32_t		pm_trace, pm_pointcontents;

	int				depth;			// nested guest calls
	qboolean		edicts_gone;	// Shutdown freed them
	qboolean		error_pending;
	char			error_msg[1024];
} b32g;

cvar_t	*sv_bridge32;

static inline void *G_PTR (uint32_t a)
{
	return a ? b32g.base + a : NULL;
}

static inline uint32_t G_U32 (uint32_t a)
{
	uint32_t v;
	memcpy (&v, b32g.base + a, 4);
	return v;
}

static inline void G_SETU32 (uint32_t a, uint32_t v)
{
	memcpy (b32g.base + a, &v, 4);
}

static uint32_t G_Alloc (uint32_t size)
{
	uint32_t a = b32_process_calloc (b32g.proc, size ? size : 1);
	if (!a)
		Com_Error (ERR_FATAL, "bridge32: out of guest memory (%u bytes)", size);
	return a;
}

static uint32_t G_StrDup (const char *s)
{
	uint32_t a = b32_process_strdup (b32g.proc, s ? s : "");
	if (!a)
		Com_Error (ERR_FATAL, "bridge32: out of guest memory");
	return a;
}

// a guest string argument, or "" when it is unreadable
static char *G_Str (uint32_t a)
{
	const char *s;
	if (!a)
		return NULL;
	s = b32_process_str (b32g.proc, a);
	return s ? (char *)s : "";
}

static float *G_Vec (uint32_t a)
{
	return (float *)G_PTR (a);
}

/*
==============================================================================

edict mirror

==============================================================================
*/

// A game error raised from host code: from inside a guest call it stops the
// guest, and the outermost call's B32_Leave raises it as a Com_Error
static void B32_GameError (const char *msg)
{
	if (b32g.error_pending)
		return;		// keep the first one
	B32_strncpyz (b32g.error_msg, msg, sizeof(b32g.error_msg));
	b32g.error_pending = true;
	if (b32g.depth)
		b32_cpu_stop (b32_process_cpu (b32g.proc));
}

// The game's num_edicts is guest memory, so the game can write anything
// there; the mirror and the server's loops over it only hold max_edicts.
// A count outside 0..max_edicts is a game error, and until it is raised
// the count is clamped so nothing reads or writes past the mirror.
static void B32_SyncNumEdicts (void)
{
	int n = (int)G_U32 (b32g.gexport + GX_NUM_EDICTS);

	if (n < 0 || n > b32g.max_edicts)
	{
		char msg[96];
		Com_sprintf (msg, sizeof(msg), "num_edicts %i is outside 0..%i", n, b32g.max_edicts);
		B32_GameError (msg);
		n = n < 0 ? 0 : b32g.max_edicts;
	}
	b32g.hexport.num_edicts = n;
}

static inline int B32_GuestIndex (uint32_t g)
{
	uint32_t off;
	if (!g || !b32g.gsize || g < b32g.gedicts)
		return -1;
	off = g - b32g.gedicts;
	if (off % b32g.gsize)
		return -1;
	off /= b32g.gsize;
	if ((int)off >= b32g.max_edicts)
		return -1;
	return (int)off;
}

static inline edict_t *B32_HostEdict (uint32_t g)
{
	int n = B32_GuestIndex (g);
	return n < 0 ? NULL : &b32g.hedicts[n];
}

static inline uint32_t B32_GuestEdict (edict_t *e)
{
	if (!e)
		return 0;
	return b32g.gedicts + (uint32_t)(e - b32g.hedicts) * b32g.gsize;
}

// guest -> mirror, for edict n
static void B32_Pull (int n)
{
	edict_t		*h = &b32g.hedicts[n];
	byte		*g = b32g.base + b32g.gedicts + (size_t)n * b32g.gsize;
	uint32_t	client, owner, tag;

	memcpy (&h->s, g + GE_S, sizeof(entity_state_t));
	memcpy (&h->inuse, g + GE_INUSE, 4);
	memcpy (&h->linkcount, g + GE_LINKCOUNT, 4);
	memcpy (&h->num_clusters, g + GE_NUMCLUSTERS, GE_SVFLAGS - GE_NUMCLUSTERS);
	memcpy (&h->svflags, g + GE_SVFLAGS, 4);
	memcpy (h->mins, g + GE_MINS, GE_SOLID - GE_MINS);
	memcpy (&h->solid, g + GE_SOLID, 4);
	memcpy (&h->clipmask, g + GE_CLIPMASK, 4);

	memcpy (&tag, g + GE_AREA, 4);
	if (tag != AREA_TAG)
		h->area.prev = h->area.next = NULL;	// the game wiped the edict

	memcpy (&owner, g + GE_OWNER, 4);
	h->owner = B32_HostEdict (owner);

	memcpy (&client, g + GE_CLIENT, 4);
	// the client's player_state_t and ping, which B32_Push writes back:
	// they must be guest memory, or the game has a bad pointer
	if (client && !b32_mem_host_ptr (b32_process_mem (b32g.proc), client, sizeof(player_state_t) + sizeof(int)))
	{
		B32_GameError ("an edict's client pointer is outside the game's memory");
		client = 0;
	}
	b32g.gclient_addr[n] = client;
	if (client)
	{
		h->client = &b32g.hclients[n];
		memcpy (h->client, G_PTR (client), sizeof(player_state_t) + sizeof(int));
	}
	else
		h->client = NULL;
}

// mirror -> guest, for edict n (everything but client and owner)
static void B32_Push (int n)
{
	edict_t		*h = &b32g.hedicts[n];
	byte		*g = b32g.base + b32g.gedicts + (size_t)n * b32g.gsize;
	uint32_t	tag;

	memcpy (g + GE_S, &h->s, sizeof(entity_state_t));
	memcpy (g + GE_INUSE, &h->inuse, 4);
	memcpy (g + GE_LINKCOUNT, &h->linkcount, 4);
	memcpy (g + GE_NUMCLUSTERS, &h->num_clusters, GE_SVFLAGS - GE_NUMCLUSTERS);
	memcpy (g + GE_SVFLAGS, &h->svflags, 4);
	memcpy (g + GE_MINS, h->mins, GE_SOLID - GE_MINS);
	memcpy (g + GE_SOLID, &h->solid, 4);
	memcpy (g + GE_CLIPMASK, &h->clipmask, 4);

	tag = h->area.prev ? AREA_TAG : 0;
	memcpy (g + GE_AREA, &tag, 4);

	// the server writes ping; the rest of the client belongs to the game
	if (h->client && b32g.gclient_addr[n])
		memcpy ((byte *)G_PTR (b32g.gclient_addr[n]) + sizeof(player_state_t),
			&h->client->ping, sizeof(int));
}

static void B32_PullAll (void)
{
	int i;
	if (!b32g.hedicts || b32g.edicts_gone)
		return;
	B32_SyncNumEdicts ();
	for (i = 0; i < b32g.hexport.num_edicts; i++)
		B32_Pull (i);
}

static void B32_PushAll (void)
{
	int i;
	if (!b32g.hedicts || b32g.edicts_gone)
		return;
	for (i = 0; i < b32g.hexport.num_edicts; i++)
		B32_Push (i);
}

// sv_world.c calls this for each edict an area search looks at
static void B32_Touch (edict_t *e)
{
	if (b32g.depth)
		B32_Pull ((int)(e - b32g.hedicts));
}

// an edict argument from the guest, read back into the mirror
static edict_t *B32_ArgEdict (uint32_t g)
{
	int n = B32_GuestIndex (g);
	if (n < 0)
		return NULL;
	B32_SyncNumEdicts ();
	B32_Pull (n);
	return &b32g.hedicts[n];
}

/*
==============================================================================

cvars

==============================================================================
*/

static void B32_CvarString (uint32_t *gaddr, char **copy, const char *s, uint32_t field)
{
	if (*copy && s && !strcmp (*copy, s))
		return;
	if (*copy == NULL && s == NULL)
		return;
	if (*gaddr)
		b32_process_free (b32g.proc, *gaddr);
	if (*copy)
		Z_Free (*copy);
	*copy = s ? CopyString ((char *)s) : NULL;
	*gaddr = s ? G_StrDup (s) : 0;
	G_SETU32 (field, *gaddr);
}

static void B32_CvarRefresh (gcvar_t *c)
{
	cvar_t		*h = c->host;
	uint32_t	g = c->addr;
	char		*before = c->string;
	qboolean	changed;

	changed = !before || strcmp (before, h->string);
	B32_CvarString (&c->gstring, &c->string, h->string, g + GC_STRING);
	B32_CvarString (&c->glatched, &c->latched, h->latched_string, g + GC_LATCHED);
	G_SETU32 (g + GC_FLAGS, (uint32_t)h->flags);
	memcpy (b32g.base + g + GC_VALUE, &h->value, 4);
	if (changed)
		G_SETU32 (g + GC_MODIFIED, 1);
}

static uint32_t B32_CvarMirror (cvar_t *h)
{
	int		i;
	gcvar_t	*c;

	if (!h)
		return 0;
	for (i = 0; i < b32g.numcvars; i++)
		if (b32g.cvars[i].host == h)
		{
			B32_CvarRefresh (&b32g.cvars[i]);
			return b32g.cvars[i].addr;
		}

	if (b32g.numcvars == b32g.maxcvars)
	{
		gcvar_t *n;
		b32g.maxcvars = b32g.maxcvars ? b32g.maxcvars * 2 : 64;
		n = Z_Malloc (b32g.maxcvars * sizeof(*n));
		if (b32g.cvars)
		{
			memcpy (n, b32g.cvars, b32g.numcvars * sizeof(*n));
			Z_Free (b32g.cvars);
		}
		b32g.cvars = n;
	}
	c = &b32g.cvars[b32g.numcvars++];
	memset (c, 0, sizeof(*c));
	c->host = h;
	c->addr = G_Alloc (GC_SIZE);
	G_SETU32 (c->addr + GC_NAME, G_StrDup (h->name));
	B32_CvarRefresh (c);
	return c->addr;
}

static void B32_CvarsToGuest (void)
{
	int i;
	for (i = 0; i < b32g.numcvars; i++)
		B32_CvarRefresh (&b32g.cvars[i]);
}

/*
==============================================================================

calls into the guest

==============================================================================
*/

static void B32_Fail (const char *what, b32_exit e)
{
	Com_Error (ERR_FATAL, "bridge32: %s stopped (exit %d): %s", what, (int)e,
		b32_process_last_error (b32g.proc));
}

static void B32_Enter (void)
{
	if (b32g.depth++ == 0)
	{
		B32_CvarsToGuest ();
		B32_PushAll ();
	}
}

static void B32_Leave (const char *what, b32_exit e)
{
	if (--b32g.depth == 0)
		B32_PullAll ();
	if (b32g.error_pending)
	{
		if (b32g.depth)
			return;		// unwind to the outermost call first
		b32g.error_pending = false;
		Com_Error (ERR_DROP, "Game Error: %s", b32g.error_msg);
	}
	if (e != B32_EXIT_NONE)
		B32_Fail (what, e);
}

static uint32_t B32_Call (int func, const char *sig, const b32_val *args)
{
	b32_val		ret;
	b32_exit	e;

	ret.u = 0;
	// the server never calls the game from inside a game call, so this is
	// the outermost call; a Com_Error that longjmp'd out of an earlier one
	// left the count behind
	b32g.depth = 0;
	b32g.error_pending = false;
	B32_Enter ();
	e = b32_process_call_sig (b32g.proc, b32g.funcs[func], B32_CDECL, sig, args, &ret, NULL);
	B32_Leave ("game call", e);
	return ret.u;
}

// guest copy of a host string for an export argument; released by the caller
static uint32_t B32_TempStr (const char *s)
{
	return s ? G_StrDup (s) : 0;
}

// host save paths are under basedir; the guest sees basedir as its root
static const char *B32_GuestPath (const char *path)
{
	cvar_t		*basedir = Cvar_Get ("basedir", ".", CVAR_NOSET);
	size_t		len = strlen (basedir->string);

	if (!strncmp (path, basedir->string, len) && (path[len] == '/' || path[len] == '\\'))
		path += len + 1;
	while (path[0] == '.' && (path[1] == '/' || path[1] == '\\'))
		path += 2;
	return path;
}

static void GX_Init (void)
{
	B32_Call (GXF_Init, "v()", NULL);
}

static void GX_Shutdown (void)
{
	B32_CvarsToGuest ();
	B32_PushAll ();
	// the game frees its edicts here: don't read them back
	b32g.edicts_gone = true;
	B32_Call (GXF_Shutdown, "v()", NULL);
}

static void B32_ClearMirror (void)
{
	memset (b32g.hedicts, 0, b32g.max_edicts * sizeof(edict_t));
	memset (b32g.gclient_addr, 0, b32g.max_edicts * sizeof(uint32_t));
}

static void B32_MirrorSurfaces (void)
{
	int			i;
	byte		*g = G_PTR (b32g.gsurfaces);

	for (i = 0; i < numtexinfo && i < MAX_MAP_TEXINFO; i++)
		memcpy (g + i * sizeof(csurface_t), &map_surfaces[i].c, sizeof(csurface_t));
	memcpy (g + MAX_MAP_TEXINFO * sizeof(csurface_t), &nullsurface.c, sizeof(csurface_t));
}

static void GX_SpawnEntities (char *mapname, char *entstring, char *spawnpoint)
{
	b32_val a[3];

	// the game wipes every edict; the server cleared its world already
	B32_ClearMirror ();
	B32_MirrorSurfaces ();
	a[0].p = B32_TempStr (mapname);
	a[1].p = B32_TempStr (entstring);
	a[2].p = B32_TempStr (spawnpoint);
	B32_Call (GXF_SpawnEntities, "v(ppp)", a);
	b32_process_free (b32g.proc, a[0].p);
	b32_process_free (b32g.proc, a[1].p);
	b32_process_free (b32g.proc, a[2].p);
}

static void GX_WriteGame (char *filename, qboolean autosave)
{
	b32_val a[2];
	a[0].p = B32_TempStr (B32_GuestPath (filename));
	a[1].i = autosave;
	B32_Call (GXF_WriteGame, "v(pi)", a);
	b32_process_free (b32g.proc, a[0].p);
}

static void GX_FileCall (int func, char *filename)
{
	b32_val a[1];
	a[0].p = B32_TempStr (B32_GuestPath (filename));
	B32_Call (func, "v(p)", a);
	b32_process_free (b32g.proc, a[0].p);
}

static void GX_ReadGame (char *filename) { GX_FileCall (GXF_ReadGame, filename); }
static void GX_WriteLevel (char *filename) { GX_FileCall (GXF_WriteLevel, filename); }

static void GX_ReadLevel (char *filename)
{
	B32_ClearMirror ();
	B32_MirrorSurfaces ();
	GX_FileCall (GXF_ReadLevel, filename);
}

// userinfo is a MAX_INFO_STRING buffer the game may change
static qboolean GX_UserinfoCall (int func, edict_t *ent, char *userinfo, const char *sig)
{
	b32_val		a[2];
	uint32_t	r, buf;

	buf = G_Alloc (MAX_INFO_STRING);
	B32_strncpyz (G_PTR (buf), userinfo, MAX_INFO_STRING);
	a[0].p = B32_GuestEdict (ent);
	a[1].p = buf;
	r = B32_Call (func, sig, a);
	B32_strncpyz (userinfo, G_PTR (buf), MAX_INFO_STRING);
	b32_process_free (b32g.proc, buf);
	return (qboolean)(r != 0);
}

static qboolean GX_ClientConnect (edict_t *ent, char *userinfo)
{
	return GX_UserinfoCall (GXF_ClientConnect, ent, userinfo, "i(pp)");
}

static void GX_ClientUserinfoChanged (edict_t *ent, char *userinfo)
{
	GX_UserinfoCall (GXF_ClientUserinfoChanged, ent, userinfo, "v(pp)");
}

static void GX_EntCall (int func, edict_t *ent)
{
	b32_val a[1];
	a[0].p = B32_GuestEdict (ent);
	B32_Call (func, "v(p)", a);
}

static void GX_ClientBegin (edict_t *ent) { GX_EntCall (GXF_ClientBegin, ent); }
static void GX_ClientDisconnect (edict_t *ent) { GX_EntCall (GXF_ClientDisconnect, ent); }
static void GX_ClientCommand (edict_t *ent) { GX_EntCall (GXF_ClientCommand, ent); }

static void GX_ClientThink (edict_t *ent, usercmd_t *cmd)
{
	b32_val a[2];
	memcpy (G_PTR (b32g.scratch), cmd, sizeof(usercmd_t));
	a[0].p = B32_GuestEdict (ent);
	a[1].p = b32g.scratch;
	B32_Call (GXF_ClientThink, "v(pp)", a);
}

static void GX_RunFrame (void)
{
	B32_Call (GXF_RunFrame, "v()", NULL);
}

static void GX_ServerCommand (void)
{
	B32_Call (GXF_ServerCommand, "v()", NULL);
}

/*
==============================================================================

calls from the guest (game_import_t)

==============================================================================
*/

#define GI(name)	static void name (b32_process *p, void *user, const b32_val *args, b32_val *ret)

GI (GI_bprintf)
{
	char msg[2048];
	b32_format (p, msg, sizeof(msg), args[1].p, args[2].p);
	SV_BroadcastPrintf (args[0].i, "%s", msg);
}

GI (GI_dprintf)
{
	char msg[2048];
	b32_format (p, msg, sizeof(msg), args[0].p, args[1].p);
	Com_Printf ("%s", msg);
}

GI (GI_cprintf)
{
	char		msg[2048];
	edict_t		*ent = B32_ArgEdict (args[0].p);
	int			n;

	b32_format (p, msg, sizeof(msg), args[2].p, args[3].p);
	if (ent)
	{
		n = NUM_FOR_EDICT (ent);
		if (n < 1 || n > maxclients->value)
		{
			B32_strncpyz (b32g.error_msg, "cprintf to a non-client", sizeof(b32g.error_msg));
			b32g.error_pending = true;
			b32_cpu_stop (b32_process_cpu (p));
			return;
		}
		SV_ClientPrintf (svs.clients + (n - 1), args[1].i, "%s", msg);
	}
	else
		Com_Printf ("%s", msg);
}

GI (GI_centerprintf)
{
	char		msg[2048];
	edict_t		*ent = B32_ArgEdict (args[0].p);
	int			n;

	if (!ent)
		return;
	n = NUM_FOR_EDICT (ent);
	if (n < 1 || n > maxclients->value)
		return;
	b32_format (p, msg, sizeof(msg), args[1].p, args[2].p);
	MSG_WriteByte (&sv.multicast, svc_centerprint);
	MSG_WriteString (&sv.multicast, msg);
	PF_Unicast (ent, true);
}

GI (GI_error)
{
	b32_format (p, b32g.error_msg, sizeof(b32g.error_msg), args[0].p, args[1].p);
	b32g.error_pending = true;
	b32_cpu_stop (b32_process_cpu (p));
}

GI (GI_sound)
{
	edict_t *ent = B32_ArgEdict (args[0].p);
	if (!ent)
		return;
	SV_StartSound (NULL, ent, args[1].i, args[2].i, args[3].f, args[4].f, args[5].f);
}

GI (GI_positioned_sound)
{
	edict_t *ent = B32_ArgEdict (args[1].p);
	SV_StartSound (G_Vec (args[0].p), ent, args[2].i, args[3].i, args[4].f, args[5].f, args[6].f);
}

GI (GI_configstring)
{
	int index = args[0].i;
	if (index < 0 || index >= MAX_CONFIGSTRINGS)
	{
		Com_sprintf (b32g.error_msg, sizeof(b32g.error_msg), "configstring: bad index %i", index);
		b32g.error_pending = true;
		b32_cpu_stop (b32_process_cpu (p));
		return;
	}
	PF_Configstring (index, G_Str (args[1].p));
}

GI (GI_modelindex) { ret->i = SV_ModelIndex (G_Str (args[0].p)); }
GI (GI_soundindex) { ret->i = SV_SoundIndex (G_Str (args[0].p)); }
GI (GI_imageindex) { ret->i = SV_ImageIndex (G_Str (args[0].p)); }

GI (GI_setmodel)
{
	edict_t *ent = B32_ArgEdict (args[0].p);
	char *name = G_Str (args[1].p);

	if (!ent)
		return;
	if (!name)
	{
		B32_strncpyz (b32g.error_msg, "PF_setmodel: NULL", sizeof(b32g.error_msg));
		b32g.error_pending = true;
		b32_cpu_stop (b32_process_cpu (p));
		return;
	}
	PF_setmodel (ent, name);
	B32_Push ((int)(ent - b32g.hedicts));
}

static void B32_TraceToGuest (const trace_t *t, byte *g)
{
	uint32_t	v;
	int			si;

	memcpy (g, t, GT_PLANE);	// allsolid, startsolid, fraction, endpos
	memcpy (g + GT_PLANE, &t->plane, sizeof(cplane_t));
	memcpy (g + GT_CONTENTS, &t->contents, 4);

	v = 0;
	if (t->surface)
	{
		if (t->surface == &nullsurface.c)
			si = MAX_MAP_TEXINFO;
		else
			si = (int)((mapsurface_t *)t->surface - map_surfaces);
		if (si >= 0 && si <= MAX_MAP_TEXINFO)
			v = b32g.gsurfaces + si * sizeof(csurface_t);
	}
	memcpy (g + GT_SURFACE, &v, 4);
	v = B32_GuestEdict (t->ent);
	memcpy (g + GT_ENT, &v, 4);
}

static void B32_TraceFromGuest (const byte *g, trace_t *t)
{
	uint32_t	v;

	memset (t, 0, sizeof(*t));
	memcpy (t, g, GT_PLANE);
	memcpy (&t->plane, g + GT_PLANE, sizeof(cplane_t));
	memcpy (&t->contents, g + GT_CONTENTS, 4);
	memcpy (&v, g + GT_SURFACE, 4);
	t->surface = NULL;
	if (v >= b32g.gsurfaces && v <= b32g.gsurfaces + MAX_MAP_TEXINFO * sizeof(csurface_t))
	{
		int si = (v - b32g.gsurfaces) / sizeof(csurface_t);
		t->surface = si == MAX_MAP_TEXINFO ? &nullsurface.c : &map_surfaces[si].c;
	}
	else if (v)
		t->surface = &nullsurface.c;
	memcpy (&v, g + GT_ENT, 4);
	t->ent = B32_HostEdict (v);
}

GI (GI_trace)
{
	trace_t		t;
	edict_t		*pass = B32_ArgEdict (args[4].p);

	B32_SyncNumEdicts ();
	t = SV_Trace (G_Vec (args[0].p), G_Vec (args[1].p), G_Vec (args[2].p),
		G_Vec (args[3].p), pass, args[5].i);
	B32_TraceToGuest (&t, ret->h);
}

GI (GI_pointcontents)
{
	B32_SyncNumEdicts ();
	ret->i = SV_PointContents (G_Vec (args[0].p));
}

GI (GI_inPVS) { ret->i = PF_inPVS (G_Vec (args[0].p), G_Vec (args[1].p)); }
GI (GI_inPHS) { ret->i = PF_inPHS (G_Vec (args[0].p), G_Vec (args[1].p)); }
GI (GI_SetAreaPortalState) { CM_SetAreaPortalState (args[0].i, args[1].i); }
GI (GI_AreasConnected) { ret->i = CM_AreasConnected (args[0].i, args[1].i); }

GI (GI_linkentity)
{
	edict_t *ent = B32_ArgEdict (args[0].p);
	if (!ent)
		return;
	SV_LinkEdict (ent);
	B32_Push ((int)(ent - b32g.hedicts));
}

GI (GI_unlinkentity)
{
	edict_t *ent = B32_ArgEdict (args[0].p);
	if (!ent)
		return;
	SV_UnlinkEdict (ent);
	B32_Push ((int)(ent - b32g.hedicts));
}

GI (GI_BoxEdicts)
{
	edict_t		*list[MAX_EDICTS];
	int			i, n, max = args[3].i;
	uint32_t	glist = args[2].p;

	if (max > MAX_EDICTS)
		max = MAX_EDICTS;
	if (max < 0)
		max = 0;
	B32_SyncNumEdicts ();
	n = SV_AreaEdicts (G_Vec (args[0].p), G_Vec (args[1].p), list, max, args[4].i);
	for (i = 0; i < n; i++)
		G_SETU32 (glist + i * 4, B32_GuestEdict (list[i]));
	ret->i = n;
}

// Pmove's callbacks into the guest's own trace and pointcontents
static trace_t B32_PM_trace (vec3_t start, vec3_t mins, vec3_t maxs, vec3_t end)
{
	b32_val		a[4], r;
	uint32_t	g = b32g.scratch + 256;		// 4 vectors and a trace_t
	byte		gt[GT_SIZE];
	trace_t		t;
	b32_exit	e;

	memcpy (G_PTR (g), start, 12);
	memcpy (G_PTR (g + 12), mins, 12);
	memcpy (G_PTR (g + 24), maxs, 12);
	memcpy (G_PTR (g + 36), end, 12);
	a[0].p = g; a[1].p = g + 12; a[2].p = g + 24; a[3].p = g + 36;
	r.h = gt;
	b32g.depth++;
	e = b32_process_call_sig (b32g.proc, b32g.pm_trace, B32_CDECL, "{56}(pppp)", a, &r, NULL);
	b32g.depth--;
	if (e != B32_EXIT_NONE && !b32g.error_pending)
		B32_Fail ("Pmove trace", e);
	B32_TraceFromGuest (gt, &t);
	return t;
}

static int B32_PM_pointcontents (vec3_t point)
{
	b32_val		a[1], r;
	uint32_t	g = b32g.scratch + 256;
	b32_exit	e;

	memcpy (G_PTR (g), point, 12);
	a[0].p = g;
	r.u = 0;
	b32g.depth++;
	e = b32_process_call_sig (b32g.proc, b32g.pm_pointcontents, B32_CDECL, "i(p)", a, &r, NULL);
	b32g.depth--;
	if (e != B32_EXIT_NONE && !b32g.error_pending)
		B32_Fail ("Pmove pointcontents", e);
	return r.i;
}

GI (GI_Pmove)
{
	byte		*g = G_PTR (args[0].p);
	pmove_t		pm;
	int			i;
	uint32_t	v;
	uint32_t	save_trace = b32g.pm_trace, save_pc = b32g.pm_pointcontents;

	memset (&pm, 0, sizeof(pm));
	memcpy (&pm.s, g + GP_S, sizeof(pmove_state_t));
	memcpy (&pm.cmd, g + GP_CMD, sizeof(usercmd_t));
	memcpy (&pm.snapinitial, g + GP_SNAPINITIAL, 4);
	memcpy (&b32g.pm_trace, g + GP_TRACE, 4);
	memcpy (&b32g.pm_pointcontents, g + GP_POINTCONTENTS, 4);
	pm.trace = B32_PM_trace;
	pm.pointcontents = B32_PM_pointcontents;

	Pmove (&pm);

	b32g.pm_trace = save_trace;
	b32g.pm_pointcontents = save_pc;
	if (b32g.error_pending)
	{
		b32_cpu_stop (b32_process_cpu (p));
		return;
	}

	memcpy (g + GP_S, &pm.s, sizeof(pmove_state_t));
	memcpy (g + GP_NUMTOUCH, &pm.numtouch, 4);
	for (i = 0; i < MAXTOUCH; i++)
	{
		v = i < pm.numtouch ? B32_GuestEdict (pm.touchents[i]) : 0;
		memcpy (g + GP_TOUCHENTS + i * 4, &v, 4);
	}
	memcpy (g + GP_VIEWANGLES, pm.viewangles, 12);
	memcpy (g + GP_VIEWHEIGHT, &pm.viewheight, 4);
	memcpy (g + GP_MINS, pm.mins, 12);
	memcpy (g + GP_MAXS, pm.maxs, 12);
	v = B32_GuestEdict (pm.groundentity);
	memcpy (g + GP_GROUNDENTITY, &v, 4);
	memcpy (g + GP_WATERTYPE, &pm.watertype, 4);
	memcpy (g + GP_WATERLEVEL, &pm.waterlevel, 4);
}

GI (GI_multicast) { SV_Multicast (G_Vec (args[0].p), args[1].i); }

GI (GI_unicast)
{
	int n = B32_GuestIndex (args[0].p);
	if (n < 0)
		return;
	B32_SyncNumEdicts ();
	PF_Unicast (&b32g.hedicts[n], args[1].i);
}

GI (GI_WriteChar) { PF_WriteChar (args[0].i); }
GI (GI_WriteByte) { PF_WriteByte (args[0].i); }
GI (GI_WriteShort) { PF_WriteShort (args[0].i); }
GI (GI_WriteLong) { PF_WriteLong (args[0].i); }
GI (GI_WriteFloat) { PF_WriteFloat (args[0].f); }
GI (GI_WriteString) { PF_WriteString (G_Str (args[0].p)); }
GI (GI_WritePosition) { PF_WritePos (G_Vec (args[0].p)); }
GI (GI_WriteDir) { PF_WriteDir (G_Vec (args[0].p)); }
GI (GI_WriteAngle) { PF_WriteAngle (args[0].f); }

GI (GI_TagMalloc)
{
	uint32_t a = b32_process_calloc (p, args[0].i > 0 ? args[0].i : 1);
	if (!a)
	{
		Com_sprintf (b32g.error_msg, sizeof(b32g.error_msg), "TagMalloc: out of guest memory (%i bytes)", args[0].i);
		b32g.error_pending = true;
		b32_cpu_stop (b32_process_cpu (p));
		ret->p = 0;
		return;
	}
	if (b32g.numtags == b32g.maxtags)
	{
		gtag_t *n;
		b32g.maxtags = b32g.maxtags ? b32g.maxtags * 2 : 1024;
		n = malloc (b32g.maxtags * sizeof(*n));
		if (b32g.tags)
		{
			memcpy (n, b32g.tags, b32g.numtags * sizeof(*n));
			free (b32g.tags);
		}
		b32g.tags = n;
	}
	b32g.tags[b32g.numtags].addr = a;
	b32g.tags[b32g.numtags].tag = args[1].i;
	b32g.numtags++;
	ret->p = a;
}

GI (GI_TagFree)
{
	int i;
	for (i = b32g.numtags - 1; i >= 0; i--)
		if (b32g.tags[i].addr == args[0].p)
		{
			b32g.tags[i] = b32g.tags[--b32g.numtags];
			b32_process_free (p, args[0].p);
			return;
		}
}

GI (GI_FreeTags)
{
	int i;
	for (i = b32g.numtags - 1; i >= 0; i--)
		if (b32g.tags[i].tag == args[0].i)
		{
			b32_process_free (p, b32g.tags[i].addr);
			b32g.tags[i] = b32g.tags[--b32g.numtags];
		}
}

GI (GI_cvar) { ret->p = B32_CvarMirror (Cvar_Get (G_Str (args[0].p), G_Str (args[1].p), args[2].i)); }
GI (GI_cvar_set) { ret->p = B32_CvarMirror (Cvar_Set (G_Str (args[0].p), G_Str (args[1].p))); }
GI (GI_cvar_forceset) { ret->p = B32_CvarMirror (Cvar_ForceSet (G_Str (args[0].p), G_Str (args[1].p))); }

GI (GI_argc) { ret->i = Cmd_Argc (); }

GI (GI_argv)
{
	int n = args[0].i;
	if (n < 0 || n >= MAX_STRING_TOKENS)
		n = MAX_STRING_TOKENS - 1;		// an empty one
	if (!b32g.argvbuf[n])
		b32g.argvbuf[n] = G_Alloc (MAX_TOKEN_CHARS);
	B32_strncpyz (G_PTR (b32g.argvbuf[n]), Cmd_Argv (args[0].i), MAX_TOKEN_CHARS);
	ret->p = b32g.argvbuf[n];
}

GI (GI_args)
{
	if (!b32g.argsbuf)
		b32g.argsbuf = G_Alloc (MAX_STRING_CHARS);
	B32_strncpyz (G_PTR (b32g.argsbuf), Cmd_Args (), MAX_STRING_CHARS);
	ret->p = b32g.argsbuf;
}

GI (GI_AddCommandString) { Cbuf_AddText (G_Str (args[0].p)); }
GI (GI_DebugGraph) { SCR_DebugGraph (args[0].f, args[1].i); }

static const struct
{
	const char		*sig;
	b32_bridge_fn	fn;
} gi_table[] =
{
	{ "v(ip.)", GI_bprintf },
	{ "v(p.)", GI_dprintf },
	{ "v(pip.)", GI_cprintf },
	{ "v(pp.)", GI_centerprintf },
	{ "v(piifff)", GI_sound },
	{ "v(ppiifff)", GI_positioned_sound },
	{ "v(ip)", GI_configstring },
	{ "v(p.)", GI_error },
	{ "i(p)", GI_modelindex },
	{ "i(p)", GI_soundindex },
	{ "i(p)", GI_imageindex },
	{ "v(pp)", GI_setmodel },
	{ "{56}(pppppi)", GI_trace },
	{ "i(p)", GI_pointcontents },
	{ "i(pp)", GI_inPVS },
	{ "i(pp)", GI_inPHS },
	{ "v(ii)", GI_SetAreaPortalState },
	{ "i(ii)", GI_AreasConnected },
	{ "v(p)", GI_linkentity },
	{ "v(p)", GI_unlinkentity },
	{ "i(pppii)", GI_BoxEdicts },
	{ "v(p)", GI_Pmove },
	{ "v(pi)", GI_multicast },
	{ "v(pi)", GI_unicast },
	{ "v(i)", GI_WriteChar },
	{ "v(i)", GI_WriteByte },
	{ "v(i)", GI_WriteShort },
	{ "v(i)", GI_WriteLong },
	{ "v(f)", GI_WriteFloat },
	{ "v(p)", GI_WriteString },
	{ "v(p)", GI_WritePosition },
	{ "v(p)", GI_WriteDir },
	{ "v(f)", GI_WriteAngle },
	{ "p(ii)", GI_TagMalloc },
	{ "v(p)", GI_TagFree },
	{ "v(i)", GI_FreeTags },
	{ "p(ppi)", GI_cvar },
	{ "p(pp)", GI_cvar_set },
	{ "p(pp)", GI_cvar_forceset },
	{ "i()", GI_argc },
	{ "p(i)", GI_argv },
	{ "p()", GI_args },
	{ "v(p)", GI_AddCommandString },
	{ "v(fi)", GI_DebugGraph },
};

/*
==============================================================================

loading

==============================================================================
*/

// A native gamex86.dll shares the C runtime's rand() state with the engine
// (one msvcrt.dll, one thread), and the engine stirs it every server frame
// (SV_Frame).  Give the guest the host's rand() and srand() so a bridged
// game draws the same numbers; on 64-bit Windows the host's msvcrt rand()
// is the same generator, so runs can match a native one exactly.
static void B32_rand (b32_process *p, void *user, const b32_val *args, b32_val *ret)
{
	ret->i = rand ();
}

static void B32_srand (b32_process *p, void *user, const b32_val *args, b32_val *ret)
{
	srand (args[0].u);
}

static void B32_Log (void *user, b32_log_level level, const char *msg)
{
	if (level >= B32_LOG_WARN)
		Com_Printf ("bridge32: %s\n", msg);
	else
		Com_DPrintf ("bridge32: %s\n", msg);
}

static void B32_Output (void *user, int stream, const char *text, size_t len)
{
	Com_DPrintf ("%.*s", (int)len, text);
}

void SV_Bridge32_Unload (void)
{
	int i;

	if (!b32g.proc)
		return;
	b32_process_destroy (b32g.proc);
	for (i = 0; i < b32g.numcvars; i++)
	{
		if (b32g.cvars[i].string)
			Z_Free (b32g.cvars[i].string);
		if (b32g.cvars[i].latched)
			Z_Free (b32g.cvars[i].latched);
	}
	if (b32g.cvars)
		Z_Free (b32g.cvars);
	free (b32g.tags);
	free (b32g.hedicts);
	free (b32g.hclients);
	free (b32g.gclient_addr);
	memset (&b32g, 0, sizeof(b32g));
	sv_edict_touch = NULL;
}

qboolean SV_Bridge32_Active (void)
{
	return b32g.proc != NULL;
}

/*
=================
SV_Bridge32_GetGameAPI

Loads dir/gamex86.dll through bridge32. Returns the host game_export_t, or
NULL when there is no such DLL or it doesn't load.

The guest sees the install folder (basedir) as its current directory, as a
32-bit mod did under id's quake2.exe, and can read anything in it. It can
write only in the game's own folder (the mod's, or baseq2), and never a
program file there, so it can't replace the engine, a renderer or a game
library, or plant one for the engine to load natively.
=================
*/
game_export_t *SV_Bridge32_GetGameAPI (const char *dir)
{
	char				name[MAX_OSPATH];
	FILE				*f;
	byte				*data;
	long				len;
	b32_process_config	pcfg;
	b32_win32_config	wcfg;
	b32_status			st;
	uint32_t			getapi, gimport, gx;
	b32_val				a[1], r;
	b32_exit			e;
	int					i;
	static char			root[MAX_OSPATH], write_dir[MAX_OSPATH];

	SV_Bridge32_Unload ();

	Com_sprintf (name, sizeof(name), "%s/gamex86.dll", dir);
	f = fopen (name, "rb");
	if (!f)
		return NULL;

	fseek (f, 0, SEEK_END);
	len = ftell (f);
	fseek (f, 0, SEEK_SET);
	data = malloc (len);
	if (!data || fread (data, 1, len, f) != (size_t)len)
	{
		fclose (f);
		free (data);
		Com_Printf ("bridge32: couldn't read %s\n", name);
		return NULL;
	}
	fclose (f);

	memset (&pcfg, 0, sizeof(pcfg));
	pcfg.log = B32_Log;
	b32g.proc = b32_process_create (&pcfg);
	if (!b32g.proc)
	{
		free (data);
		Com_Printf ("bridge32: couldn't create the guest process\n");
		return NULL;
	}

	B32_strncpyz (root, Cvar_Get ("basedir", ".", CVAR_NOSET)->string, sizeof(root));
	memset (&wcfg, 0, sizeof(wcfg));
	wcfg.root = root;
	// the game's folder as the guest names it: FS_Gamedir is basedir/<game>
	B32_strncpyz (write_dir, B32_GuestPath (FS_Gamedir ()), sizeof(write_dir));
	wcfg.write_dir = write_dir;
	wcfg.protect_programs = 1;
	wcfg.command_line = "quake2.exe";
	wcfg.output = B32_Output;
	b32_process_add_win32 (b32g.proc, &wcfg);
	{
		static const char *crts[] = { "msvcrt.dll", "msvcrtd.dll", "msvcr70.dll", "msvcr71.dll", "crtdll.dll" };
		for (i = 0; i < (int)(sizeof(crts) / sizeof(crts[0])); i++)
		{
			b32_process_add_import_sig (b32g.proc, crts[i], "rand", B32_CDECL, "i()", B32_rand, NULL);
			b32_process_add_import_sig (b32g.proc, crts[i], "srand", B32_CDECL, "v(u)", B32_srand, NULL);
		}
	}

	st = b32_process_load (b32g.proc, "gamex86.dll", data, len, 0, &b32g.mod);
	free (data);
	if (st != B32_OK)
	{
		Com_Printf ("bridge32: couldn't load %s: %s\n", name, b32_process_last_error (b32g.proc));
		SV_Bridge32_Unload ();
		return NULL;
	}
	getapi = b32_module_export (b32g.mod, "GetGameAPI");
	if (!getapi)
	{
		Com_Printf ("bridge32: %s has no GetGameAPI\n", name);
		SV_Bridge32_Unload ();
		return NULL;
	}

	// guest game_import_t; guest memory is one block, so its first
	// allocation also tells where guest address 0 is on the host
	gimport = b32_process_calloc (b32g.proc, sizeof(gi_table) / sizeof(gi_table[0]) * 4);
	if (!gimport)
	{
		Com_Printf ("bridge32: out of guest memory\n");
		SV_Bridge32_Unload ();
		return NULL;
	}
	b32g.base = (byte *)b32_mem_host_ptr (b32_process_mem (b32g.proc), gimport, 4) - gimport;
	for (i = 0; i < (int)(sizeof(gi_table) / sizeof(gi_table[0])); i++)
	{
		uint32_t fn = b32_process_host_callback (b32g.proc, B32_CDECL, gi_table[i].sig, gi_table[i].fn, NULL);
		if (!fn)
			Com_Error (ERR_FATAL, "bridge32: couldn't make import %i", i);
		G_SETU32 (gimport + i * 4, fn);
	}

	b32g.scratch_size = 4096;
	b32g.scratch = G_Alloc (b32g.scratch_size);
	b32g.gsurfaces = G_Alloc ((MAX_MAP_TEXINFO + 1) * sizeof(csurface_t));

	a[0].p = gimport;
	r.u = 0;
	e = b32_process_call_sig (b32g.proc, getapi, B32_CDECL, "p(p)", a, &r, NULL);
	if (e != B32_EXIT_NONE || !r.p)
	{
		Com_Printf ("bridge32: GetGameAPI failed: %s\n", b32_process_last_error (b32g.proc));
		SV_Bridge32_Unload ();
		return NULL;
	}
	gx = r.p;
	b32g.gexport = gx;
	if (!b32_mem_host_ptr (b32_process_mem (b32g.proc), gx, GX_MAX_EDICTS + 4))
	{
		Com_Printf ("bridge32: GetGameAPI returned a bad pointer\n");
		SV_Bridge32_Unload ();
		return NULL;
	}
	for (i = 0; i < GXF_COUNT; i++)
		b32g.funcs[i] = G_U32 (gx + GX_FUNCS + i * 4);

	memset (&b32g.hexport, 0, sizeof(b32g.hexport));
	b32g.hexport.apiversion = (int)G_U32 (gx + GX_APIVERSION);
	b32g.hexport.Init = GX_Init;
	b32g.hexport.Shutdown = GX_Shutdown;
	b32g.hexport.SpawnEntities = GX_SpawnEntities;
	b32g.hexport.WriteGame = GX_WriteGame;
	b32g.hexport.ReadGame = GX_ReadGame;
	b32g.hexport.WriteLevel = GX_WriteLevel;
	b32g.hexport.ReadLevel = GX_ReadLevel;
	b32g.hexport.ClientConnect = GX_ClientConnect;
	b32g.hexport.ClientBegin = GX_ClientBegin;
	b32g.hexport.ClientUserinfoChanged = GX_ClientUserinfoChanged;
	b32g.hexport.ClientDisconnect = GX_ClientDisconnect;
	b32g.hexport.ClientCommand = GX_ClientCommand;
	b32g.hexport.ClientThink = GX_ClientThink;
	b32g.hexport.RunFrame = GX_RunFrame;
	b32g.hexport.ServerCommand = GX_ServerCommand;

	Com_Printf ("bridge32 %s: loaded %s (32-bit game)\n", b32_version (), name);
	return &b32g.hexport;
}

/*
=================
SV_Bridge32_InitGame

After ge->Init: the game has allocated its edicts, so size the mirror.
=================
*/
void SV_Bridge32_InitGame (void)
{
	uint32_t gx = b32g.gexport;

	b32g.gedicts = G_U32 (gx + GX_EDICTS);
	b32g.gsize = (int)G_U32 (gx + GX_EDICT_SIZE);
	b32g.max_edicts = (int)G_U32 (gx + GX_MAX_EDICTS);
	if (!b32g.gedicts || b32g.gsize < GE_PREFIX || b32g.max_edicts <= 0 || b32g.max_edicts > MAX_EDICTS)
		Com_Error (ERR_FATAL, "bridge32: the game's edicts look wrong (size %i, max %i)",
			b32g.gsize, b32g.max_edicts);
	if (!b32_mem_host_ptr (b32_process_mem (b32g.proc), b32g.gedicts, (size_t)b32g.gsize * b32g.max_edicts))
		Com_Error (ERR_FATAL, "bridge32: the game's edicts aren't mapped");

	b32g.hedicts = calloc (b32g.max_edicts, sizeof(edict_t));
	b32g.hclients = calloc (b32g.max_edicts, sizeof(struct gclient_s));
	b32g.gclient_addr = calloc (b32g.max_edicts, sizeof(uint32_t));
	if (!b32g.hedicts || !b32g.hclients || !b32g.gclient_addr)
		Com_Error (ERR_FATAL, "bridge32: out of memory");

	b32g.hexport.edicts = b32g.hedicts;
	b32g.hexport.edict_size = sizeof(edict_t);
	b32g.hexport.max_edicts = b32g.max_edicts;
	B32_PullAll ();
	sv_edict_touch = B32_Touch;
	if (b32g.error_pending)
	{
		b32g.error_pending = false;
		Com_Error (ERR_DROP, "Game Error: %s", b32g.error_msg);
	}
}

#endif // USE_BRIDGE32
