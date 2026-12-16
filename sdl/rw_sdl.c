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
** RW_SDL.C
**
** SDL3 platform layer for the software refresh: window, palette and
** presentation.  The renderer draws 8-bit pixels into its own buffer.  At the
** end of a frame the buffer is expanded to 32-bit through a 256-entry table
** and handed to SDL as a streaming texture, which the GPU scales to the
** window with nearest-neighbour filtering (pixel-sharp, the same result the
** Win32 StretchBlt path gave).  sw_keepaspect 1 adds letterbox/pillarbox
** bars, 0 stretches.
**
** Cinematics are blended and bilinear-scaled on the CPU at the output
** resolution in true colour (cin_smooth/cin_blend), as on Win32.
**
** Must provide:
**   SWimp_Init, SWimp_SetMode, SWimp_SetPalette, SWimp_EndFrame,
**   SWimp_Shutdown, SWimp_AppActivate
*/
#include "../ref_soft/r_local.h"
#include "sdl_shared.h"

typedef struct
{
	SDL_Window		*window;
	SDL_Renderer	*renderer;
	SDL_Texture		*frame;			// vid.width x vid.height, XRGB8888
	SDL_Texture		*cintex;		// cinematic, at its on-screen size
	int				cinw, cinh;

	int				fsmode;
	unsigned char	*buffer;		// 8-bit frame the renderer draws into
	Uint32			pal32[256];		// palette as 0x00RRGGBB
} swsdlstate_t;

static swsdlstate_t	sws;

static struct
{
	qboolean	active;
	int			x, y, w, h;			// destination in vid coordinates
	int			cols, rows;
	byte		*data, *next;
	float		frac;
	const byte	*rgba;				// true-colour frame (R,G,B,A) instead of data
} cin_ov;

static cvar_t	*sw_keepaspect;
static cvar_t	*sw_vsync;		// the vid_vsync cvar

/*
** SWimp_ApplyVSync
**
** vid_vsync: 0 off, 1 on, 2 adaptive (tears only when a frame is late;
** falls back to on where the driver lacks it).
*/
static void SWimp_ApplyVSync( void )
{
	int v = ( int ) sw_vsync->value;

	sw_vsync->modified = false;
	if ( !sws.renderer )
		return;
	if ( v == 2 && SDL_SetRenderVSync( sws.renderer, SDL_RENDERER_VSYNC_ADAPTIVE ) )
		return;
	SDL_SetRenderVSync( sws.renderer, v ? 1 : 0 );
}

static qboolean SWimp_CinematicHook( int x, int y, int w, int h, int cols, int rows, byte *data, byte *next, float frac );
static qboolean SWimp_CinematicRGBAHook( int x, int y, int w, int h, int cols, int rows, const byte *rgba );

/*
** SWimp_Init
*/
int SWimp_Init( void *hInstance, void *wndProc )
{
	if ( !SDL_InitSubSystem( SDL_INIT_VIDEO ) )
	{
		ri.Con_Printf( PRINT_ALL, "SWimp_Init: SDL video init failed: %s\n", SDL_GetError() );
		return false;
	}

	sw_keepaspect = ri.Cvar_Get( "sw_keepaspect", "1", CVAR_ARCHIVE );
	sw_vsync = ri.Cvar_Get( "vid_vsync", "0", CVAR_ARCHIVE );	// 0 off, 1 on, 2 adaptive
	return true;
}

static void SWimp_DestroyWindow( void )
{
	if ( sws.cintex )
	{
		SDL_DestroyTexture( sws.cintex );
		sws.cintex = NULL;
		sws.cinw = sws.cinh = 0;
	}
	if ( sws.frame )
	{
		SDL_DestroyTexture( sws.frame );
		sws.frame = NULL;
	}
	if ( sws.renderer )
	{
		SDL_DestroyRenderer( sws.renderer );
		sws.renderer = NULL;
	}
	if ( sws.window )
	{
		SDL_DestroyWindow( sws.window );
		sws.window = NULL;
	}
	if ( sws.buffer )
	{
		free( sws.buffer );
		sws.buffer = NULL;
	}
	sw_cinematic_hook = NULL;
	sw_cinematic_rgba_hook = NULL;
	cin_ov.active = false;
}

/*
** SWimp_InitGraphics
*/
static qboolean SWimp_InitGraphics( int fsmode )
{
	cvar_t	*vid_xpos = ri.Cvar_Get( "vid_xpos", "3", CVAR_ARCHIVE );
	cvar_t	*vid_ypos = ri.Cvar_Get( "vid_ypos", "22", CVAR_ARCHIVE );
	int		pw, ph;

	SWimp_DestroyWindow();

	sws.fsmode = fsmode;
	sws.window = SDLW_CreateWindow( vid.width, vid.height, fsmode,
		( int ) vid_xpos->value, ( int ) vid_ypos->value, 0, &pw, &ph );
	if ( !sws.window )
	{
		ri.Con_Printf( PRINT_ALL, "...couldn't create window: %s\n", SDL_GetError() );
		return false;
	}

	sws.renderer = SDL_CreateRenderer( sws.window, NULL );
	if ( !sws.renderer )
	{
		ri.Con_Printf( PRINT_ALL, "...couldn't create SDL renderer: %s\n", SDL_GetError() );
		SWimp_DestroyWindow();
		return false;
	}
	SWimp_ApplyVSync();

	sws.frame = SDL_CreateTexture( sws.renderer, SDL_PIXELFORMAT_XRGB8888,
		SDL_TEXTUREACCESS_STREAMING, vid.width, vid.height );
	if ( !sws.frame )
	{
		ri.Con_Printf( PRINT_ALL, "...couldn't create frame texture: %s\n", SDL_GetError() );
		SWimp_DestroyWindow();
		return false;
	}
	// pixel-sharp scaling of the 8-bit frame, never blurred
	SDL_SetTextureScaleMode( sws.frame, SDL_SCALEMODE_NEAREST );

	// 16 bytes of slack so the unrolled conversion never cares about the tail
	sws.buffer = malloc( vid.width * vid.height + 16 );
	if ( !sws.buffer )
	{
		ri.Con_Printf( PRINT_ALL, "...out of memory for the frame buffer\n" );
		SWimp_DestroyWindow();
		return false;
	}
	memset( sws.buffer, 0, vid.width * vid.height + 16 );

	vid.buffer = sws.buffer;
	vid.rowbytes = vid.width;
	sw_tc_supported = 1;	// SWimp_EndFrame composes the 32-bit frame

	sw_cinematic_hook = SWimp_CinematicHook;
	sw_cinematic_rgba_hook = SWimp_CinematicRGBAHook;

	ri.Con_Printf( PRINT_ALL, "...window %dx%d pixels, renderer %s\n", pw, ph, SDL_GetRendererName( sws.renderer ) );

	// let the sound and input subsystems know about the new window
	ri.Vid_NewWindow( vid.width, vid.height );
	return true;
}

/*
** SWimp_SetMode
*/
rserr_t SWimp_SetMode( int *pwidth, int *pheight, int mode, qboolean fullscreen_ )
{
	rserr_t retval = rserr_ok;
	int fullscreen = VIDW_FullscreenMode( ( float ) fullscreen_ );

	ri.Con_Printf( PRINT_ALL, "setting mode %d:", mode );

	if ( !ri.Vid_GetModeInfo( pwidth, pheight, mode ) )
	{
		ri.Con_Printf( PRINT_ALL, " invalid mode\n" );
		return rserr_invalid_mode;
	}

	ri.Con_Printf( PRINT_ALL, " %d %d %s\n", *pwidth, *pheight, SDLW_ModeName( fullscreen ) );

	if ( *pwidth > MAXWIDTH || *pheight > MAXHEIGHT )
	{
		ri.Con_Printf( PRINT_ALL, "...too large for the software renderer (max %dx%d)\n", MAXWIDTH, MAXHEIGHT );
		return rserr_invalid_mode;
	}

	vid.width = *pwidth;
	vid.height = *pheight;

	if ( !SWimp_InitGraphics( fullscreen ) )
	{
		if ( fullscreen && SWimp_InitGraphics( VIDFS_WINDOWED ) )
		{
			// mode is legal but not as fullscreen
			fullscreen = VIDFS_WINDOWED;
			retval = rserr_invalid_fullscreen;
		}
		else
			return rserr_unknown;
	}

	sw_state.fullscreen = fullscreen;
	R_GammaCorrectAndSetPalette( ( const unsigned char * ) d_8to24table );

	return retval;
}

/*
** SWimp_SetPalette
**
** A NULL palette means to use the existing palette.  The palette is in
** a padded 4-byte RGBx format.  Index 0 is always black and 255 white,
** as id's DIB code forced.
*/
void SWimp_SetPalette( const unsigned char *palette )
{
	int i;

	if ( !palette )
		palette = ( const unsigned char * ) sw_state.currentpalette;

	for ( i = 0; i < 256; i++, palette += 4 )
		sws.pal32[i] = ( palette[0] << 16 ) | ( palette[1] << 8 ) | palette[2];
	sws.pal32[0]   = 0x000000;
	sws.pal32[255] = 0xffffff;
}

/*
** SWimp_Convert8to32
*/
static void SWimp_Convert8to32( const unsigned char *src, Uint32 *dst, int count )
{
	const Uint32 *pal = sws.pal32;
	int n = count >> 3;

	while ( n-- )
	{
		dst[0] = pal[src[0]];
		dst[1] = pal[src[1]];
		dst[2] = pal[src[2]];
		dst[3] = pal[src[3]];
		dst[4] = pal[src[4]];
		dst[5] = pal[src[5]];
		dst[6] = pal[src[6]];
		dst[7] = pal[src[7]];
		src += 8;
		dst += 8;
	}

	count &= 7;
	while ( count-- )
		*dst++ = pal[*src++];
}

/*
** Cinematic presentation
**
** Cinematics are 8-bit 320x240-ish videos at 14 fps.  Rather than upscale
** them in the 8-bit frame buffer (nearest neighbour, render resolution), the
** frame is blended with the next one at its own resolution in true colour
** and then bilinear-scaled straight to the window's resolution.
*/
static Uint32	*cin_src;			// blended source frame, 0x00RRGGBB
static int		cin_srcsize;
static int		*cin_xtab;			// per destination column: x0 | (fx << 24)
static int		cin_xtabsize;

static qboolean SWimp_CinematicHook( int x, int y, int w, int h, int cols, int rows, byte *data, byte *next, float frac )
{
	if ( !sws.renderer || !data || cols <= 0 || rows <= 0 || w <= 0 || h <= 0 )
		return false;

	cin_ov.active = true;
	cin_ov.x = x;
	cin_ov.y = y;
	cin_ov.w = w;
	cin_ov.h = h;
	cin_ov.cols = cols;
	cin_ov.rows = rows;
	cin_ov.data = data;
	cin_ov.next = next;
	cin_ov.frac = frac;
	cin_ov.rgba = NULL;
	return true;
}

// HD / AI-upscaled cinematics: a true-colour frame, bytes R,G,B,A
static qboolean SWimp_CinematicRGBAHook( int x, int y, int w, int h, int cols, int rows, const byte *rgba )
{
	if ( !sws.renderer || !rgba || cols <= 0 || rows <= 0 || w <= 0 || h <= 0 )
		return false;

	cin_ov.active = true;
	cin_ov.x = x;
	cin_ov.y = y;
	cin_ov.w = w;
	cin_ov.h = h;
	cin_ov.cols = cols;
	cin_ov.rows = rows;
	cin_ov.data = NULL;
	cin_ov.next = NULL;
	cin_ov.frac = 0;
	cin_ov.rgba = rgba;
	return true;
}

// blend two 0x00RRGGBB pixels, f in 0..256
#define LERP_RGB(a, b, f) \
	( ( ( ( ( (a) & 0xFF00FF ) * ( 256 - (f) ) + ( (b) & 0xFF00FF ) * (f) ) >> 8 ) & 0xFF00FF ) | \
	  ( ( ( ( (a) & 0x00FF00 ) * ( 256 - (f) ) + ( (b) & 0x00FF00 ) * (f) ) >> 8 ) & 0x00FF00 ) )

/*
** SWimp_DrawCinematic
**
** Draws the cinematic over the frame, in window pixels.  dest is where the
** whole vid.width x vid.height frame went on screen.  Returns false if it
** could not, so the 8-bit frame (which has the video too) stays.
*/
static qboolean SWimp_DrawCinematic( const SDL_FRect *dest, int cw, int ch )
{
	const Uint32 *pal = sws.pal32;
	int		cols = cin_ov.cols, rows = cin_ov.rows;
	int		n = cols * rows;
	int		i, dx, dy, dw, dh, ox, oy;
	int		f = ( int ) ( cin_ov.frac * 256.0f + 0.5f );
	int		ystep, yfix, pitch;
	Uint8	*pixels;
	SDL_FRect r;

	// destination rectangle of the video in window pixels
	ox = ( int ) dest->x + ( int ) ( ( cin_ov.x * dest->w ) / vid.width );
	oy = ( int ) dest->y + ( int ) ( ( cin_ov.y * dest->h ) / vid.height );
	dw = ( int ) ( ( cin_ov.w * dest->w ) / vid.width );
	dh = ( int ) ( ( cin_ov.h * dest->h ) / vid.height );
	if ( ox < 0 ) ox = 0;
	if ( oy < 0 ) oy = 0;
	if ( ox + dw > cw ) dw = cw - ox;
	if ( oy + dh > ch ) dh = ch - oy;
	if ( dw <= 0 || dh <= 0 )
		return false;

	if ( !sws.cintex || sws.cinw != dw || sws.cinh != dh )
	{
		if ( sws.cintex )
			SDL_DestroyTexture( sws.cintex );
		sws.cintex = SDL_CreateTexture( sws.renderer, SDL_PIXELFORMAT_XRGB8888,
			SDL_TEXTUREACCESS_STREAMING, dw, dh );
		if ( !sws.cintex )
		{
			sws.cinw = sws.cinh = 0;
			return false;
		}
		SDL_SetTextureScaleMode( sws.cintex, SDL_SCALEMODE_NEAREST );	// drawn 1:1
		sws.cinw = dw;
		sws.cinh = dh;
	}

	// 1. blend the two frames at source resolution (cheap: ~77k pixels)
	if ( n > cin_srcsize )
	{
		free( cin_src );
		cin_src = malloc( n * sizeof( *cin_src ) );
		cin_srcsize = cin_src ? n : 0;
		if ( !cin_src )
			return false;
	}
	if ( cin_ov.rgba )
	{
		const byte *p = cin_ov.rgba;

		for ( i = 0; i < n; i++, p += 4 )
			cin_src[i] = ( ( Uint32 ) p[0] << 16 ) | ( p[1] << 8 ) | p[2];
	}
	else if ( cin_ov.next && f > 0 )
	{
		for ( i = 0; i < n; i++ )
		{
			Uint32 a = pal[cin_ov.data[i]], b = pal[cin_ov.next[i]];
			cin_src[i] = LERP_RGB( a, b, f );
		}
	}
	else
	{
		for ( i = 0; i < n; i++ )
			cin_src[i] = pal[cin_ov.data[i]];
	}

	// 2. bilinear-scale into the texture
	if ( dw > cin_xtabsize )
	{
		free( cin_xtab );
		cin_xtab = malloc( dw * sizeof( *cin_xtab ) );
		cin_xtabsize = cin_xtab ? dw : 0;
		if ( !cin_xtab )
			return false;
	}
	for ( dx = 0; dx < dw; dx++ )
	{
		// sample at pixel centres, 16.16 fixed point
		int sx = ( int ) ( ( ( dx + 0.5 ) * cols / dw - 0.5 ) * 65536.0 );
		int x0, fx;

		if ( sx < 0 )
			sx = 0;
		x0 = sx >> 16;
		fx = ( sx >> 8 ) & 0xFF;
		if ( x0 >= cols - 1 )
		{
			x0 = cols - 1;
			fx = 0;
		}
		cin_xtab[dx] = x0 | ( fx << 24 );
	}

	if ( !SDL_LockTexture( sws.cintex, NULL, ( void ** ) &pixels, &pitch ) )
		return false;

	ystep = ( int ) ( ( double ) rows / dh * 65536.0 );
	yfix = ystep / 2 - 32768;

	for ( dy = 0; dy < dh; dy++, yfix += ystep )
	{
		int sy = yfix < 0 ? 0 : yfix;
		int y0 = sy >> 16, fy = ( sy >> 8 ) & 0xFF;
		const Uint32 *r0, *r1;
		Uint32 *out = ( Uint32 * ) ( pixels + dy * pitch );

		if ( y0 >= rows - 1 )
		{
			y0 = rows - 1;
			fy = 0;
		}
		r0 = cin_src + y0 * cols;
		r1 = ( y0 < rows - 1 ) ? r0 + cols : r0;

		for ( dx = 0; dx < dw; dx++ )
		{
			int t = cin_xtab[dx];
			int x0 = t & 0xFFFFFF;
			int fx = ( unsigned int ) t >> 24;
			int x1 = ( x0 < cols - 1 ) ? x0 + 1 : x0;
			Uint32 top = LERP_RGB( r0[x0], r0[x1], fx );
			Uint32 bot = LERP_RGB( r1[x0], r1[x1], fx );

			out[dx] = LERP_RGB( top, bot, fy );
		}
	}
	SDL_UnlockTexture( sws.cintex );

	r.x = ( float ) ox;
	r.y = ( float ) oy;
	r.w = ( float ) dw;
	r.h = ( float ) dh;
	SDL_RenderTexture( sws.renderer, sws.cintex, NULL, &r );
	return true;
}

/*
** Frame capture: the composed 0x00RRGGBB frame of the last EndFrame
*/
static cvar_t	*r_capture;
static unsigned	*cap_buf;
static int		cap_size;
static qboolean	cap_valid;

static qboolean SWimp_CaptureCompose( void )
{
	int		y, n = vid.width * vid.height;

	if ( cap_size != n )
	{
		free( cap_buf );
		cap_buf = malloc( n * sizeof( unsigned ) );
		cap_size = cap_buf ? n : 0;
	}
	if ( !cap_buf )
		return false;
	if ( !R_ComposeFrame32( cap_buf, vid.width, sws.pal32 ) )
	{
		for ( y = 0; y < vid.height; y++ )
			SWimp_Convert8to32( sws.buffer + y * vid.width, ( Uint32 * ) ( cap_buf + y * vid.width ), vid.width );
	}
	cap_valid = true;
	return true;
}

qboolean SWimp_ReadFrame( byte *rgb, int w, int h )
{
	int		i;

	if ( !cap_valid || w != vid.width || h != vid.height )
		return false;
	for ( i = 0; i < w * h; i++ )
	{
		unsigned c = cap_buf[i];
		*rgb++ = ( c >> 16 ) & 0xFF;
		*rgb++ = ( c >> 8 ) & 0xFF;
		*rgb++ = c & 0xFF;
	}
	return true;
}

/*
** SWimp_EndFrame
**
** Presents the frame: 8->32 expansion into the streaming texture, then a
** nearest-neighbour scale to the window, letter/pillar-boxed when
** sw_keepaspect is 1 (the default) or stretched to fill when it is 0.
*/
void SWimp_EndFrame( void )
{
	Uint8		*pixels;
	int			pitch, cw, ch, y;
	SDL_FRect	dest;

	if ( !sws.renderer || !sws.frame )
		return;

	if ( sw_vsync->modified )
		SWimp_ApplyVSync();

	if ( !r_capture )
		r_capture = ri.Cvar_Get( "r_capture", "0", 0 );
	cap_valid = false;

	if ( SDL_LockTexture( sws.frame, NULL, ( void ** ) &pixels, &pitch ) )
	{
		// frame capture (cl_capture.c): compose into memory we can read,
		// keep it, and copy it to the texture
		if ( r_capture->value && SWimp_CaptureCompose() )
		{
			for ( y = 0; y < vid.height; y++ )
				memcpy( pixels + y * pitch, cap_buf + y * vid.width, vid.width * 4 );
		}
		// true-colour frames (sw_texfilter 1), or the plain 8->32 expansion
		// across the render threads
		else if ( R_ComposeFrame32( ( unsigned * ) pixels, pitch / 4, sws.pal32 ) )
			;
		else if ( pitch == vid.width * 4 )
			SWimp_Convert8to32( sws.buffer, ( Uint32 * ) pixels, vid.width * vid.height );
		else
		{
			for ( y = 0; y < vid.height; y++ )
				SWimp_Convert8to32( sws.buffer + y * vid.width, ( Uint32 * ) ( pixels + y * pitch ), vid.width );
		}
		SDL_UnlockTexture( sws.frame );
	}

	if ( !SDL_GetCurrentRenderOutputSize( sws.renderer, &cw, &ch ) || cw <= 0 || ch <= 0 )
	{
		cin_ov.active = false;
		return;		// minimized
	}

	if ( sw_keepaspect->value )
	{
		// largest integer rectangle with the frame's aspect that fits
		int w, h;

		if ( cw * vid.height > ch * vid.width )
		{
			h = ch;
			w = ( ch * vid.width ) / vid.height;
		}
		else
		{
			w = cw;
			h = ( cw * vid.height ) / vid.width;
		}
		dest.x = ( float ) ( ( cw - w ) / 2 );
		dest.y = ( float ) ( ( ch - h ) / 2 );
		dest.w = ( float ) w;
		dest.h = ( float ) h;
	}
	else
	{
		dest.x = dest.y = 0;
		dest.w = ( float ) cw;
		dest.h = ( float ) ch;
	}

	// clear every frame: keeps the bars clean after alt-tab, overlays, or
	// a change of sw_keepaspect
	SDL_SetRenderDrawColor( sws.renderer, 0, 0, 0, 255 );
	SDL_RenderClear( sws.renderer );
	SDL_RenderTexture( sws.renderer, sws.frame, NULL, &dest );

	if ( cin_ov.active )
	{
		cin_ov.active = false;
		SWimp_DrawCinematic( &dest, cw, ch );
	}

	SDL_RenderPresent( sws.renderer );
}

/*
** SWimp_Shutdown
*/
void SWimp_Shutdown( void )
{
	ri.Con_Printf( PRINT_ALL, "Shutting down SW imp\n" );
	SWimp_DestroyWindow();

	free( cin_src );
	cin_src = NULL;
	cin_srcsize = 0;
	free( cin_xtab );
	cin_xtab = NULL;
	cin_xtabsize = 0;

	vid.buffer = NULL;
	vid.rowbytes = 0;
}

/*
** SWimp_AppActivate
**
** SDL minimizes an exclusive fullscreen window by itself when it loses
** focus; borderless and windowed stay on screen like any other window.
*/
void SWimp_AppActivate( qboolean active )
{
	if ( active && sws.window )
		SDL_RaiseWindow( sws.window );
}

//===============================================================================

/*
** Sys_MakeCodeWriteable / Sys_SetFPCW: only used by the 1997 asm paths,
** which this build does not compile (C_ONLY).
*/
void Sys_MakeCodeWriteable( unsigned long startaddr, unsigned long length )
{
}

void Sys_SetFPCW( void )
{
}
