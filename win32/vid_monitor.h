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
*/
/*
** VID_MONITOR.H
**
** Small helpers shared by the client and both refresh DLLs for the
** modern display options:
**
**   vid_fullscreen 0 = windowed
**   vid_fullscreen 1 = exclusive fullscreen (original behaviour: mode change)
**   vid_fullscreen 2 = borderless windowed fullscreen (no mode change; the
**                      window covers the monitor that holds vid_xpos/vid_ypos)
*/
#ifndef __VID_MONITOR_H__
#define __VID_MONITOR_H__

#include <windows.h>

#define VIDFS_WINDOWED		0
#define VIDFS_EXCLUSIVE		1
#define VIDFS_BORDERLESS	2

static int VIDW_FullscreenMode( float value )
{
	int v = ( int ) value;

	if ( v <= 0 )
		return VIDFS_WINDOWED;
	if ( v >= 2 )
		return VIDFS_BORDERLESS;
	return VIDFS_EXCLUSIVE;
}

/*
** VIDW_GetMonitorRect
**
** Full rectangle (virtual-desktop coordinates) of the monitor containing the
** point x,y, or of the primary monitor if the point is off every monitor.
*/
static void VIDW_GetMonitorRect( int x, int y, RECT *out )
{
	POINT		pt;
	HMONITOR	mon;
	MONITORINFO	mi;

	pt.x = x;
	pt.y = y;
	mon = MonitorFromPoint( pt, MONITOR_DEFAULTTOPRIMARY );

	memset( &mi, 0, sizeof( mi ) );
	mi.cbSize = sizeof( mi );
	if ( mon && GetMonitorInfo( mon, &mi ) )
	{
		*out = mi.rcMonitor;
		return;
	}

	out->left   = 0;
	out->top    = 0;
	out->right  = GetSystemMetrics( SM_CXSCREEN );
	out->bottom = GetSystemMetrics( SM_CYSCREEN );
}

#endif
