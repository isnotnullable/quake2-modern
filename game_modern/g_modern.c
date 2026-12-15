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
=======================================================================

MODERN GAME

The Modern game library is id's 3.21 game code (game/) built a second
time with Q2_MODERN defined, plus this file.  It goes in its own game
folder (modern/, loaded through the game cvar like a mod), so the Pure
game in baseq2/ stays id's code exactly.  game/ only calls in here from
a few lines inside #ifdef Q2_MODERN, and with every extra off the Modern
game plays like Pure.

Extras:

  Objective compass (cl_compass in the player's userinfo, off by default)
    Single player and co-op only, never in deathmatch.  Quake 2's
    objectives are help-computer text with no position, so the compass
    points at the nearest exit that leads to a level this game hasn't
    visited yet, as a line of text at the top of the HUD.
=======================================================================
*/

#include "../game/g_local.h"

static void Q_strncpyz( char *dest, const char *src, int size )
{
	strncpy( dest, src, size - 1 );
	dest[size - 1] = 0;
}

#define STAT_COMPASS		18		// index of the compass configstring, 0 = none

// the compass's text lines, at the top of the general configstrings
// (id's games don't use them; CTF uses the bottom ones)
enum
{
	COMPASS_HERE,
	COMPASS_AHEAD,
	COMPASS_AHEAD_LEFT,
	COMPASS_LEFT,
	COMPASS_BEHIND_LEFT,
	COMPASS_BEHIND,
	COMPASS_BEHIND_RIGHT,
	COMPASS_RIGHT,
	COMPASS_AHEAD_RIGHT,
	NUM_COMPASS
};
#define CS_COMPASS			( CS_GENERAL + MAX_GENERAL - NUM_COMPASS )

static const char *compass_text[NUM_COMPASS] =
{
	"exit: here",
	"exit: ahead",
	"exit: ahead, left",
	"exit: left",
	"exit: behind, left",
	"exit: behind",
	"exit: behind, right",
	"exit: right",
	"exit: ahead, right",
};

// id's single player status bar with the compass line added at the top
static char modern_statusbar[1400];

/*
=================
Modern_InitGame

From InitGame.
=================
*/
void Modern_InitGame( void )
{
	gi.dprintf( "Modern game: extras on top of id's 3.21 game code\n" );
	gi.cvar( "modern", "1", CVAR_SERVERINFO | CVAR_NOSET );
}

/*
=================
Modern_SpawnEntities

From SpawnEntities, after id's status bar is set.
=================
*/
void Modern_SpawnEntities( void )
{
	extern char *single_statusbar;
	int i;

	for ( i = 0; i < NUM_COMPASS; i++ )
		gi.configstring( CS_COMPASS + i, ( char * ) compass_text[i] );

	if ( !deathmatch->value )
	{
		Com_sprintf( modern_statusbar, sizeof( modern_statusbar ),
			"%s"
			"if %d "
			"	yt 8 "
			"	xv 88 "
			"	stat_string %d "
			"endif ",
			single_statusbar, STAT_COMPASS, STAT_COMPASS );
		gi.configstring( CS_STATUSBAR, modern_statusbar );
	}
}

/*
=======================================================================

OBJECTIVE COMPASS

=======================================================================
*/

#define MAX_EXITS		32

typedef struct
{
	vec3_t	origin;
	char	map[MAX_QPATH];		// the level it leads to, without '*' or '$spawn'
} modern_exit_t;

static modern_exit_t	exits[MAX_EXITS];
static int				num_exits;
static char				exits_map[MAX_QPATH];	// the level the list was made for
static int				exits_frame = -1;

// "*base2$start" -> "base2"
static void Exit_MapName( const char *in, char *out, int size )
{
	char *dollar;

	if ( *in == '*' )
		in++;
	Q_strncpyz( out, in, size );
	dollar = strchr( out, '$' );
	if ( dollar )
		*dollar = 0;
}

static qboolean Modern_Visited( const char *map )
{
	int i;

	if ( !Q_stricmp( map, level.mapname ) )
		return true;
	for ( i = 0; i < game.modern_numvisited; i++ )
		if ( !Q_stricmp( map, game.modern_visited[i] ) )
			return true;
	return false;
}

static void Modern_MarkVisited( void )
{
	int i;

	if ( !level.mapname[0] )
		return;
	for ( i = 0; i < game.modern_numvisited; i++ )
		if ( !Q_stricmp( game.modern_visited[i], level.mapname ) )
			return;
	if ( game.modern_numvisited < MODERN_MAX_VISITED )
		Q_strncpyz( game.modern_visited[game.modern_numvisited++], level.mapname, MAX_QPATH );
}

/*
** every target_changelevel with the triggers that fire it; a changelevel
** fired some other way (a button, a relay) is placed by its own origin,
** which mappers put at the exit
*/
static void Modern_FindExits( void )
{
	edict_t	*cl, *t;
	int		i, found;

	num_exits = 0;
	for ( i = 1; i < globals.num_edicts; i++ )
	{
		cl = &g_edicts[i];
		if ( !cl->inuse || !cl->classname || strcmp( cl->classname, "target_changelevel" ) || !cl->map )
			continue;

		found = 0;
		if ( cl->targetname )
		{
			t = NULL;
			while ( ( t = G_Find( t, FOFS( target ), cl->targetname ) ) != NULL && num_exits < MAX_EXITS )
			{
				if ( !t->classname || strncmp( t->classname, "trigger_", 8 ) )
					continue;
				VectorAdd( t->absmin, t->absmax, exits[num_exits].origin );
				VectorScale( exits[num_exits].origin, 0.5, exits[num_exits].origin );
				Exit_MapName( cl->map, exits[num_exits].map, MAX_QPATH );
				num_exits++;
				found++;
			}
		}
		if ( !found && num_exits < MAX_EXITS && !VectorCompare( cl->s.origin, vec3_origin ) )
		{
			VectorCopy( cl->s.origin, exits[num_exits].origin );
			Exit_MapName( cl->map, exits[num_exits].map, MAX_QPATH );
			num_exits++;
		}
	}

	Q_strncpyz( exits_map, level.mapname, sizeof( exits_map ) );
}

static int Modern_Compass( edict_t *ent )
{
	vec3_t	delta;
	float	best = 0, dist, yaw;
	int		i, besti = -1, sector;

	if ( deathmatch->value || !ent->client )
		return 0;
	if ( !atoi( Info_ValueForKey( ent->client->pers.userinfo, "cl_compass" ) ) )
		return 0;

	// a new level or a loaded save: look again (levels are kept in memory
	// across a unit, but a save restores entities without SpawnEntities)
	if ( Q_stricmp( exits_map, level.mapname ) || level.framenum < exits_frame )
	{
		Modern_MarkVisited();
		Modern_FindExits();
	}
	exits_frame = level.framenum;

	for ( i = 0; i < num_exits; i++ )
	{
		if ( Modern_Visited( exits[i].map ) )
			continue;
		VectorSubtract( exits[i].origin, ent->s.origin, delta );
		dist = VectorLength( delta );
		if ( besti < 0 || dist < best )
		{
			best = dist;
			besti = i;
		}
	}
	if ( besti < 0 )
		return 0;

	if ( best < 96 )
		return CS_COMPASS + COMPASS_HERE;

	VectorSubtract( exits[besti].origin, ent->s.origin, delta );
	yaw = anglemod( vectoyaw( delta ) - ent->client->v_angle[YAW] );	// 0..360, counter-clockwise
	sector = ( int ) ( ( yaw + 22.5f ) / 45.0f ) & 7;
	return CS_COMPASS + COMPASS_AHEAD + sector;
}

/*
=================
Modern_SetStats

From G_SetStats, every frame for every player.
=================
*/
void Modern_SetStats( edict_t *ent )
{
	ent->client->ps.stats[STAT_COMPASS] = Modern_Compass( ent );
}
