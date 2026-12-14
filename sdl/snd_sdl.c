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
// snd_sdl.c -- sound output through SDL3
//
// id's mixer paints into a "DMA" ring buffer ahead of a play cursor.  Here
// the ring buffer is ours, and SDL's audio callback copies out of it and
// advances the cursor, so the cursor never jitters or steps back the way
// DirectSound's did.
//
// s_device picks the output device by name ("" = the system default, which
// follows the system when the default changes).  s_devices lists them.  If
// the chosen device goes away, sound restarts on the default.

#include "../client/client.h"
#include "../client/snd_loc.h"
#include "sdl_local.h"

static SDL_AudioStream	*snd_stream;
static int				snd_dmapos;		// play cursor, in bytes into dma.buffer
static int				snd_bufbytes;

cvar_t					*s_device;

#define MAX_SND_DEVICES		32
#define SND_NAMELEN			64
static char				snd_devnames[MAX_SND_DEVICES][SND_NAMELEN];
static const char		*snd_devlist[MAX_SND_DEVICES + 2];

/*
** S_GetDeviceList
**
** Display list for the menu: entry 0 is "default", then the playback
** devices SDL reports, NULL terminated.  Returns the number of entries.
*/
int S_GetDeviceList( const char ***list )
{
	SDL_AudioDeviceID	*ids;
	int					i, count = 0, n = 0;

	snd_devlist[n++] = "default";

	if ( SDL_InitSubSystem( SDL_INIT_AUDIO ) )
	{
		ids = SDL_GetAudioPlaybackDevices( &count );
		for ( i = 0; ids && i < count && n <= MAX_SND_DEVICES; i++ )
		{
			const char *name = SDL_GetAudioDeviceName( ids[i] );

			if ( !name )
				continue;
			strncpy( snd_devnames[n - 1], name, SND_NAMELEN - 1 );
			snd_devnames[n - 1][SND_NAMELEN - 1] = 0;
			snd_devlist[n] = snd_devnames[n - 1];
			n++;
		}
		SDL_free( ids );
		SDL_QuitSubSystem( SDL_INIT_AUDIO );
	}

	snd_devlist[n] = NULL;
	*list = snd_devlist;
	return n;
}

static void S_Devices_f( void )
{
	const char	**list;
	int			i, n = S_GetDeviceList( &list );

	Com_Printf( "Sound output devices (set s_device to a name, \"\" = default):\n" );
	for ( i = 1; i < n; i++ )
		Com_Printf( "%s \"%s\"\n", !Q_stricmp( s_device->string, ( char * ) list[i] ) ? "*" : " ", list[i] );
	if ( n == 1 )
		Com_Printf( "  (none found)\n" );
}

/*
** SNDDMA_FindDevice
**
** The device named by s_device, or the default device.
*/
static SDL_AudioDeviceID SNDDMA_FindDevice( void )
{
	SDL_AudioDeviceID	*ids, found = SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
	int					i, count = 0;

	if ( !s_device->string[0] || !Q_stricmp( s_device->string, "default" ) )
		return found;

	ids = SDL_GetAudioPlaybackDevices( &count );
	for ( i = 0; ids && i < count; i++ )
	{
		const char *name = SDL_GetAudioDeviceName( ids[i] );

		if ( name && !Q_stricmp( ( char * ) name, s_device->string ) )
		{
			found = ids[i];
			break;
		}
	}
	SDL_free( ids );

	if ( found == SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK )
		Com_Printf( "Sound device \"%s\" not found, using the default\n", s_device->string );
	return found;
}

/*
** SNDDMA_DeviceRemoved
**
** Called by the event pump: if our device went away, restart on another.
*/
void SNDDMA_DeviceRemoved( SDL_AudioDeviceID which )
{
	if ( snd_stream && SDL_GetAudioStreamDevice( snd_stream ) == which )
	{
		Com_Printf( "Sound device removed, switching to the default\n" );
		Cbuf_AddText( "snd_restart\n" );
	}
}

/*
** SNDDMA_Callback
**
** Runs on SDL's audio thread: hand SDL the next additional_amount bytes of
** the ring buffer.
*/
static void SDLCALL SNDDMA_Callback( void *userdata, SDL_AudioStream *stream, int additional_amount, int total_amount )
{
	int pos, len, first;

	if ( additional_amount <= 0 || !dma.buffer )
		return;

	// whole sample frames only
	len = additional_amount;
	len -= len % ( dma.channels * ( dma.samplebits / 8 ) );

	while ( len > 0 )
	{
		int chunk = len > snd_bufbytes ? snd_bufbytes : len;

		pos = snd_dmapos;
		first = snd_bufbytes - pos;
		if ( first > chunk )
			first = chunk;

		SDL_PutAudioStreamData( stream, dma.buffer + pos, first );
		if ( chunk > first )
			SDL_PutAudioStreamData( stream, dma.buffer, chunk - first );

		snd_dmapos = ( pos + chunk ) % snd_bufbytes;
		len -= chunk;
	}
}

/*
==================
SNDDMA_Init

Try to find a sound device to mix for.
Returns false if nothing is found.
==================
*/
qboolean SNDDMA_Init( void )
{
	SDL_AudioSpec	spec;
	int				khz, samples;

	memset( ( void * ) &dma, 0, sizeof( dma ) );

	if ( !s_device )
	{
		s_device = Cvar_Get( "s_device", "", CVAR_ARCHIVE );
		Cmd_AddCommand( "s_devices", S_Devices_f );
	}

	if ( !SDL_InitSubSystem( SDL_INIT_AUDIO ) )
	{
		Com_Printf( "SDL audio init failed: %s\n", SDL_GetError() );
		return false;
	}

	khz = ( int ) s_khz->value;
	if ( khz >= 48 )
		dma.speed = 48000;
	else if ( khz >= 44 )
		dma.speed = 44100;
	else if ( khz >= 22 )
		dma.speed = 22050;
	else
		dma.speed = 11025;

	dma.channels = 2;
	dma.samplebits = 16;

	// ring buffer of about half a second (and at least id's 64 KB), a power
	// of two in mono samples as the mixer masks positions with samples-1
	samples = 32768;
	while ( samples < dma.speed * dma.channels / 2 )
		samples <<= 1;
	dma.samples = samples;
	dma.submission_chunk = 1;
	snd_bufbytes = dma.samples * ( dma.samplebits / 8 );
	snd_dmapos = 0;

	dma.buffer = calloc( 1, snd_bufbytes );
	if ( !dma.buffer )
	{
		Com_Printf( "SNDDMA_Init: out of memory\n" );
		return false;
	}

	memset( &spec, 0, sizeof( spec ) );
	spec.format = SDL_AUDIO_S16;
	spec.channels = dma.channels;
	spec.freq = dma.speed;

	snd_stream = SDL_OpenAudioDeviceStream( SNDDMA_FindDevice(), &spec, SNDDMA_Callback, NULL );
	if ( !snd_stream )
	{
		Com_Printf( "Couldn't open the sound device: %s\n", SDL_GetError() );
		free( dma.buffer );
		dma.buffer = NULL;
		SDL_QuitSubSystem( SDL_INIT_AUDIO );
		return false;
	}

	{
		const char *devname = SDL_GetAudioDeviceName( SDL_GetAudioStreamDevice( snd_stream ) );

		Com_Printf( "SDL audio: %s, %s, %d Hz, %d channels, %d sample ring\n",
			SDL_GetCurrentAudioDriver(), s_device->string[0] && devname ? devname : "default device",
			dma.speed, dma.channels, dma.samples );
	}

	// the play cursor starts again at 0
	S_ResetSoundtime();

	SDL_ResumeAudioStreamDevice( snd_stream );
	return true;
}

/*
==============
SNDDMA_GetDMAPos

return the current sample position (in mono samples read)
inside the recirculating dma buffer, so the mixing code will know
how many sample are required to fill it up.
===============
*/
int SNDDMA_GetDMAPos( void )
{
	if ( !snd_stream )
		return 0;
	return ( snd_dmapos / ( dma.samplebits / 8 ) ) & ( dma.samples - 1 );
}

/*
==============
SNDDMA_BeginPainting

Keeps the audio thread out of the buffer while the mixer writes to it.
===============
*/
void SNDDMA_BeginPainting( void )
{
	if ( snd_stream )
		SDL_LockAudioStream( snd_stream );
}

/*
==============
SNDDMA_Submit
===============
*/
void SNDDMA_Submit( void )
{
	if ( snd_stream )
		SDL_UnlockAudioStream( snd_stream );
}

/*
==============
SNDDMA_Shutdown
===============
*/
void SNDDMA_Shutdown( void )
{
	if ( snd_stream )
	{
		SDL_DestroyAudioStream( snd_stream );
		snd_stream = NULL;
		SDL_QuitSubSystem( SDL_INIT_AUDIO );
	}
	if ( dma.buffer )
	{
		free( dma.buffer );
		dma.buffer = NULL;
	}
}

int S_DebugActive( void )
{
	return snd_stream != NULL;
}

/*
===========
S_Activate

Called when the main window gains or loses focus.  Like the DirectSound
original, the game goes quiet while it is in the background.
===========
*/
void S_Activate( qboolean active )
{
	if ( !snd_stream )
		return;

	if ( active )
		SDL_ResumeAudioStreamDevice( snd_stream );
	else
		SDL_PauseAudioStreamDevice( snd_stream );
}
