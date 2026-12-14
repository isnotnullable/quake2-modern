import re,sys
src=open(sys.argv[1]).read()
# usage: python3 scripts/genqgl.py ref_gl/qgl.h > sdl/qgl_sdl.c
# (stops at a platform #ifdef block after the prototypes, if there is one)
i=src.find('#ifdef _WIN32', src.index('QGL_Shutdown'))
body=src if i<0 else src[:i]
decls=re.findall(r'^extern\s+(.*?\(\s*APIENTRY\s*\*\s*(qgl\w+)\s*\).*?);\s*$', body, re.M)
ext={'qglLockArraysEXT','qglUnlockArraysEXT','qglMTexCoord2fSGIS','qglSelectTextureSGIS','qglActiveTextureARB','qglClientActiveTextureARB','qglPointParameterfEXT','qglPointParameterfvEXT','qglColorTableEXT'}
out=[]
out.append('''/*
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
** QGL_SDL.C
**
** Binds the qgl* function pointers through SDL_GL_GetProcAddress, which
** works the same on Windows (opengl32.dll), macOS and Linux.  Generated
** from qgl.h by scripts/genqgl.py; edit that instead.
**
** id's Win32 version also wrapped every call for gl_log; that logging is
** gone here (gl_log is accepted and ignored).
*/
#include "../ref_gl/gl_local.h"
#include <SDL3/SDL.h>

''')
names=[]
for full,name in decls:
    out.append(full+';')
    names.append(name)
out.append('''
static void *QGL_Get( const char *name )
{
	void *p = ( void * ) SDL_GL_GetProcAddress( name );

	if ( !p )
		ri.Con_Printf( PRINT_DEVELOPER, "QGL_Init: %s not found\\n", name );
	return p;
}

void *GLimp_GetProcAddress( const char *name )
{
	return ( void * ) SDL_GL_GetProcAddress( name );
}

/*
** QGL_Shutdown
*/
void QGL_Shutdown( void )
{''')
for n in names:
    out.append('\t%s = NULL;'%n)
out.append('''}

/*
** QGL_Init
**
** The SDL video subsystem must be up.  dllname (gl_driver) is ignored: SDL
** loads the system OpenGL library.
*/
qboolean QGL_Init( const char *dllname )
{
	if ( !SDL_InitSubSystem( SDL_INIT_VIDEO ) )
	{
		ri.Con_Printf( PRINT_ALL, "QGL_Init: SDL video init failed: %s\\n", SDL_GetError() );
		return false;
	}
	if ( !SDL_GL_LoadLibrary( NULL ) )
	{
		ri.Con_Printf( PRINT_ALL, "QGL_Init: couldn't load OpenGL: %s\\n", SDL_GetError() );
		return false;
	}
''')
for n in names:
    if n in ext:
        out.append('\t%s = NULL;'%n)
    else:
        out.append('\t%s = QGL_Get( "%s" );'%(n,'gl'+n[3:]))
out.append('''
	return true;
}

void GLimp_EnableLogging( qboolean enable )
{
}

void GLimp_LogNewFrame( void )
{
}
''')
print('\n'.join(out))
