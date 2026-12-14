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
** RW_DIB.C
**
** This handles DIB section management under Windows.
**
*/
#include "../ref_soft/r_local.h"
#include "rw_win.h"

#ifndef _WIN32
#  error You should not be trying to compile this file on this platform
#endif

static qboolean s_systemcolors_saved;

static HGDIOBJ previously_selected_GDI_obj;

static int s_syspalindices[] = 
{
  COLOR_ACTIVEBORDER,
  COLOR_ACTIVECAPTION,
  COLOR_APPWORKSPACE,
  COLOR_BACKGROUND,
  COLOR_BTNFACE,
  COLOR_BTNSHADOW,
  COLOR_BTNTEXT,
  COLOR_CAPTIONTEXT,
  COLOR_GRAYTEXT,
  COLOR_HIGHLIGHT,
  COLOR_HIGHLIGHTTEXT,
  COLOR_INACTIVEBORDER,

  COLOR_INACTIVECAPTION,
  COLOR_MENU,
  COLOR_MENUTEXT,
  COLOR_SCROLLBAR,
  COLOR_WINDOW,
  COLOR_WINDOWFRAME,
  COLOR_WINDOWTEXT
};

#define NUM_SYS_COLORS ( sizeof( s_syspalindices ) / sizeof( int ) )

static int s_oldsyscolors[NUM_SYS_COLORS];

typedef struct dibinfo
{
	BITMAPINFOHEADER	header;
	RGBQUAD				acolors[256];
} dibinfo_t;

typedef struct
{
	WORD palVersion;
	WORD palNumEntries;
	PALETTEENTRY palEntries[256];
} identitypalette_t;

static identitypalette_t s_ipal;

static void DIB_SaveSystemColors( void );
static void DIB_RestoreSystemColors( void );
static qboolean DIB_CinematicHook( int x, int y, int w, int h, int cols, int rows, byte *data, byte *next, float frac );
static qboolean DIB_CinematicRGBAHook( int x, int y, int w, int h, int cols, int rows, const byte *rgba );
static void DIB_FreePresent( void );

static struct
{
	qboolean	active;
	int			x, y, w, h;			// destination in vid coordinates
	int			cols, rows;
	byte		*data, *next;
	float		frac;
	const byte	*rgba;				// true-colour frame (R,G,B,A) instead of data
} cin_ov;

/*
** DIB_Init
**
** Builds our DIB section
*/
qboolean DIB_Init( unsigned char **ppbuffer, int *ppitch )
{
	dibinfo_t   dibheader;
	BITMAPINFO *pbmiDIB = ( BITMAPINFO * ) &dibheader;
	int i;

	memset( &dibheader, 0, sizeof( dibheader ) );

	/*
	** grab a DC
	*/
	if ( !sww_state.hDC )
	{
		if ( ( sww_state.hDC = GetDC( sww_state.hWnd ) ) == NULL )
			return false;
	}

	/*
	** figure out if we're running in an 8-bit display mode
	*/
 	if ( GetDeviceCaps( sww_state.hDC, RASTERCAPS ) & RC_PALETTE )
	{
		sww_state.palettized = true;

		// save system colors
		if ( !s_systemcolors_saved )
		{
			DIB_SaveSystemColors();
			s_systemcolors_saved = true;
		}
	}
	else
	{
		sww_state.palettized = false;
	}

	/*
	** fill in the BITMAPINFO struct
	**
	** On a paletted (8-bit) desktop we keep id's original 8-bit DIB with an
	** identity palette.  On every modern (16/24/32-bit) desktop we render
	** into our own 8-bit buffer and expand it to a 32-bit DIB ourselves with
	** a 256-entry lookup table.  That avoids GDI's per-blit colour-table
	** conversion, makes palette changes (damage/pickup flashes, gamma) free,
	** and lets us scale the frame to the window for borderless fullscreen.
	*/
	sww_state.dibbits = sww_state.palettized ? 8 : 32;

	pbmiDIB->bmiHeader.biSize          = sizeof(BITMAPINFOHEADER);
	pbmiDIB->bmiHeader.biWidth         = vid.width;
	pbmiDIB->bmiHeader.biPlanes        = 1;
	pbmiDIB->bmiHeader.biBitCount      = sww_state.dibbits;
	pbmiDIB->bmiHeader.biCompression   = BI_RGB;
	pbmiDIB->bmiHeader.biSizeImage     = 0;
	pbmiDIB->bmiHeader.biXPelsPerMeter = 0;
	pbmiDIB->bmiHeader.biYPelsPerMeter = 0;

	if ( sww_state.dibbits == 8 )
	{
		pbmiDIB->bmiHeader.biHeight        = vid.height;		// bottom up
		pbmiDIB->bmiHeader.biClrUsed       = 256;
		pbmiDIB->bmiHeader.biClrImportant  = 256;

		/*
		** fill in the palette
		*/
		for ( i = 0; i < 256; i++ )
		{
			dibheader.acolors[i].rgbRed   = ( d_8to24table[i] >> 0 )  & 0xff;
			dibheader.acolors[i].rgbGreen = ( d_8to24table[i] >> 8 )  & 0xff;
			dibheader.acolors[i].rgbBlue  = ( d_8to24table[i] >> 16 ) & 0xff;
		}
	}
	else
	{
		pbmiDIB->bmiHeader.biHeight        = -vid.height;		// top down
		pbmiDIB->bmiHeader.biClrUsed       = 0;
		pbmiDIB->bmiHeader.biClrImportant  = 0;

		DIB_SetPalette( ( const unsigned char * ) d_8to24table );
	}

	/*
	** create the DIB section
	*/
	sww_state.hDIBSection = CreateDIBSection( sww_state.hDC,
		                                     pbmiDIB,
											 DIB_RGB_COLORS,
											 &sww_state.pDIBBase,
											 NULL,
											 0 );

	if ( sww_state.hDIBSection == NULL )
	{
		ri.Con_Printf( PRINT_ALL, "DIB_Init() - CreateDIBSection failed\n" );
		goto fail;
	}

	if ( sww_state.dibbits == 32 )
	{
		// 8-bit render target, 16 bytes of slack so the unrolled
		// conversion loop never has to care about the tail
		sww_state.pRenderBuffer = malloc( vid.width * vid.height + 16 );
		if ( !sww_state.pRenderBuffer )
		{
			ri.Con_Printf( PRINT_ALL, "DIB_Init() - out of memory\n" );
			goto fail;
		}
		memset( sww_state.pRenderBuffer, 0, vid.width * vid.height + 16 );
		memset( sww_state.pDIBBase, 0, vid.width * vid.height * 4 );

		*ppbuffer	= sww_state.pRenderBuffer;
		*ppitch		= vid.width;

		sw_cinematic_hook = DIB_CinematicHook;
		sw_tc_supported = 1;		// we can compose true-colour frames
		sw_cinematic_rgba_hook = DIB_CinematicRGBAHook;
	}
	else
	{
		// bottom up; 8-bit DIB rows are padded to 4 bytes, which matters
		// for widths like 854 or 1366
		int pitch = ( vid.width + 3 ) & ~3;

		*ppbuffer	= sww_state.pDIBBase + ( vid.height - 1 ) * pitch;
		*ppitch		= -pitch;

		/*
		** clear the DIB memory buffer
		*/
		memset( sww_state.pDIBBase, 0xff, pitch * vid.height );
	}

	if ( ( sww_state.hdcDIBSection = CreateCompatibleDC( sww_state.hDC ) ) == NULL )
	{
		ri.Con_Printf( PRINT_ALL, "DIB_Init() - CreateCompatibleDC failed\n" );
		goto fail;
	}
	if ( ( previously_selected_GDI_obj = SelectObject( sww_state.hdcDIBSection, sww_state.hDIBSection ) ) == NULL )
	{
		ri.Con_Printf( PRINT_ALL, "DIB_Init() - SelectObject failed\n" );
		goto fail;
	}

	return true;

fail:
	DIB_Shutdown();
	return false;
	
}

/*
** DIB_SetPalette
**
** Sets the color table in our DIB section, and also sets the system palette
** into an identity mode if we're running in an 8-bit palettized display mode.
**
** The palette is expected to be 1024 bytes, in the format:
**
** R = offset 0
** G = offset 1
** B = offset 2
** A = offset 3
*/
void DIB_SetPalette( const unsigned char *_pal )
{
	const unsigned char *pal = _pal;
  	LOGPALETTE		*pLogPal = ( LOGPALETTE * ) &s_ipal;
	RGBQUAD			colors[256];
	int				i;
	int				ret;
	HDC				hDC = sww_state.hDC;

	/*
	** 32-bit path: just rebuild the lookup table, the next DIB_EndFrame
	** picks it up.  Same 0 = black / 255 = white convention as below.
	*/
	if ( sww_state.dibbits == 32 )
	{
		for ( i = 0; i < 256; i++, pal += 4 )
			sww_state.pal32[i] = ( pal[0] << 16 ) | ( pal[1] << 8 ) | pal[2];
		sww_state.pal32[0]   = 0x000000;
		sww_state.pal32[255] = 0xffffff;
		return;
	}

	/*
	** set the DIB color table
	*/
	if ( sww_state.hdcDIBSection )
	{
		for ( i = 0; i < 256; i++, pal += 4 )
		{
			colors[i].rgbRed   = pal[0];
			colors[i].rgbGreen = pal[1];
			colors[i].rgbBlue  = pal[2];
			colors[i].rgbReserved = 0;
		}

		colors[0].rgbRed = 0;
		colors[0].rgbGreen = 0;
		colors[0].rgbBlue = 0;

		colors[255].rgbRed = 0xff;
		colors[255].rgbGreen = 0xff;
		colors[255].rgbBlue = 0xff;

		if ( SetDIBColorTable( sww_state.hdcDIBSection, 0, 256, colors ) == 0 )
		{
			ri.Con_Printf( PRINT_ALL, "DIB_SetPalette() - SetDIBColorTable failed\n" );
		}
	}

	/*
	** for 8-bit color desktop modes we set up the palette for maximum
	** speed by going into an identity palette mode.
	*/
	if ( sww_state.palettized )
	{
		int i;
		HPALETTE hpalOld;

		if ( SetSystemPaletteUse( hDC, SYSPAL_NOSTATIC ) == SYSPAL_ERROR )
		{
			ri.Sys_Error( ERR_FATAL, "DIB_SetPalette() - SetSystemPaletteUse() failed\n" );
		}

		/*
		** destroy our old palette
		*/
		if ( sww_state.hPal )
		{
			DeleteObject( sww_state.hPal );
			sww_state.hPal = 0;
		}

		/*
		** take up all physical palette entries to flush out anything that's currently
		** in the palette
		*/
		pLogPal->palVersion		= 0x300;
		pLogPal->palNumEntries	= 256;

		for ( i = 0, pal = _pal; i < 256; i++, pal += 4 )
		{
			pLogPal->palPalEntry[i].peRed	= pal[0];
			pLogPal->palPalEntry[i].peGreen	= pal[1];
			pLogPal->palPalEntry[i].peBlue	= pal[2];
			pLogPal->palPalEntry[i].peFlags	= PC_RESERVED | PC_NOCOLLAPSE;
		}
		pLogPal->palPalEntry[0].peRed		= 0;
		pLogPal->palPalEntry[0].peGreen		= 0;
		pLogPal->palPalEntry[0].peBlue		= 0;
		pLogPal->palPalEntry[0].peFlags		= 0;
		pLogPal->palPalEntry[255].peRed		= 0xff;
		pLogPal->palPalEntry[255].peGreen	= 0xff;
		pLogPal->palPalEntry[255].peBlue	= 0xff;
		pLogPal->palPalEntry[255].peFlags	= 0;

		if ( ( sww_state.hPal = CreatePalette( pLogPal ) ) == NULL )
		{
			ri.Sys_Error( ERR_FATAL, "DIB_SetPalette() - CreatePalette failed(%x)\n", GetLastError() );
		}

		if ( ( hpalOld = SelectPalette( hDC, sww_state.hPal, FALSE ) ) == NULL )
		{
			ri.Sys_Error( ERR_FATAL, "DIB_SetPalette() - SelectPalette failed(%x)\n",GetLastError() );
		}

		if ( sww_state.hpalOld == NULL )
			sww_state.hpalOld = hpalOld;

		if ( ( ret = RealizePalette( hDC ) ) != pLogPal->palNumEntries ) 
		{
			ri.Sys_Error( ERR_FATAL, "DIB_SetPalette() - RealizePalette set %d entries\n", ret );
		}
	}
}

/*
** DIB_Shutdown
*/
void DIB_Shutdown( void )
{
	if ( sww_state.palettized && s_systemcolors_saved )
		DIB_RestoreSystemColors();

	if ( sww_state.hPal )
	{
		DeleteObject( sww_state.hPal );
		sww_state.hPal = 0;
	}

	if ( sww_state.hpalOld )
	{
		SelectPalette( sww_state.hDC, sww_state.hpalOld, FALSE );
		RealizePalette( sww_state.hDC );
		sww_state.hpalOld = NULL;
	}

	if ( sww_state.hdcDIBSection )
	{
		SelectObject( sww_state.hdcDIBSection, previously_selected_GDI_obj );
		DeleteDC( sww_state.hdcDIBSection );
		sww_state.hdcDIBSection = NULL;
	}

	if ( sww_state.hDIBSection )
	{
		DeleteObject( sww_state.hDIBSection );
		sww_state.hDIBSection = NULL;
		sww_state.pDIBBase = NULL;
	}

	if ( sww_state.pRenderBuffer )
	{
		free( sww_state.pRenderBuffer );
		sww_state.pRenderBuffer = NULL;
	}

	sw_cinematic_hook = NULL;
	sw_tc_supported = 0;
	sw_cinematic_rgba_hook = NULL;
	cin_ov.active = false;
	DIB_FreePresent();

	if ( sww_state.hDC )
	{
		ReleaseDC( sww_state.hWnd, sww_state.hDC );
		sww_state.hDC = 0;
	}
}


/*
** DIB_Convert8to32
**
** Expands the 8-bit frame into the 32-bit DIB through pal32.  Unrolled by
** eight; the source buffer has slack, the destination size is exact so the
** tail is handled separately.
*/
static void DIB_Convert8to32( const unsigned char *src, unsigned int *dst, int count )
{
	const unsigned int *pal = sww_state.pal32;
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

static unsigned int	*cin_src;			// blended source frame, 0x00RRGGBB
static int			cin_srcsize;
static int			*cin_xtab;			// per destination column: x0 | (fx << 24)
static int			cin_xtabsize;

static HDC			hdcPresent;
static HBITMAP		hbmPresent;
static HGDIOBJ		hbmPresentPrev;
static unsigned int	*pPresent;
static int			presentW, presentH;

static qboolean DIB_CinematicHook( int x, int y, int w, int h, int cols, int rows, byte *data, byte *next, float frac )
{
	if ( sww_state.dibbits != 32 || !data || cols <= 0 || rows <= 0 || w <= 0 || h <= 0 )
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

static qboolean DIB_CinematicRGBAHook( int x, int y, int w, int h, int cols, int rows, const byte *rgba )
{
	if ( sww_state.dibbits != 32 || !rgba || cols <= 0 || rows <= 0 || w <= 0 || h <= 0 )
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

static void DIB_FreePresent( void )
{
	if ( hdcPresent )
	{
		SelectObject( hdcPresent, hbmPresentPrev );
		DeleteDC( hdcPresent );
		hdcPresent = NULL;
	}
	if ( hbmPresent )
	{
		DeleteObject( hbmPresent );
		hbmPresent = NULL;
	}
	pPresent = NULL;
	presentW = presentH = 0;
}

static qboolean DIB_EnsurePresent( int w, int h )
{
	BITMAPINFO bmi;

	if ( pPresent && presentW == w && presentH == h )
		return true;

	DIB_FreePresent();

	memset( &bmi, 0, sizeof( bmi ) );
	bmi.bmiHeader.biSize = sizeof( BITMAPINFOHEADER );
	bmi.bmiHeader.biWidth = w;
	bmi.bmiHeader.biHeight = -h;
	bmi.bmiHeader.biPlanes = 1;
	bmi.bmiHeader.biBitCount = 32;
	bmi.bmiHeader.biCompression = BI_RGB;

	hbmPresent = CreateDIBSection( sww_state.hDC, &bmi, DIB_RGB_COLORS, ( void ** ) &pPresent, NULL, 0 );
	if ( !hbmPresent )
		return false;
	hdcPresent = CreateCompatibleDC( sww_state.hDC );
	if ( !hdcPresent )
	{
		DIB_FreePresent();
		return false;
	}
	hbmPresentPrev = SelectObject( hdcPresent, hbmPresent );
	presentW = w;
	presentH = h;
	return true;
}

// blend two 0x00RRGGBB pixels, f in 0..256
#define LERP_RGB(a, b, f) \
	( ( ( ( ( (a) & 0xFF00FF ) * ( 256 - (f) ) + ( (b) & 0xFF00FF ) * (f) ) >> 8 ) & 0xFF00FF ) | \
	  ( ( ( ( (a) & 0x00FF00 ) * ( 256 - (f) ) + ( (b) & 0x00FF00 ) * (f) ) >> 8 ) & 0x00FF00 ) )

/*
** DIB_PresentCinematic
**
** Draws the whole window for this frame: black bars plus the cinematic.
** Returns false if it could not, so the normal blit is used instead.
*/
static qboolean DIB_PresentCinematic( int cw, int ch, const RECT *dest )
{
	const unsigned int *pal = sww_state.pal32;
	int		cols = cin_ov.cols, rows = cin_ov.rows;
	int		n = cols * rows;
	int		i, dx, dy, dw, dh, ox, oy;
	int		f = ( int ) ( cin_ov.frac * 256.0f + 0.5f );
	int		ystep, yfix;

	if ( !DIB_EnsurePresent( cw, ch ) )
		return false;

	// destination rectangle of the video in window pixels
	ox = dest->left + ( cin_ov.x * ( dest->right - dest->left ) ) / vid.width;
	oy = dest->top  + ( cin_ov.y * ( dest->bottom - dest->top ) ) / vid.height;
	dw = ( cin_ov.w * ( dest->right - dest->left ) ) / vid.width;
	dh = ( cin_ov.h * ( dest->bottom - dest->top ) ) / vid.height;
	if ( ox < 0 ) ox = 0;
	if ( oy < 0 ) oy = 0;
	if ( ox + dw > cw ) dw = cw - ox;
	if ( oy + dh > ch ) dh = ch - oy;
	if ( dw <= 0 || dh <= 0 )
		return false;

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
			cin_src[i] = ( p[0] << 16 ) | ( p[1] << 8 ) | p[2];
	}
	else if ( cin_ov.next && f > 0 )
	{
		for ( i = 0; i < n; i++ )
		{
			unsigned int a = pal[cin_ov.data[i]], b = pal[cin_ov.next[i]];
			cin_src[i] = LERP_RGB( a, b, f );
		}
	}
	else
	{
		for ( i = 0; i < n; i++ )
			cin_src[i] = pal[cin_ov.data[i]];
	}

	// 2. clear, then bilinear-scale into the window-sized buffer
	GdiFlush();
	memset( pPresent, 0, cw * ch * 4 );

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

	ystep = ( int ) ( ( double ) rows / dh * 65536.0 );
	yfix = ystep / 2 - 32768;

	for ( dy = 0; dy < dh; dy++, yfix += ystep )
	{
		int sy = yfix < 0 ? 0 : yfix;
		int y0 = sy >> 16, fy = ( sy >> 8 ) & 0xFF;
		const unsigned int *r0, *r1;
		unsigned int *out = pPresent + ( oy + dy ) * cw + ox;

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
			unsigned int top = LERP_RGB( r0[x0], r0[x1], fx );
			unsigned int bot = LERP_RGB( r1[x0], r1[x1], fx );

			out[dx] = LERP_RGB( top, bot, fy );
		}
	}

	BitBlt( sww_state.hDC, 0, 0, cw, ch, hdcPresent, 0, 0, SRCCOPY );
	return true;
}

/*
** DIB_EndFrame
**
** Presents the frame.  If the window client area matches the render size a
** plain BitBlt is used.  Otherwise (borderless fullscreen, or the "desktop"
** window being bigger than the render resolution) the frame is stretched
** with nearest-neighbour filtering, letter/pillar-boxed when sw_keepaspect
** is 1 (the default) or stretched to fill when it is 0.
*/
void DIB_EndFrame( void )
{
	static cvar_t *sw_keepaspect;
	RECT	cr, dest;
	int		cw, ch;

	if ( !sww_state.hDC || !sww_state.hdcDIBSection )
		return;

	if ( !sw_keepaspect )
		sw_keepaspect = ri.Cvar_Get( "sw_keepaspect", "1", CVAR_ARCHIVE );

	if ( sww_state.dibbits == 32 )
	{
		GdiFlush();		// make sure GDI is done with the DIB before we write it
		if ( !R_ComposeFrame32( ( unsigned int * ) sww_state.pDIBBase, vid.width, sww_state.pal32 ) )
			DIB_Convert8to32( sww_state.pRenderBuffer, ( unsigned int * ) sww_state.pDIBBase, vid.width * vid.height );
	}

	GetClientRect( sww_state.hWnd, &cr );
	cw = cr.right - cr.left;
	ch = cr.bottom - cr.top;

	if ( cw <= 0 || ch <= 0 )
	{
		cin_ov.active = false;
		return;		// minimized
	}

	if ( cin_ov.active )
	{
		RECT	full;

		cin_ov.active = false;

		// same frame placement as below, so the video lines up with the bars
		if ( sw_keepaspect->value )
		{
			if ( cw * vid.height > ch * vid.width )
			{
				full.bottom = ch;
				full.right  = ( ch * vid.width ) / vid.height;
			}
			else
			{
				full.right  = cw;
				full.bottom = ( cw * vid.height ) / vid.width;
			}
			full.left    = ( cw - full.right ) / 2;
			full.top     = ( ch - full.bottom ) / 2;
			full.right  += full.left;
			full.bottom += full.top;
		}
		else
			full = cr;

		if ( DIB_PresentCinematic( cw, ch, &full ) )
			return;
	}

	if ( cw == vid.width && ch == vid.height )
	{
		BitBlt( sww_state.hDC, 0, 0, vid.width, vid.height,
				sww_state.hdcDIBSection, 0, 0, SRCCOPY );
		return;
	}

	if ( sw_keepaspect->value )
	{
		// largest rectangle with the frame's aspect that fits the window
		if ( cw * vid.height > ch * vid.width )
		{
			dest.bottom = ch;
			dest.right  = ( ch * vid.width ) / vid.height;
		}
		else
		{
			dest.right  = cw;
			dest.bottom = ( cw * vid.height ) / vid.width;
		}
		dest.left    = ( cw - dest.right ) / 2;
		dest.top     = ( ch - dest.bottom ) / 2;
		dest.right  += dest.left;
		dest.bottom += dest.top;
	}
	else
	{
		dest = cr;
	}

	// clear the bars every frame; they are cheap and this keeps them clean
	// after alt-tab, overlays, or a change of sw_keepaspect
	if ( dest.top > 0 )
		PatBlt( sww_state.hDC, 0, 0, cw, dest.top, BLACKNESS );
	if ( dest.bottom < ch )
		PatBlt( sww_state.hDC, 0, dest.bottom, cw, ch - dest.bottom, BLACKNESS );
	if ( dest.left > 0 )
		PatBlt( sww_state.hDC, 0, dest.top, dest.left, dest.bottom - dest.top, BLACKNESS );
	if ( dest.right < cw )
		PatBlt( sww_state.hDC, dest.right, dest.top, cw - dest.right, dest.bottom - dest.top, BLACKNESS );

	SetStretchBltMode( sww_state.hDC, COLORONCOLOR );
	StretchBlt( sww_state.hDC, dest.left, dest.top, dest.right - dest.left, dest.bottom - dest.top,
				sww_state.hdcDIBSection, 0, 0, vid.width, vid.height, SRCCOPY );
}

/*
** DIB_Save/RestoreSystemColors
*/
static void DIB_RestoreSystemColors( void )
{
    SetSystemPaletteUse( sww_state.hDC, SYSPAL_STATIC );
    SetSysColors( NUM_SYS_COLORS, s_syspalindices, s_oldsyscolors );
}

static void DIB_SaveSystemColors( void )
{
	int i;

	for ( i = 0; i < NUM_SYS_COLORS; i++ )
		s_oldsyscolors[i] = GetSysColor( s_syspalindices[i] );
}
