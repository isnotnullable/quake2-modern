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
// q_shunix.c -- hunk memory, time, directories and file finding for macOS
// and other Unix systems.  Linked into the executable and both refresh
// libraries, like win32/q_shwin.c on Windows.  Based on id's q_shlinux.c,
// without the Linux-only mremap.

#include <sys/types.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <errno.h>
#include <stdio.h>
#include <dirent.h>
#include <unistd.h>
#include <ctype.h>
#include <time.h>

#include "../qcommon/qcommon.h"
#include "../linux/glob.h"

#ifndef MAP_ANONYMOUS
#define MAP_ANONYMOUS MAP_ANON
#endif

//===============================================================================

static byte		*membase;
static size_t	maxhunksize;
static size_t	curhunksize;

// the block starts with its own size so Hunk_Free knows what to unmap
#define HUNK_HEADER	32

void *Hunk_Begin (int maxsize)
{
	// reserve a huge chunk of memory; pages are only committed when touched
	maxhunksize = maxsize + HUNK_HEADER;
	curhunksize = 0;
	membase = mmap (0, maxhunksize, PROT_READ|PROT_WRITE,
		MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
	if (membase == NULL || membase == (byte *)MAP_FAILED)
		Sys_Error ("unable to virtual allocate %d bytes", maxsize);

	*((size_t *)membase) = maxhunksize;

	return membase + HUNK_HEADER;
}

void *Hunk_Alloc (int size)
{
	byte *buf;

	// round to cacheline
	size = (size+31)&~31;
	if (curhunksize + size > maxhunksize - HUNK_HEADER)
		Sys_Error ("Hunk_Alloc overflow");
	buf = membase + HUNK_HEADER + curhunksize;
	curhunksize += size;
	return buf;
}

int Hunk_End (void)
{
	// give back the reserved pages that were not used
	size_t pagesize = (size_t)sysconf (_SC_PAGESIZE);
	size_t used = (HUNK_HEADER + curhunksize + pagesize - 1) & ~(pagesize - 1);

	if (used < maxhunksize)
	{
		munmap (membase + used, maxhunksize - used);
		*((size_t *)membase) = used;
	}

	return (int)curhunksize;
}

void Hunk_Free (void *base)
{
	byte *m;

	if (base)
	{
		m = ((byte *)base) - HUNK_HEADER;
		if (munmap (m, *((size_t *)m)))
			Sys_Error ("Hunk_Free: munmap failed (%d)", errno);
	}
}

//===============================================================================

/*
================
Sys_Milliseconds
================
*/
int curtime;
int Sys_Milliseconds (void)
{
	struct timespec	ts;
	static time_t	secbase;

	clock_gettime (CLOCK_MONOTONIC, &ts);

	if (!secbase)
	{
		secbase = ts.tv_sec;
		return ts.tv_nsec / 1000000;
	}

	curtime = (int)((ts.tv_sec - secbase) * 1000 + ts.tv_nsec / 1000000);

	return curtime;
}

void Sys_Mkdir (char *path)
{
	mkdir (path, 0777);
}

char *strlwr (char *s)
{
	char *p = s;

	while (*p)
	{
		*p = tolower (*p);
		p++;
	}
	return s;
}

//============================================

static	char	findbase[MAX_OSPATH];
static	char	findpath[MAX_OSPATH];
static	char	findpattern[MAX_OSPATH];
static	DIR		*fdir;

static qboolean CompareAttributes (char *path, char *name,
	unsigned musthave, unsigned canthave)
{
	struct stat st;
	char fn[MAX_OSPATH];

	// . and .. never match
	if (strcmp (name, ".") == 0 || strcmp (name, "..") == 0)
		return false;

	Com_sprintf (fn, sizeof(fn), "%s/%s", path, name);
	if (stat (fn, &st) == -1)
		return false; // shouldn't happen

	if ((st.st_mode & S_IFDIR) && (canthave & SFF_SUBDIR))
		return false;

	if ((musthave & SFF_SUBDIR) && !(st.st_mode & S_IFDIR))
		return false;

	return true;
}

char *Sys_FindNext (unsigned musthave, unsigned canhave)
{
	struct dirent *d;

	if (fdir == NULL)
		return NULL;
	while ((d = readdir (fdir)) != NULL)
	{
		if (!*findpattern || glob_match (findpattern, d->d_name))
		{
			if (CompareAttributes (findbase, d->d_name, musthave, canhave))
			{
				Com_sprintf (findpath, sizeof(findpath), "%s/%s", findbase, d->d_name);
				return findpath;
			}
		}
	}
	return NULL;
}

char *Sys_FindFirst (char *path, unsigned musthave, unsigned canhave)
{
	char *p;

	if (fdir)
		Sys_Error ("Sys_BeginFind without close");

	strncpy (findbase, path, sizeof(findbase) - 1);
	findbase[sizeof(findbase) - 1] = 0;

	if ((p = strrchr (findbase, '/')) != NULL)
	{
		*p = 0;
		strncpy (findpattern, p + 1, sizeof(findpattern) - 1);
		findpattern[sizeof(findpattern) - 1] = 0;
	}
	else
		strcpy (findpattern, "*");

	if (strcmp (findpattern, "*.*") == 0)
		strcpy (findpattern, "*");

	if ((fdir = opendir (findbase)) == NULL)
		return NULL;

	return Sys_FindNext (musthave, canhave);
}

void Sys_FindClose (void)
{
	if (fdir != NULL)
		closedir (fdir);
	fdir = NULL;
}
