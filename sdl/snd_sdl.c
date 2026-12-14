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
// DirectSound's did.  Sound output goes to the system default device.

#include "../client/client.h"
#include "../client/snd_loc.h"
#include "sdl_local.h"

static SDL_AudioStream	*snd_stream;
static int				snd_dmapos;		// play cursor, in bytes into dma.buffer
static int				snd_bufbytes;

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

	snd_stream = SDL_OpenAudioDeviceStream( SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, SNDDMA_Callback, NULL );
	if ( !snd_stream )
	{
		Com_Printf( "Couldn't open the sound device: %s\n", SDL_GetError() );
		free( dma.buffer );
		dma.buffer = NULL;
		SDL_QuitSubSystem( SDL_INIT_AUDIO );
		return false;
	}

	Com_Printf( "SDL audio: %s, %d Hz, %d channels, %d sample ring\n",
		SDL_GetCurrentAudioDriver(), dma.speed, dma.channels, dma.samples );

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
