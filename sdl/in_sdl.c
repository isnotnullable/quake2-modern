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
// in_sdl.c -- SDL3 event pump, keyboard and mouse
//
// Keys are mapped by physical position (scancode), like id's Win32 table,
// so the console key is the one under Esc on every layout.  The mouse uses
// SDL's relative mode, which reads raw device motion with no pointer
// acceleration.  Controllers come in a later step; the joystick cvars and
// menu option are kept so configs stay valid.

#include "../client/client.h"
#include "sdl_shared.h"
#include "sdl_local.h"

extern refexport_t	re;
extern qboolean		reflib_active;

cvar_t	*in_mouse;
cvar_t	*in_joystick;
cvar_t	*m_filter;

qboolean	in_appactive;
qboolean	mlooking;

static qboolean	mouseinitialized;
static qboolean	mouseactive;		// relative mode is on
static float	mouse_accum_x, mouse_accum_y;
static int		old_mouse_x, old_mouse_y;
static float	wheel_accum;

void IN_MLookDown (void) { mlooking = true; }
void IN_MLookUp (void)
{
	mlooking = false;
	if (!freelook->value && lookspring->value)
		IN_CenterView ();
}

/*
============================================================

  KEYBOARD

============================================================
*/

static int IN_MapScancode( SDL_Scancode sc )
{
	if ( sc >= SDL_SCANCODE_A && sc <= SDL_SCANCODE_Z )
		return 'a' + ( sc - SDL_SCANCODE_A );
	if ( sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_9 )
		return '1' + ( sc - SDL_SCANCODE_1 );
	if ( sc >= SDL_SCANCODE_F1 && sc <= SDL_SCANCODE_F12 )
		return K_F1 + ( sc - SDL_SCANCODE_F1 );

	switch ( sc )
	{
	case SDL_SCANCODE_0:			return '0';
	case SDL_SCANCODE_RETURN:		return K_ENTER;
	case SDL_SCANCODE_ESCAPE:		return K_ESCAPE;
	case SDL_SCANCODE_BACKSPACE:	return K_BACKSPACE;
	case SDL_SCANCODE_TAB:			return K_TAB;
	case SDL_SCANCODE_SPACE:		return K_SPACE;
	case SDL_SCANCODE_MINUS:		return '-';
	case SDL_SCANCODE_EQUALS:		return '=';
	case SDL_SCANCODE_LEFTBRACKET:	return '[';
	case SDL_SCANCODE_RIGHTBRACKET:	return ']';
	case SDL_SCANCODE_BACKSLASH:	return '\\';
	case SDL_SCANCODE_NONUSBACKSLASH: return '\\';
	case SDL_SCANCODE_SEMICOLON:	return ';';
	case SDL_SCANCODE_APOSTROPHE:	return '\'';
	case SDL_SCANCODE_GRAVE:		return '`';
	case SDL_SCANCODE_COMMA:		return ',';
	case SDL_SCANCODE_PERIOD:		return '.';
	case SDL_SCANCODE_SLASH:		return '/';

	case SDL_SCANCODE_PAUSE:		return K_PAUSE;
	case SDL_SCANCODE_INSERT:		return K_INS;
	case SDL_SCANCODE_HOME:			return K_HOME;
	case SDL_SCANCODE_PAGEUP:		return K_PGUP;
	case SDL_SCANCODE_DELETE:		return K_DEL;
	case SDL_SCANCODE_END:			return K_END;
	case SDL_SCANCODE_PAGEDOWN:		return K_PGDN;
	case SDL_SCANCODE_RIGHT:		return K_RIGHTARROW;
	case SDL_SCANCODE_LEFT:			return K_LEFTARROW;
	case SDL_SCANCODE_DOWN:			return K_DOWNARROW;
	case SDL_SCANCODE_UP:			return K_UPARROW;

	case SDL_SCANCODE_KP_DIVIDE:	return K_KP_SLASH;
	case SDL_SCANCODE_KP_MULTIPLY:	return '*';
	case SDL_SCANCODE_KP_MINUS:		return K_KP_MINUS;
	case SDL_SCANCODE_KP_PLUS:		return K_KP_PLUS;
	case SDL_SCANCODE_KP_ENTER:		return K_KP_ENTER;
	case SDL_SCANCODE_KP_1:			return K_KP_END;
	case SDL_SCANCODE_KP_2:			return K_KP_DOWNARROW;
	case SDL_SCANCODE_KP_3:			return K_KP_PGDN;
	case SDL_SCANCODE_KP_4:			return K_KP_LEFTARROW;
	case SDL_SCANCODE_KP_5:			return K_KP_5;
	case SDL_SCANCODE_KP_6:			return K_KP_RIGHTARROW;
	case SDL_SCANCODE_KP_7:			return K_KP_HOME;
	case SDL_SCANCODE_KP_8:			return K_KP_UPARROW;
	case SDL_SCANCODE_KP_9:			return K_KP_PGUP;
	case SDL_SCANCODE_KP_0:			return K_KP_INS;
	case SDL_SCANCODE_KP_PERIOD:	return K_KP_DEL;

	case SDL_SCANCODE_LCTRL:
	case SDL_SCANCODE_RCTRL:		return K_CTRL;
	case SDL_SCANCODE_LSHIFT:
	case SDL_SCANCODE_RSHIFT:		return K_SHIFT;
	case SDL_SCANCODE_LALT:
	case SDL_SCANCODE_RALT:			return K_ALT;

	default:
		return 0;
	}
}

/*
============================================================

  FOCUS

============================================================
*/

static void AppActivate( qboolean fActive, qboolean minimize )
{
	Minimized = minimize;

	Key_ClearStates();

	// we don't want to act like we're active if we're minimized
	ActiveApp = ( fActive && !Minimized );

	IN_Activate( ActiveApp );
	CDAudio_Activate( ActiveApp );
	S_Activate( ActiveApp );

	if ( reflib_active && re.AppActivate )
		re.AppActivate( ActiveApp );
}

/*
============================================================

  EVENTS

============================================================
*/

static void IN_MouseButton( Uint8 button, qboolean down )
{
	int key;

	switch ( button )
	{
	case SDL_BUTTON_LEFT:	key = K_MOUSE1; break;
	case SDL_BUTTON_RIGHT:	key = K_MOUSE2; break;
	case SDL_BUTTON_MIDDLE:	key = K_MOUSE3; break;
	case SDL_BUTTON_X1:		key = K_MOUSE4; break;
	case SDL_BUTTON_X2:		key = K_MOUSE5; break;
	default:
		return;
	}
	if ( mouseinitialized )
		Key_Event( key, down, sys_msg_time );
}

/*
** IN_PumpEvents
**
** Reads every pending SDL event.  Called from Sys_SendKeyEvents.
*/
void IN_PumpEvents( void )
{
	SDL_Event	ev;
	int			key;

	sys_msg_time = Sys_Milliseconds();

	while ( SDL_PollEvent( &ev ) )
	{
		switch ( ev.type )
		{
		case SDL_EVENT_QUIT:
			Com_Quit();
			break;

		case SDL_EVENT_KEY_DOWN:
			// Alt+Enter toggles windowed / fullscreen
			if ( ( ev.key.scancode == SDL_SCANCODE_RETURN || ev.key.scancode == SDL_SCANCODE_KP_ENTER )
				&& ( ev.key.mod & SDL_KMOD_ALT ) )
			{
				if ( !ev.key.repeat )
					VID_ToggleFullscreen();
				break;
			}
			key = IN_MapScancode( ev.key.scancode );
			if ( key )
				Key_Event( key, true, sys_msg_time );
			break;

		case SDL_EVENT_KEY_UP:
			key = IN_MapScancode( ev.key.scancode );
			if ( key )
				Key_Event( key, false, sys_msg_time );
			break;

		case SDL_EVENT_MOUSE_MOTION:
			if ( mouseactive )
			{
				mouse_accum_x += ev.motion.xrel;
				mouse_accum_y += ev.motion.yrel;
			}
			break;

		case SDL_EVENT_MOUSE_BUTTON_DOWN:
			IN_MouseButton( ev.button.button, true );
			break;

		case SDL_EVENT_MOUSE_BUTTON_UP:
			IN_MouseButton( ev.button.button, false );
			break;

		case SDL_EVENT_MOUSE_WHEEL:
			{
				float y = ev.wheel.y;

				if ( ev.wheel.direction == SDL_MOUSEWHEEL_FLIPPED )
					y = -y;
				// a notch is 1.0; touchpads send fractions, so add them up
				if ( ( wheel_accum > 0 && y < 0 ) || ( wheel_accum < 0 && y > 0 ) )
					wheel_accum = 0;
				wheel_accum += y;
				while ( wheel_accum >= 1.0f )
				{
					Key_Event( K_MWHEELUP, true, sys_msg_time );
					Key_Event( K_MWHEELUP, false, sys_msg_time );
					wheel_accum -= 1.0f;
				}
				while ( wheel_accum <= -1.0f )
				{
					Key_Event( K_MWHEELDOWN, true, sys_msg_time );
					Key_Event( K_MWHEELDOWN, false, sys_msg_time );
					wheel_accum += 1.0f;
				}
			}
			break;

		case SDL_EVENT_WINDOW_FOCUS_GAINED:
			AppActivate( true, false );
			break;

		case SDL_EVENT_WINDOW_FOCUS_LOST:
			AppActivate( false, Minimized );
			break;

		case SDL_EVENT_WINDOW_MINIMIZED:
			AppActivate( false, true );
			break;

		case SDL_EVENT_WINDOW_RESTORED:
			{
				SDL_Window *w = VID_GetWindow();

				Minimized = false;
				if ( w && ( SDL_GetWindowFlags( w ) & SDL_WINDOW_INPUT_FOCUS ) )
					AppActivate( true, false );
			}
			break;

		case SDL_EVENT_WINDOW_MOVED:
			VID_WindowMoved( ev.window.data1, ev.window.data2 );
			break;

		case SDL_EVENT_AUDIO_DEVICE_REMOVED:
			if ( !ev.adevice.recording )
				SNDDMA_DeviceRemoved( ev.adevice.which );
			break;

		case SDL_EVENT_WINDOW_EXPOSED:
			SCR_DirtyScreen();	// force entire screen to update next frame
			break;

		default:
			break;
		}
	}
}

/*
============================================================

  MOUSE CONTROL

============================================================
*/

static void IN_ActivateMouse( void )
{
	SDL_Window *w;

	if ( !mouseinitialized || mouseactive )
		return;

	w = VID_GetWindow();
	if ( !w )
		return;

	if ( SDL_SetWindowRelativeMouseMode( w, true ) )
	{
		mouseactive = true;
		mouse_accum_x = mouse_accum_y = 0;
	}
}

static void IN_DeactivateMouse( void )
{
	SDL_Window *w;

	if ( !mouseactive )
		return;

	w = VID_GetWindow();
	if ( w )
		SDL_SetWindowRelativeMouseMode( w, false );
	mouseactive = false;
	mouse_accum_x = mouse_accum_y = 0;
}

/*
** IN_NewWindow
**
** The refresh created a new window: whatever mouse state we had belonged
** to the old one.
*/
void IN_NewWindow( void )
{
	mouseactive = false;
	mouse_accum_x = mouse_accum_y = 0;
}

static void IN_MouseMove( usercmd_t *cmd )
{
	int		mx, my;
	float	mouse_x, mouse_y;	// float: an int here dropped the scaled fraction each frame

	if ( !mouseactive )
		return;

	// whole counts this frame; the fraction carries over
	mx = ( int ) mouse_accum_x;
	my = ( int ) mouse_accum_y;
	mouse_accum_x -= mx;
	mouse_accum_y -= my;

	if ( m_filter->value )
	{
		mouse_x = ( mx + old_mouse_x ) * 0.5f;
		mouse_y = ( my + old_mouse_y ) * 0.5f;
	}
	else
	{
		mouse_x = mx;
		mouse_y = my;
	}

	old_mouse_x = mx;
	old_mouse_y = my;

	mouse_x *= sensitivity->value;
	mouse_y *= sensitivity->value;

	// add mouse X/Y movement to cmd
	if ( ( in_strafe.state & 1 ) || ( lookstrafe->value && mlooking ) )
		cmd->sidemove += m_side->value * mouse_x;
	else
		cl.viewangles[YAW] -= m_yaw->value * mouse_x;

	if ( ( mlooking || freelook->value ) && !( in_strafe.state & 1 ) )
	{
		cl.viewangles[PITCH] += m_pitch->value * mouse_y;
	}
	else
	{
		cmd->forwardmove -= m_forward->value * mouse_y;
	}
}

/*
===========
IN_Init
===========
*/
void IN_Init (void)
{
	cvar_t *cv;

	m_filter	= Cvar_Get ("m_filter",		"0",	0);
	in_mouse	= Cvar_Get ("in_mouse",		"1",	CVAR_ARCHIVE);
	in_joystick	= Cvar_Get ("in_joystick",	"0",	CVAR_ARCHIVE);

	Cmd_AddCommand ("+mlook", IN_MLookDown);
	Cmd_AddCommand ("-mlook", IN_MLookUp);

	cv = Cvar_Get ("in_initmouse", "1", CVAR_NOSET);
	if ( cv->value )
		mouseinitialized = true;

	// a click that focuses the window is not also a shot
	SDL_SetHint( SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "0" );
}

/*
===========
IN_Shutdown
===========
*/
void IN_Shutdown (void)
{
	IN_DeactivateMouse ();
}

/*
===========
IN_Activate

Called when the main window gains or loses focus.
The window may have been destroyed and recreated
between a deactivate and an activate.
===========
*/
void IN_Activate (qboolean active)
{
	in_appactive = active;
	if ( !active )
		IN_DeactivateMouse ();
}

/*
==================
IN_Frame

Called every frame, even if not generating commands
==================
*/
void IN_Frame (void)
{
	if ( !mouseinitialized )
		return;

	if ( !in_mouse || !in_mouse->value || !in_appactive )
	{
		IN_DeactivateMouse ();
		return;
	}

	if ( !cl.refresh_prepped
		|| cls.key_dest == key_console
		|| cls.key_dest == key_menu )
	{
		// temporarily deactivate if not in fullscreen
		if ( Cvar_VariableValue( "vid_fullscreen" ) == 0 )
		{
			IN_DeactivateMouse ();
			return;
		}
	}

	IN_ActivateMouse ();
}

/*
===========
IN_Move
===========
*/
void IN_Move (usercmd_t *cmd)
{
	IN_MouseMove (cmd);
}

/*
===========
IN_Commands
===========
*/
void IN_Commands (void)
{
}
