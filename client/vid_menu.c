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
#include "client.h"
#include "qmenu.h"

/*
** The video menu: one page whose graphics rows follow the renderer picked
** on it (software; OpenGL and Vulkan, which share the scene code).  Changes
** apply when the menu is left with ESC; "cancel" drops them.
*/

#define REF_SOFT	0
#define REF_OPENGL	1
#define REF_VULKAN	2

extern cvar_t *vid_ref;
extern cvar_t *vid_fullscreen;
extern cvar_t *vid_gamma;
extern cvar_t *scr_viewsize;

static cvar_t *gl_mode;
static cvar_t *gl_driver;
static cvar_t *gl_picmip;
static cvar_t *gl_ext_palettedtexture;
static cvar_t *gl_finish;
static cvar_t *r_upscaled;
static cvar_t *r_upscaled_pics;
static cvar_t *r_reflect;
static cvar_t *vid_vsync;


static cvar_t *sw_mode;
static cvar_t *sw_stipplealpha;
static cvar_t *sw_texfilter;

extern void M_ForceMenuOff( void );
extern void M_PopMenu( void );

/*
====================================================================

MENU INTERACTION

====================================================================
*/

static menuframework_s	s_video_menu;

static menulist_s		s_ref_list;
static menulist_s		s_mode_list;
static menulist_s		s_fs_box;
static menulist_s		s_vsync_box;
static menulist_s		s_maxfps_box;
static menuslider_s		s_brightness_slider;
static menuslider_s		s_screensize_slider;
static menuseparator_s	s_gap[2];
// software
static menulist_s		s_texfilter_box;
static menulist_s		s_stipple_box;
// OpenGL and Vulkan
static menuslider_s		s_tq_slider;
static menulist_s		s_paletted_texture_box;
static menulist_s		s_finish_box;
static menulist_s		s_upscaled_box;
static menulist_s		s_upscaled_pics_box;
// all three
static menulist_s		s_reflect_box;
static menuaction_s		s_undo_action;
static menuaction_s		s_cancel_action;

/*
** frame rate caps offered; a value set in the console that isn't one of
** these gets an extra entry of its own
*/
static const int maxfps_values[] = { -1, 0, 60, 75, 120, 144, 165, 240 };
#define NUM_MAXFPS		( sizeof( maxfps_values ) / sizeof( maxfps_values[0] ) )
static const char *maxfps_names[NUM_MAXFPS + 2] =
{
	"monitor refresh", "no limit", "60", "75", "120", "144", "165", "240"
};
static char maxfps_custom[16];
static int  maxfps_custom_value;

static void Video_Layout( void );

static void DriverCallback( void *unused )
{
	// the graphics rows differ between renderers
	Video_Layout();
}

static void ScreenSizeCallback( void *s )
{
	menuslider_s *slider = ( menuslider_s * ) s;

	Cvar_SetValue( "viewsize", slider->curvalue * 10 );
}

static void BrightnessCallback( void *s )
{
	menuslider_s *slider = ( menuslider_s * ) s;

	// the software renderer shows a new gamma straight away
	if ( Q_stricmp( vid_ref->string, "soft" ) == 0 )
	{
		float gamma = ( 0.8 - ( slider->curvalue/10.0 - 0.5 ) ) + 0.5;

		Cvar_SetValue( "vid_gamma", gamma );
	}
}

static void ReflectStatus( void *self )
{
	if ( s_ref_list.curvalue == REF_SOFT && s_texfilter_box.curvalue != 1 )
		Menu_DrawStatusBar( "software: needs the true colour look" );
	else
		Menu_DrawStatusBar( "water mirrors the room above it; costs speed" );
}

/*
** software: water reflections and AI world graphics are drawn only in the
** true colour look, so turning either on switches the look to it
*/
static void NeedsTrueColourFunc( void *self )
{
	menulist_s *box = ( menulist_s * ) self;

	if ( s_ref_list.curvalue == REF_SOFT && box->curvalue && s_texfilter_box.curvalue != 1 )
		s_texfilter_box.curvalue = 1;
}

static void UpscaledStatus( void *self )
{
	if ( s_ref_list.curvalue == REF_SOFT && s_texfilter_box.curvalue != 1 )
		Menu_DrawStatusBar( "software: needs the true colour look" );
	else if ( s_ref_list.curvalue == REF_SOFT )
		Menu_DrawStatusBar( "AI: walls and skins at 2x; made with tools/upscale-textures" );
	else
		Menu_DrawStatusBar( "AI: made locally with tools/upscale-textures" );
}

static void UpscaledPicsStatus( void *self )
{
	if ( s_ref_list.curvalue == REF_SOFT && s_texfilter_box.curvalue != 1 )
		Menu_DrawStatusBar( "software: needs the true colour look" );
	else
		Menu_DrawStatusBar( "AI: made locally with tools/upscale-textures" );
}

/*
** the mode list has one extra entry at the end for the custom mode (-1)
*/
#define MENU_NUM_MODES		26		// entries of vid_modes[]
#define MENU_CUSTOM_MODE	MENU_NUM_MODES

static int ModeToMenu( float mode )
{
	if ( mode < 0 || mode >= MENU_NUM_MODES )
		return MENU_CUSTOM_MODE;
	return ( int ) mode;
}

static int MenuToMode( int item )
{
	if ( item >= MENU_CUSTOM_MODE )
		return -1;
	return item;
}

static void UndoChanges( void *unused )
{
	VID_MenuInit();
}

static void ApplyChanges( void *unused )
{
	float gamma;
	int mode = MenuToMode( s_mode_list.curvalue );

	/*
	** invert sense so greater = brighter, and scale to a range of 0.5 to 1.3
	*/
	gamma = ( 0.8 - ( s_brightness_slider.curvalue/10.0 - 0.5 ) ) + 0.5;

	Cvar_SetValue( "vid_gamma", gamma );
	Cvar_SetValue( "vid_fullscreen", s_fs_box.curvalue );
	Cvar_SetValue( "vid_vsync", s_vsync_box.curvalue );
	Cvar_SetValue( "vid_maxfps", s_maxfps_box.curvalue < NUM_MAXFPS ?
		maxfps_values[s_maxfps_box.curvalue] : maxfps_custom_value );
	Cvar_SetValue( "r_reflect", s_reflect_box.curvalue );

	Cvar_SetValue( "sw_stipplealpha", s_stipple_box.curvalue );
	Cvar_SetValue( "sw_texfilter", s_texfilter_box.curvalue );

	Cvar_SetValue( "gl_picmip", 3 - s_tq_slider.curvalue );
	Cvar_SetValue( "gl_ext_palettedtexture", s_paletted_texture_box.curvalue );
	Cvar_SetValue( "gl_finish", s_finish_box.curvalue );
	Cvar_SetValue( "r_upscaled", s_upscaled_box.curvalue );
	Cvar_SetValue( "r_upscaled_pics", s_upscaled_pics_box.curvalue );

	// one mode list for both cvars, so a renderer switch keeps the mode
	Cvar_SetValue( "sw_mode", mode );
	Cvar_SetValue( "gl_mode", mode );

	switch ( s_ref_list.curvalue )
	{
	case REF_SOFT:
		Cvar_Set( "vid_ref", "soft" );
		break;
	case REF_OPENGL:
		Cvar_Set( "vid_ref", "gl" );
		Cvar_Set( "gl_driver", "opengl32" );
		break;
	case REF_VULKAN:
		Cvar_Set( "vid_ref", "vk" );
		break;
	}

	/*
	** OpenGL and Vulkan take a new gamma, driver or texture set by restarting
	*/
	if ( Q_stricmp( vid_ref->string, "gl" ) == 0 || Q_stricmp( vid_ref->string, "vk" ) == 0 )
	{
		if ( vid_gamma->modified || gl_driver->modified )
			vid_ref->modified = true;

		// textures are loaded once per renderer start, at their quality
		// and in the chosen format
		if ( r_upscaled->modified || r_upscaled_pics->modified
			|| gl_picmip->modified || gl_ext_palettedtexture->modified )
		{
			r_upscaled->modified = false;
			r_upscaled_pics->modified = false;
			gl_picmip->modified = false;
			gl_ext_palettedtexture->modified = false;
			vid_ref->modified = true;
		}
	}

	// a renderer restart closes the menus, as id's menu did; anything else
	// goes back to the menu this one was opened from
	if ( vid_ref->modified )
		M_ForceMenuOff();
	else
		M_PopMenu();
}

static void CancelChanges( void *unused )
{
	M_PopMenu();
}

static void AddRow( void *item, int *y )
{
	( ( menucommon_s * ) item )->y = *y;
	Menu_AddItem( &s_video_menu, item );
	*y += 10;
}

/*
** puts the page together for the renderer selected on it; the rows keep
** their values, so switching renderers back and forth loses nothing
*/
static void Video_Layout( void )
{
	int y = 0;
	int cursor = s_video_menu.cursor;
	int h, top;

	s_video_menu.nitems = 0;
	s_video_menu.x = viddef.width / 2;

	AddRow( &s_ref_list, &y );
	AddRow( &s_mode_list, &y );
	AddRow( &s_fs_box, &y );
	AddRow( &s_vsync_box, &y );
	AddRow( &s_maxfps_box, &y );
	AddRow( &s_brightness_slider, &y );
	AddRow( &s_screensize_slider, &y );
	AddRow( &s_gap[0], &y );

	if ( s_ref_list.curvalue == REF_SOFT )
	{
		AddRow( &s_texfilter_box, &y );
		AddRow( &s_stipple_box, &y );
		AddRow( &s_reflect_box, &y );
		AddRow( &s_upscaled_box, &y );	// true colour only, like the reflections
		AddRow( &s_upscaled_pics_box, &y );
	}
	else
	{
		AddRow( &s_tq_slider, &y );
		AddRow( &s_reflect_box, &y );
		AddRow( &s_upscaled_box, &y );
		AddRow( &s_upscaled_pics_box, &y );
		AddRow( &s_finish_box, &y );
		// an OpenGL 1.x extension; Vulkan has no paletted textures
		if ( s_ref_list.curvalue == REF_OPENGL )
			AddRow( &s_paletted_texture_box, &y );
	}

	AddRow( &s_gap[1], &y );
	AddRow( &s_undo_action, &y );
	AddRow( &s_cancel_action, &y );

	// centred, but never over the banner
	Menu_Center( &s_video_menu );
	// id's banners are all 32 pixels tall.  The pic isn't looked up here:
	// the renderer calls this from its init, before its images can load
	h = 32;
	top = viddef.height / 2 - 110 + h + 8;
	if ( s_video_menu.y < top )
		s_video_menu.y = top;

	if ( cursor >= s_video_menu.nitems )
		cursor = s_video_menu.nitems - 1;
	s_video_menu.cursor = cursor < 0 ? 0 : cursor;
}

static void InitSpin( menulist_s *s, const char *name, const char **names, const char *statusbar )
{
	s->generic.type = MTYPE_SPINCONTROL;
	s->generic.name = name;
	s->generic.x = 0;
	s->generic.callback = NULL;
	s->generic.statusbar = statusbar;
	s->generic.statusbarfunc = NULL;
	s->itemnames = names;
}

static void InitSlider( menuslider_s *s, const char *name, float min, float max, const char *statusbar )
{
	s->generic.type = MTYPE_SLIDER;
	s->generic.name = name;
	s->generic.x = 0;
	s->generic.callback = NULL;
	s->generic.statusbar = statusbar;
	s->minvalue = min;
	s->maxvalue = max;
}

static int ClampIndex( float value, int max )
{
	if ( value < 0 )
		return 0;
	if ( value > max )
		return max;
	return ( int ) value;
}

/*
** VID_MenuInit
*/
void VID_MenuInit( void )
{
	// must match vid_modes[] in vid_dll.c, plus a final "custom" entry that
	// selects mode -1 (r_customwidth x r_customheight)
	static const char *resolutions[] = 
	{
		"[320 240   4:3 ]",
		"[400 300   4:3 ]",
		"[512 384   4:3 ]",
		"[640 480   4:3 ]",
		"[800 600   4:3 ]",
		"[960 720   4:3 ]",
		"[1024 768  4:3 ]",
		"[1152 864  4:3 ]",
		"[1280 960  4:3 ]",
		"[1600 1200 4:3 ]",
		"[640 360   16:9]",
		"[854 480   16:9]",
		"[960 540   16:9]",
		"[1280 720  16:9]",
		"[1366 768  16:9]",
		"[1600 900  16:9]",
		"[1920 1080 16:9]",
		"[2560 1440 16:9]",
		"[3840 2160 16:9]",
		"[1280 800 16:10]",
		"[1440 900 16:10]",
		"[1680 1050 16:10]",
		"[1920 1200 16:10]",
		"[2560 1080 21:9]",
		"[3440 1440 21:9]",
		"[desktop       ]",
		"[custom        ]",
		0
	};
	// id's 3Dfx and PowerVR mini-drivers are gone; gl_driver still works
	// from the console
	static const char *refs[] =
	{
		"[software      ]",
		"[OpenGL        ]",
		"[Vulkan        ]",
		0
	};
	static const char *yesno_names[] = { "no", "yes", 0 };
	static const char *offon_names[] = { "off", "on", 0 };
	static const char *upscaled_names[] = { "original", "AI upscaled", 0 };
	static const char *fullscreen_names[] = { "windowed", "exclusive", "borderless", 0 };
	static const char *vsync_names[] = { "off", "on", "adaptive", 0 };
	static const char *texfilter_names[] = { "original 8-bit", "true colour", "dithered 8-bit", 0 };
	int i, maxfps;

	if ( !gl_driver )
		gl_driver = Cvar_Get( "gl_driver", "opengl32", 0 );
	if ( !gl_picmip )
		gl_picmip = Cvar_Get( "gl_picmip", "0", 0 );
	if ( !gl_mode )
		gl_mode = Cvar_Get( "gl_mode", "25", 0 );
	if ( !sw_mode )
		sw_mode = Cvar_Get( "sw_mode", "25", 0 );
	if ( !gl_ext_palettedtexture )
		gl_ext_palettedtexture = Cvar_Get( "gl_ext_palettedtexture", "1", CVAR_ARCHIVE );
	if ( !gl_finish )
		gl_finish = Cvar_Get( "gl_finish", "0", CVAR_ARCHIVE );
	if ( !r_upscaled )
		r_upscaled = Cvar_Get( "r_upscaled", "0", CVAR_ARCHIVE );
	if ( !r_upscaled_pics )
		r_upscaled_pics = Cvar_Get( "r_upscaled_pics", "0", CVAR_ARCHIVE );

	// only a change made on this page asks for a renderer restart
	r_upscaled->modified = r_upscaled_pics->modified = false;
	gl_picmip->modified = gl_ext_palettedtexture->modified = false;
	if ( !r_reflect )
		r_reflect = Cvar_Get( "r_reflect", "0", CVAR_ARCHIVE );
	if ( !vid_vsync )
		vid_vsync = Cvar_Get( "vid_vsync", "0", CVAR_ARCHIVE );
	if ( !vid_maxfps )
		vid_maxfps = Cvar_Get( "vid_maxfps", "-1", CVAR_ARCHIVE );

	if ( !sw_stipplealpha )
		sw_stipplealpha = Cvar_Get( "sw_stipplealpha", "0", CVAR_ARCHIVE );
	if ( !sw_texfilter )
		sw_texfilter = Cvar_Get( "sw_texfilter", "0", CVAR_ARCHIVE );

	if ( !scr_viewsize )
		scr_viewsize = Cvar_Get ("viewsize", "100", CVAR_ARCHIVE);

	/*
	** renderer
	*/
	InitSpin( &s_ref_list, "renderer", refs, NULL );
	s_ref_list.generic.callback = DriverCallback;
	if ( strcmp( vid_ref->string, "vk" ) == 0 )
		s_ref_list.curvalue = REF_VULKAN;
	else if ( strcmp( vid_ref->string, "gl" ) == 0 )
		s_ref_list.curvalue = REF_OPENGL;
	else
		s_ref_list.curvalue = REF_SOFT;

	/*
	** display
	*/
	InitSpin( &s_mode_list, "video mode", resolutions, NULL );
	s_mode_list.curvalue = ModeToMenu( s_ref_list.curvalue == REF_SOFT ? sw_mode->value : gl_mode->value );

	InitSpin( &s_fs_box, "fullscreen", fullscreen_names,
		"borderless: a window the size of the screen" );
	s_fs_box.curvalue = ClampIndex( vid_fullscreen->value, 2 );

	InitSpin( &s_vsync_box, "vsync", vsync_names,
		"adaptive: tears only when a frame is late" );
	s_vsync_box.curvalue = ClampIndex( vid_vsync->value, 2 );

	maxfps = ( int ) vid_maxfps->value;
	if ( maxfps < -1 )
		maxfps = -1;
	maxfps_names[NUM_MAXFPS] = 0;
	s_maxfps_box.curvalue = -1;
	for ( i = 0; i < NUM_MAXFPS; i++ )
		if ( maxfps_values[i] == maxfps )
			s_maxfps_box.curvalue = i;
	if ( s_maxfps_box.curvalue < 0 )
	{
		// a cap set in the console keeps its own entry
		maxfps_custom_value = maxfps;
		Com_sprintf( maxfps_custom, sizeof( maxfps_custom ), "%d", maxfps );
		maxfps_names[NUM_MAXFPS] = maxfps_custom;
		maxfps_names[NUM_MAXFPS + 1] = 0;
		s_maxfps_box.curvalue = NUM_MAXFPS;
	}
	InitSpin( &s_maxfps_box, "frame rate limit", maxfps_names,
		"frames drawn; the game itself still runs at id's rate" );

	InitSlider( &s_brightness_slider, "brightness", 5, 13, NULL );
	s_brightness_slider.generic.callback = BrightnessCallback;
	s_brightness_slider.curvalue = ( 1.3 - vid_gamma->value + 0.5 ) * 10;

	InitSlider( &s_screensize_slider, "screen size", 3, 12, NULL );
	s_screensize_slider.generic.callback = ScreenSizeCallback;
	s_screensize_slider.curvalue = scr_viewsize->value/10;

	for ( i = 0; i < 2; i++ )
	{
		s_gap[i].generic.type = MTYPE_SEPARATOR;
		s_gap[i].generic.name = "";
		s_gap[i].generic.x = 0;
	}

	/*
	** software
	*/
	InitSpin( &s_texfilter_box, "texture look", texfilter_names,
		"true colour: smooth, GL-like; dithered: smoothed in 8-bit" );
	s_texfilter_box.curvalue = ClampIndex( sw_texfilter->value, 2 );

	InitSpin( &s_stipple_box, "stipple alpha", yesno_names, NULL );
	s_stipple_box.curvalue = sw_stipplealpha->value ? 1 : 0;

	/*
	** OpenGL and Vulkan
	*/
	InitSlider( &s_tq_slider, "texture quality", 0, 3, NULL );
	s_tq_slider.curvalue = 3-gl_picmip->value;

	InitSpin( &s_paletted_texture_box, "8-bit textures", yesno_names,
		"old OpenGL extension that GPUs since about 2004 lack" );
	s_paletted_texture_box.curvalue = gl_ext_palettedtexture->value ? 1 : 0;

	InitSpin( &s_finish_box, "sync every frame", yesno_names,
		"waits for the GPU each frame: less input lag, a lower frame rate" );
	s_finish_box.curvalue = gl_finish->value ? 1 : 0;

	// AI-upscaled replacement textures, made locally with tools/upscale-textures
	InitSpin( &s_upscaled_box, "world graphics", upscaled_names,
		"AI: made locally with tools/upscale-textures" );
	s_upscaled_box.generic.statusbarfunc = UpscaledStatus;
	s_upscaled_box.generic.callback = NeedsTrueColourFunc;
	s_upscaled_box.curvalue = r_upscaled->value ? 1 : 0;

	InitSpin( &s_upscaled_pics_box, "menu and HUD art", upscaled_names,
		"AI: made locally with tools/upscale-textures" );
	s_upscaled_pics_box.generic.statusbarfunc = UpscaledPicsStatus;
	s_upscaled_pics_box.generic.callback = NeedsTrueColourFunc;
	s_upscaled_pics_box.curvalue = r_upscaled_pics->value ? 1 : 0;

	InitSpin( &s_reflect_box, "water reflections", offon_names, NULL );
	s_reflect_box.generic.statusbarfunc = ReflectStatus;
	s_reflect_box.generic.callback = NeedsTrueColourFunc;
	s_reflect_box.curvalue = r_reflect->value ? 1 : 0;

	s_undo_action.generic.type = MTYPE_ACTION;
	s_undo_action.generic.name = "undo changes";
	s_undo_action.generic.x = 0;
	s_undo_action.generic.callback = UndoChanges;

	s_cancel_action.generic.type = MTYPE_ACTION;
	s_cancel_action.generic.name = "cancel";
	s_cancel_action.generic.x = 0;
	s_cancel_action.generic.callback = CancelChanges;

	s_video_menu.cursor = 0;
	Menu_SetStatusBar( &s_video_menu, "ESC applies the changes" );
	Video_Layout();
}

/*
================
VID_MenuDraw
================
*/
void VID_MenuDraw (void)
{
	int w, h;

	/*
	** draw the banner
	*/
	re.DrawGetPicSize( &w, &h, "m_banner_video" );
	re.DrawPic( viddef.width / 2 - w / 2, viddef.height /2 - 110, "m_banner_video" );

	/*
	** move cursor to a reasonable starting position
	*/
	Menu_AdjustCursor( &s_video_menu, 1 );

	/*
	** draw the menu
	*/
	Menu_Draw( &s_video_menu );
}

/*
================
VID_MenuKey
================
*/
const char *VID_MenuKey( int key )
{
	menuframework_s *m = &s_video_menu;
	static const char *sound = "misc/menu1.wav";

	switch ( key )
	{
	case K_ESCAPE:
		ApplyChanges( 0 );
		return NULL;
	case K_KP_UPARROW:
	case K_UPARROW:
		m->cursor--;
		Menu_AdjustCursor( m, -1 );
		break;
	case K_KP_DOWNARROW:
	case K_DOWNARROW:
		m->cursor++;
		Menu_AdjustCursor( m, 1 );
		break;
	case K_KP_LEFTARROW:
	case K_LEFTARROW:
		Menu_SlideItem( m, -1 );
		break;
	case K_KP_RIGHTARROW:
	case K_RIGHTARROW:
		Menu_SlideItem( m, 1 );
		break;
	case K_KP_ENTER:
	case K_ENTER:
		if ( !Menu_SelectItem( m ) )
			ApplyChanges( NULL );
		break;
	}

	return sound;
}
