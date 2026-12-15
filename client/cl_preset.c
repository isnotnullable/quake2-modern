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

PURE Q2 / MODERN PRESET

One master switch over every optional modern feature that changes how the
game looks or plays (see "Pure Q2 / Modern preset" in MODERN_CHANGES.md).

  Pure Q2  every such feature off: the original experience
  Modern   the recommended set on

The preset isn't stored: it is read back from the cvars, so changing any
one option afterwards shows the preset as "custom".  Display options that
only make the game run well on a modern PC (resolution, fullscreen, vsync,
frame rate, UI scale) are not part of it.

Gameplay extras live in a separate Modern game library in its own game
directory (MODERN_GAMEDIR).  When that is installed the preset also picks
the game code: id's untouched baseq2 for Pure, the Modern one for Modern.
The game cvar is latched, so it applies when a game is next started or
loaded.  A third-party mod in use is never switched away from.
=======================================================================
*/

#include "client.h"

typedef struct
{
	const char	*name;
	const char	*pure;		// value in Pure Q2
	const char	*modern;	// value in Modern; NULL = Modern leaves it alone
} presetvar_t;

static const presetvar_t preset_vars[] =
{
	{ "sw_texfilter",		"0",	"1" },	// software: true-colour, GL-like look
	{ "r_upscaled",			"0",	"1" },	// AI-upscaled world textures
	{ "r_upscaled_pics",	"0",	"1" },	// AI-upscaled menu, HUD and console art
	{ "cin_mode",			"0",	"1" },	// HD remaster cinematics (classic if missing)
	{ "r_reflect",			"0",	NULL },	// water reflections: off in Pure, a performance choice otherwise
	{ "cl_railcolor",		"0",	NULL },	// railgun trail colour: id's blue in Pure, your pick otherwise
	{ "cl_compass",			"0",	NULL },	// Modern game: objective compass, off unless chosen
	{ "cl_subtitles",		"0",	NULL },	// subtitles: Modern only, off unless chosen
	{ "m_smoothspin",		"0",	"1" },	// menu logo turns smoothly instead of id's 10 frames a second
	{ "cl_discord",			"0",	"1" },	// Discord: what you play on your profile; Join only if chosen
};

#define NUM_PRESET_VARS	( sizeof( preset_vars ) / sizeof( preset_vars[0] ) )

/*
** the game cvar as it will be once the latch applies
*/
static const char *Preset_GameDir( void )
{
	cvar_t *game = Cvar_Get( "game", "", CVAR_LATCH|CVAR_SERVERINFO );

	if ( game->latched_string )
		return game->latched_string;
	return game->string;
}

static qboolean Preset_IsBaseGame( const char *dir )
{
	return !dir[0] || !Q_stricmp( dir, BASEDIRNAME );
}

/*
=================
CL_ModernGameInstalled

True when the Modern game library is in its folder next to baseq2.
=================
*/
qboolean CL_ModernGameInstalled( void )
{
	static int		checked_at = -1000000;
	static qboolean	installed;
	char			name[MAX_OSPATH];
	FILE			*f;
	int				now = Sys_Milliseconds();

	// the menus ask every frame: look on disk at most once a second
	if ( now - checked_at < 1000 && now >= checked_at )
		return installed;
	checked_at = now;

	Com_sprintf( name, sizeof( name ), "%s/%s/%s",
		Cvar_VariableString( "basedir" ), MODERN_GAMEDIR, Sys_GameLibraryName() );
	f = fopen( name, "rb" );
	installed = f != NULL;
	if ( f )
		fclose( f );
	return installed;
}

/*
=================
CL_GameCode / CL_SetGameCode

PRESET_PURE: id's game code (baseq2), PRESET_MODERN: the Modern game code,
PRESET_CUSTOM: some other mod.
=================
*/
int CL_GameCode( void )
{
	const char *dir = Preset_GameDir();

	if ( Preset_IsBaseGame( dir ) )
		return PRESET_PURE;
	if ( !Q_stricmp( dir, MODERN_GAMEDIR ) )
		return PRESET_MODERN;
	return PRESET_CUSTOM;
}

void CL_SetGameCode( int which )
{
	int current = CL_GameCode();

	if ( current == PRESET_CUSTOM || current == which )
		return;		// a third-party mod stays loaded
	if ( which == PRESET_MODERN && !CL_ModernGameInstalled() )
		return;
	Cvar_Set( "game", which == PRESET_MODERN ? MODERN_GAMEDIR : "" );
}

/*
=================
CL_PresetCurrent

Which preset the current settings match: PRESET_PURE, PRESET_MODERN or
PRESET_CUSTOM.
=================
*/
int CL_PresetCurrent( void )
{
	qboolean	pure = true, modern = true;
	int			i, game;

	for ( i = 0; i < NUM_PRESET_VARS; i++ )
	{
		float v = Cvar_VariableValue( ( char * ) preset_vars[i].name );

		if ( v != atof( preset_vars[i].pure ) )
			pure = false;
		if ( preset_vars[i].modern && v != atof( preset_vars[i].modern ) )
			modern = false;
	}

	// the game code counts only where there is a choice
	if ( CL_ModernGameInstalled() )
	{
		game = CL_GameCode();
		if ( game == PRESET_MODERN )
			pure = false;
		else if ( game == PRESET_PURE )
			modern = false;
	}

	if ( pure )
		return PRESET_PURE;
	if ( modern )
		return PRESET_MODERN;
	return PRESET_CUSTOM;
}

/*
=================
CL_PresetApply

Sets every option in the preset.  Returns true when the renderer must
restart to take it (texture options are read when a renderer starts);
restart_now restarts it straight away.
=================
*/
qboolean CL_PresetApply( int which, qboolean restart_now )
{
	qboolean	restart = false;
	cvar_t		*vid_ref = Cvar_Get( "vid_ref", "soft", CVAR_ARCHIVE );
	int			i;

	if ( which != PRESET_PURE && which != PRESET_MODERN )
		return false;

	for ( i = 0; i < NUM_PRESET_VARS; i++ )
	{
		const char *value = which == PRESET_PURE ? preset_vars[i].pure : preset_vars[i].modern;
		cvar_t *var;

		if ( !value )
			continue;
		var = Cvar_Get( ( char * ) preset_vars[i].name, ( char * ) preset_vars[i].pure, CVAR_ARCHIVE );
		if ( var->value == atof( value ) )
			continue;
		Cvar_Set( ( char * ) preset_vars[i].name, ( char * ) value );
		if ( !strncmp( preset_vars[i].name, "r_upscaled", 10 ) )
			restart = true;
	}

	CL_SetGameCode( which );

	// the software renderer has no AI textures yet
	if ( !Q_stricmp( vid_ref->string, "soft" ) )
		restart = false;
	if ( restart && restart_now )
		vid_ref->modified = true;
	return restart;
}

const char *CL_PresetName( int which )
{
	switch ( which )
	{
	case PRESET_PURE:	return "pure";
	case PRESET_MODERN:	return "modern";
	default:			return "custom";
	}
}

static void CL_Preset_f( void )
{
	char *arg;

	if ( Cmd_Argc() != 2 )
	{
		Com_Printf( "usage: preset <pure|modern>\ncurrent settings: %s\n",
			CL_PresetName( CL_PresetCurrent() ) );
		return;
	}

	arg = Cmd_Argv( 1 );
	if ( !Q_stricmp( arg, "pure" ) )
		CL_PresetApply( PRESET_PURE, true );
	else if ( !Q_stricmp( arg, "modern" ) )
		CL_PresetApply( PRESET_MODERN, true );
	else
	{
		Com_Printf( "preset: pure or modern\n" );
		return;
	}
}

void CL_Preset_Init( void )
{
	Cmd_AddCommand( "preset", CL_Preset_f );
}
